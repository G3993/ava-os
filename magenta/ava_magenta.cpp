#include "ava_magenta.h"
#include <magentart/realtime_runner.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using magentart::core::RealtimeRunner;

// The runner keeps its engine to itself and does not pass the audio style
// encoder through. This reaches the member without touching Google's tree
// (explicit instantiation may name a private member).
namespace {
template <typename Tag, typename Tag::type M> struct Reach { friend typename Tag::type reach(Tag) { return M; } };
struct EngineOf { typedef magentart::core::MLXEngine RealtimeRunner::*type; friend type reach(EngineOf); };
template struct Reach<EngineOf, &RealtimeRunner::engine_>;
}  // namespace

// The runner's own output ring holds two frames (85 ms) and pads with zeros the
// moment the model is late; it also stops dead while the model listens to a
// recording (about 15 s for 24 s of audio). So the bridge keeps its own reserve
// in front of it: a pump thread pulls from the runner, the audio thread plays
// from the reserve, and every way the sound can stop becomes a fade.
namespace {
constexpr size_t kCap = 1u << 21, kMask = kCap - 1;      // 43 s
constexpr size_t kNormal = 12000;                        // 250 ms kept ahead in normal playing
constexpr size_t kHigh = 7680;                           // refill this far before sounding again (4 frames)
constexpr size_t kFade = 960;                            // 20 ms in and out
constexpr size_t kSplice = 4800;                         // 100 ms fade each side of a continuation
constexpr size_t kBankMax = 30 * 48000;
long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

struct AvaMrt {
    RealtimeRunner r;
    bool prefillReady = false;
    std::vector<float> L = std::vector<float>(kCap), R = std::vector<float>(kCap);
    std::atomic<size_t> w{0}, rd{0}, target{kNormal};
    std::atomic<bool> active{false}, alive{true}, hardFlush{false}, softFlush{false};
    std::atomic<int> gaps{0};
    std::atomic<long long> lastRead{0};
    std::mutex ctl;                 // the pump's reads against start / stop / listen
    std::thread pump;
    size_t fadeLeft = 0;            // pump: samples of the continuation still to fade in
    float ratio = 0.75f;            // seconds of listening per second of audio, last measured
    // audio thread only
    float g = 0;
    bool waiting = true, draining = false;

    void run() {
        float a[480], b[480];
        while (alive.load()) {
            if (!active.load() || w.load() - rd.load() + 480 > target.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            bool ok = false;
            {
                std::lock_guard<std::mutex> lk(ctl);
                if (!active.load()) continue;
                ok = r.read_audio_stereo(a, b, 480, /*blocking=*/true);   // waits for the model: no zero padding
                if (ok && fadeLeft) {
                    for (int i = 0; i < 480 && fadeLeft; i++, fadeLeft--) {
                        const float k = 1.0f - (float)fadeLeft / kSplice;
                        a[i] *= k; b[i] *= k;
                    }
                }
            }
            if (!ok) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); continue; }
            const size_t p = w.load(std::memory_order_relaxed);
            for (int i = 0; i < 480; i++) { L[(p + i) & kMask] = a[i]; R[(p + i) & kMask] = b[i]; }
            w.store(p + 480, std::memory_order_release);
        }
    }
};

AvaMrt* ava_mrt_create(void) {
    AvaMrt* m = new AvaMrt();
    m->pump = std::thread([m] { m->run(); });
    return m;
}
void ava_mrt_destroy(AvaMrt* m) {
    if (!m) return;
    m->active.store(false);
    m->alive.store(false);
    m->r.stop();                    // lets a waiting read return
    if (m->pump.joinable()) m->pump.join();
    m->r.unload();
    delete m;
}
int ava_mrt_load(AvaMrt* m, const char* res, const char* mlxfn, const char* enc) {
    if (!m->r.init_assets(res)) return -1;
    if (!m->r.load_model(mlxfn)) return -2;
    if (enc && *enc) {
        m->prefillReady = m->r.load_prefill_model(enc, nullptr);
        if (!m->prefillReady) return -3;
    }
    m->r.set_buffer_size(4096);
    return 0;
}
void ava_mrt_start(AvaMrt* m) {
    m->active.store(false);
    {
        std::lock_guard<std::mutex> lk(m->ctl);
        m->r.start();
        m->fadeLeft = 0;
    }
    m->target.store(kNormal);
    m->hardFlush.store(true);       // whatever was left from before is stale
    m->active.store(true);
}
void ava_mrt_stop(AvaMrt* m) {
    m->active.store(false);
    m->r.stop();
    std::lock_guard<std::mutex> lk(m->ctl);
}
int ava_mrt_read(AvaMrt* m, float* L, float* R, int n) {
    m->lastRead.store(nowMs(), std::memory_order_relaxed);
    if (m->hardFlush.exchange(false)) {
        m->rd.store(m->w.load(std::memory_order_acquire), std::memory_order_release);
        m->g = 0; m->waiting = true; m->draining = false;
    }
    if (m->softFlush.exchange(false)) m->draining = true;
    size_t rp = m->rd.load(std::memory_order_relaxed);
    size_t avail = m->w.load(std::memory_order_acquire) - rp;
    if (m->waiting && m->draining) { rp += avail; avail = 0; m->draining = false; }
    const float step = 1.0f / kFade;
    bool sounded = false;
    for (int i = 0; i < n; i++) {
        if (m->waiting) {
            if (avail >= kHigh) m->waiting = false;
            else { L[i] = R[i] = 0; continue; }
        }
        if (avail == 0) {           // ran out (the fade below has already reached zero)
            L[i] = R[i] = 0;
            m->waiting = true; m->g = 0;
            m->gaps.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const float tg = (m->draining || avail <= kFade) ? 0.0f : 1.0f;
        m->g += std::max(-step, std::min(step, tg - m->g));
        L[i] = m->L[rp & kMask] * m->g;
        R[i] = m->R[rp & kMask] * m->g;
        rp++; avail--;
        sounded = true;
        if (m->draining && m->g <= 0.0f) {      // faded out: drop the rest and start from fresh sound
            rp = m->w.load(std::memory_order_acquire); avail = 0;
            m->draining = false; m->waiting = true;
        }
    }
    m->rd.store(rp, std::memory_order_release);
    return sounded ? 1 : 0;
}
void ava_mrt_set_prompts(AvaMrt* m, const char* const* texts, const float* w, int n) {
    std::vector<std::string> t;
    std::vector<float> wv;
    for (int i = 0; i < n && i < AVA_MRT_SLOTS; i++) {
        t.emplace_back(texts[i] ? texts[i] : "");
        wv.push_back(w ? w[i] : 0.0f);
    }
    m->r.set_blend_weights(wv.data(), (int)wv.size());
    m->r.set_text_prompts(t, wv);
}
void ava_mrt_set_weights(AvaMrt* m, const float* w, int n) { m->r.set_blend_weights(w, n); }
void ava_mrt_set_embedding(AvaMrt* m, int slot, const float* emb) { m->r.set_audio_embedding(slot, emb); }
int ava_mrt_embed_audio(AvaMrt* m, const float* x, int count, float* out) {
    if (!m || !x || !out || count <= 0) return 0;
    return (m->r.*reach(EngineOf())).encode_audio_embedding(x, (std::size_t)count, out) ? 1 : 0;
}
void ava_mrt_bank(AvaMrt* m, float seconds) {
    const size_t want = seconds <= 0 ? kNormal : (size_t)(seconds * 48000.0f);
    m->target.store(std::max(kNormal, std::min(kBankMax, want)));
}
float ava_mrt_buffered(AvaMrt* m) { return (float)(m->w.load() - m->rd.load()) / 48000.0f; }
int ava_mrt_prefill(AvaMrt* m, const float* x, int frames) {
    if (!m->prefillReady) return 0;
    const float audioSec = (float)frames / 48000.0f;
    auto heard = [m] { return m->active.load() && nowMs() - m->lastRead.load() < 300; };
    const bool wasActive = m->active.load();
    if (heard()) {
        // the model stops playing while it listens: bank enough ahead to cover it.
        // It writes two seconds of music a second, so the bank grows a second a second.
        // (plus six seconds: the model is slow for its first frames after listening,
        // measured at up to four seconds before it is back to speed)
        const float needSec = std::min(30.0f, audioSec * m->ratio + 6.0f);
        const size_t need = (size_t)(needSec * 48000.0f);
        if (m->target.load() < need) m->target.store(need);
        const long long until = nowMs() + (long long)((needSec * 1.6f + 4.0f) * 1000.0f);
        while (m->w.load() - m->rd.load() + 4800 < need && nowMs() < until && heard())
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    m->active.store(false);
    bool ok;
    {
        std::lock_guard<std::mutex> lk(m->ctl);
        const long long t0 = nowMs();
        ok = m->r.prefill_state(x, frames);      // on success the runner is running again, from the recording
        if (ok && !wasActive) m->hardFlush.store(true);   // it was not playing: nothing left over from before is heard first
        if (ok) {
            if (audioSec > 1.0f) m->ratio = std::max(0.2f, 1.15f * (float)(nowMs() - t0) / 1000.0f / audioSec);
            // the join between what was banked and the continuation: fade the old tail
            // out (only if the listener is nowhere near it) and the new head in
            const size_t wp = m->w.load(), fill = wp - m->rd.load();
            if (fill > 3 * kSplice)
                for (size_t i = 0; i < kSplice; i++) {
                    const float k = (float)i / kSplice;
                    m->L[(wp - 1 - i) & kMask] *= k; m->R[(wp - 1 - i) & kMask] *= k;
                }
            m->fadeLeft = kSplice;
        } else if (wasActive) m->r.start();      // a failed listen leaves the runner stopped: carry on as before
    }
    m->target.store(kNormal);
    m->active.store(ok || wasActive);
    return ok ? 1 : 0;
}
void ava_mrt_note(AvaMrt* m, int note, int on) {
    if (note < 0 || note > 127) return;
    if (on) m->r.set_note_on(note); else m->r.set_note_off(note);
}
void ava_mrt_all_notes_off(AvaMrt* m) { for (int n = 0; n < 128; n++) m->r.set_note_off(n); }
void ava_mrt_set_param(AvaMrt* m, int id, float v) {
    switch (id) {
        case AVA_MRT_TEMPERATURE: m->r.set_temperature(v); break;
        case AVA_MRT_TOPK: m->r.set_top_k((int)v); break;
        case AVA_MRT_CFG_STYLE: m->r.set_cfg_musiccoca(v); break;
        case AVA_MRT_CFG_NOTES: m->r.set_cfg_notes(v); break;
        case AVA_MRT_VOLUME_DB: m->r.set_volume_db(v); break;
        case AVA_MRT_MIDI_GATE: m->r.set_midi_gate_enabled(v > 0.5f); break;
        case AVA_MRT_DRUMLESS: m->r.set_drumless(v > 0.5f); break;
        case AVA_MRT_BUFFER: m->r.set_buffer_size((std::size_t)v); break;
    }
}
void ava_mrt_reset(AvaMrt* m) {
    m->r.trigger_reset();
    m->softFlush.store(true);       // fade out what is banked so the new start is heard at once
}
void ava_mrt_metrics(AvaMrt* m, float* ms, int* dropped, int* enc) {
    auto x = m->r.get_metrics();
    if (ms) *ms = x.total_ms;
    if (dropped) *dropped = m->gaps.load();
    if (enc) {
        int a = m->r.get_text_encoder_status(), b = m->r.get_quantizer_status();
        *enc = (a == 3 || b == 3) ? 3 : (a == 1 || b == 1) ? 1 : (a == 2 || b == 2) ? 2 : 0;
    }
}
