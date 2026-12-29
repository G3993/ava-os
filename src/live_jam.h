// AVA OS — playing along with the model (Artifact > Create).
//
// Four small things that sit between the model's music and the room:
//   the mic, kept for half a minute so its pitch can be followed and a phrase
//     of it can be handed to the model;
//   loops: the last bars the model played, grabbed and repeated, one fader each;
//   cue: the model in headphones only (a spare output pair) while the loops
//     hold the room, and a drop that crosses it over to the room;
//   a pitch reader (YIN) for one voice or one instrument.
//
// process() and pushMic() run on the audio thread and never block or allocate.
// Everything else is called from the window's thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>
#include "jam_support.h"
#include "phrase_loop.h"

class LiveJam {
public:
    static constexpr int kSR = 48000;
    static constexpr int kMicN = kSR * 30;     // the mic: the last half minute
    static constexpr int kCapN = kSR * 70;     // the model: the last 70 seconds
    static constexpr int kLoops = 4;

    LiveJam() : mic_((size_t)kMicN * 2, 0.0f), cap_((size_t)kCapN * 2, 0.0f) {}

    // the model as an accompanist: it hears the mic here and shapes what the machine plays into the room
    JamSupport sup;

    // ── the mic ──
    std::atomic<bool> micFeel{true};          // the mic is felt on the bed while the model plays (it goes into the engine with the music)
    std::atomic<float> micPeak{0.0f};
    void pushMic(const float* L, const float* R, int n) {      // audio thread: the mic as it came, before its effects
        long long w = micW_.load(std::memory_order_relaxed);
        float pk = 0;
        for (int i = 0; i < n; i++) {
            const size_t q = (size_t)((w + i) % kMicN) * 2;
            mic_[q] = L[i]; mic_[q + 1] = R[i];
            const float a = std::max(std::fabs(L[i]), std::fabs(R[i])); if (a > pk) pk = a;
        }
        micW_.store(w + n, std::memory_order_release);
        sup.hearMic(L, R, n);
        micPeak.store(std::max(pk, micPeak.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
    }
    long long micFrames() const { return micW_.load(std::memory_order_acquire); }
    // Called only on the audio thread immediately after pushMic, before the
    // next block can overwrite these dry samples. No monitor or model return.
    void dryStereo(float* l, float* r, int n) const {
        const long long end = micW_.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) {
            const long long t = end - n + i;
            if (t < 0) { l[i] = r[i] = 0; continue; }
            const size_t p = 2 * (size_t)(t % kMicN);
            l[i] = mic_[p]; r[i] = mic_[p + 1];
        }
    }
    // Both sides summed, with zeroes before any input was heard.
    void micMono(float* out, int n) const {
        const long long w = micW_.load(std::memory_order_acquire);
        for (int i = 0; i < n; i++) {
            const long long at = w - n + i;
            if (at < 0) { out[i] = 0; continue; }
            const size_t q = (size_t)(at % kMicN) * 2;
            out[i] = 0.5f * (mic_[q] + mic_[q + 1]);
        }
    }
    // the mic from frame `from` (a micFrames() value taken earlier) to now, interleaved stereo; at most the ring
    std::vector<float> micSince(long long from) const {
        const long long w = micW_.load(std::memory_order_acquire);
        long long a = std::max(from, w - (long long)kMicN + 4800);
        if (a < 0) a = 0;
        std::vector<float> x; if (w <= a) return x;
        x.resize((size_t)(w - a) * 2);
        for (long long i = a; i < w; i++) { const size_t q = (size_t)(i % kMicN) * 2; x[(size_t)(i - a) * 2] = mic_[q]; x[(size_t)(i - a) * 2 + 1] = mic_[q + 1]; }
        return x;
    }

    // ── loops ──
    struct Loop {
        std::vector<float> buf;               // interleaved stereo, its seam already crossed over
        int len = 0;                          // frames
        std::atomic<int> state{0};            // 0 empty · 1 playing · 2 fading out, then empty
        std::atomic<float> gain{1.0f};        // its fader
        std::atomic<float> peak{0.0f};
        float bpm = 0; int bars = 0; bool beat = false;   // what it was grabbed as (for the screen)
        int pos = 0; float gNow = 0;          // audio thread
    };
    Loop loops[kLoops];
    struct Grab { int slot = -1; float bpm = 0, conf = 0, seconds = 0; bool beat = false; const char* why = ""; int frames = 0; long long endAt = 0; };
    // Take the last `bars` bars the model played and loop them. bpm 0 = find the tempo by
    // listening; when no steady beat is found a bar is counted as two seconds.
    Grab grab(int bars, float bpm = 0.0f) {
        Grab g;
        int slot = -1;
        for (int i = 0; i < kLoops; i++) if (loops[i].state.load() == 0) { slot = i; break; }
        if (slot < 0) { g.why = "all four loops are in use: remove one first"; return g; }
        Loop& lp = loops[slot];
        g = cut(bars, bpm, 0, [&](int L) { lp.buf.resize((size_t)L * 2); return lp.buf.data(); });
        if (!g.frames) return g;
        lp.len = g.frames; lp.pos = 0; lp.gNow = 0;
        lp.bpm = g.bpm; lp.bars = bars; lp.beat = g.beat;
        lp.gain.store(1.0f);
        lp.state.store(1, std::memory_order_release);
        g.slot = slot;
        return g;
    }
    // ── repeat to renew ── (phrase_loop.h) the last bars held as a phrase; `since` = only sound from there on
    PhraseLoop phrase;
    long long capFrames() const { return capW_.load(std::memory_order_acquire); }
    Grab holdPhrase(int bars, long long since) {
        Grab g;
        if (phrase.state.load() != 0) { g.why = "a phrase is already going round"; return g; }
        g = cut(bars, 0.0f, since, [&](int L) { return L <= PhraseLoop::kMax ? phrase.store() : nullptr; });
        if (g.frames) phrase.start(g.frames, g.beat ? std::max(1, (int)std::lround(g.seconds * g.bpm / 240.0f)) : bars, g.bpm, g.beat, g.endAt);
        return g;
    }
    // the last `bars` bars that were heard, their seam crossed over, written to where `room(frames)` says. frames 0 = could not (why)
    template <class F> Grab cut(int bars, float bpm, long long since, F room) const {
        Grab g;
        const long long w = capW_.load(std::memory_order_acquire);
        const long long have = std::min<long long>(w - since, kCapN - kSR);
        if (have < 4 * kSR) { g.why = "not enough has played yet"; return g; }
        // the tempo, from the last 40 seconds
        const int an = (int)std::min<long long>(have, 40 * kSR);
        std::vector<float> mono((size_t)an);
        for (int i = 0; i < an; i++) { const size_t q = (size_t)((w - an + i) % kCapN) * 2; mono[(size_t)i] = 0.5f * (cap_[q] + cap_[q + 1]); }
        float period = 0.5f, conf = 0;
        if (bpm > 20.0f) { period = 60.0f / bpm; conf = 1.0f; g.beat = true; }
        else {
            g.beat = tempo(mono.data(), an, period, conf) && conf >= 0.18f;
            if (!g.beat) period = 0.5f;
        }
        double len = (double)bars * 4.0 * period * kSR;
        while (len > 32.0 * kSR) len *= 0.5;               // a loop is at most 32 seconds
        // the exact length: the one at which the music most resembles itself one loop earlier
        // (looked for within 3% of the count, when enough has been played to compare)
        if (g.beat && bpm <= 20.0f && have >= (long long)(2.06 * len) + kSR) {
            const int hop = 240, nb = (int)(2.06 * len / hop);
            std::vector<float> e((size_t)nb);
            for (int k = 0; k < nb; k++) {
                double s = 0; const long long a0 = w - (long long)(nb - k) * hop;
                for (int j = 0; j < hop; j += 2) { const size_t q = (size_t)((a0 + j) % kCapN) * 2; const float v = cap_[q] + cap_[q + 1]; s += (double)v * v; }
                e[(size_t)k] = (float)std::sqrt(s / (hop * 0.5));
            }
            const int L0 = (int)(len / hop), span = std::max(1, (int)(0.03 * L0));
            double best = -1; int bl = L0;
            for (int lag = L0 - span; lag <= L0 + span; lag++) {
                double s = 0, ea = 0, eb = 0;
                for (int k = nb - L0; k < nb; k++) { if (k - lag < 0) continue; s += (double)e[(size_t)k] * e[(size_t)(k - lag)]; ea += (double)e[(size_t)k] * e[(size_t)k]; eb += (double)e[(size_t)(k - lag)] * e[(size_t)(k - lag)]; }
                const double r = s / (std::sqrt(ea * eb) + 1e-12);
                if (r > best) { best = r; bl = lag; }
            }
            len = (double)bl * hop;
        }
        const int L = (int)len;
        // the seam: a clear beat gets a short one (30 ms: the hits stay sharp), a doubtful beat 250 ms, no beat a long soft one
        const int xf = g.beat ? (int)((conf >= 0.35f ? 0.03 : 0.25) * kSR) : std::min((int)(1.5 * kSR), L / 4);
        if (have < (long long)L + xf) { g.why = "not enough has played yet for a loop that long"; return g; }
        float* out = room(L);
        if (!out) { g.why = "that is too long to hold"; return g; }
        const long long s0 = w - L - xf;                    // seg[0]
        auto seg = [&](long long i, int c) { return cap_[(size_t)((s0 + i) % kCapN) * 2 + c]; };
        for (int i = 0; i < L; i++)
            for (int c = 0; c < 2; c++) {
                float v = seg((long long)xf + i, c);
                if (i >= L - xf) {
                    // the end of the loop turns into what was played just before its start,
                    // so going round again carries straight on
                    const float t = (float)(i - (L - xf) + 1) / (float)xf;
                    v = std::cos(t * 1.5707963f) * v + std::sin(t * 1.5707963f) * seg((long long)(i - (L - xf)), c);
                }
                out[(size_t)i * 2 + c] = v;
            }
        g.frames = L; g.endAt = w; g.bpm = g.beat ? 60.0f / period : 0.0f; g.conf = conf; g.seconds = (float)L / kSR;
        return g;
    }
    void removeLoop(int i) { if (i >= 0 && i < kLoops && loops[i].state.load() == 1) loops[i].state.store(2); }
    bool anyLoop() const { for (const Loop& l : loops) if (l.state.load() == 1 && l.gain.load() > 0.02f) return true; return false; }
    double played() const { return (double)capW_.load() / kSR; }      // seconds of the model heard so far

    // ── cue ──
    std::atomic<bool> cue{false};             // the model plays to the cue pair only: the room keeps the loops
    std::atomic<float> cueLevel{0.8f};
    std::atomic<float> dropSec{4.0f};         // how long the drop takes to cross over
    std::atomic<float> roomModel{1.0f};       // how much of the model is in the room right now (0 .. 1), for the screen
    std::atomic<float> cuePeak{0.0f};
    std::atomic<bool> dropping{false};
    void drop() { if (cue.load()) { dropping.store(true); cue.store(false); } }

    // audio thread. In: the model's stereo (L, R). Out: what the room gets in L, R
    // (the model as far as it is in the room, plus the loops) and what the cue pair gets.
    void process(float* L, float* R, int n, float* cueL, float* cueR) {
        long long w = capW_.load(std::memory_order_relaxed);
        const bool cueOn = cue.load(std::memory_order_relaxed);
        std::copy(L, L + n, cueL); std::copy(R, R + n, cueR);      // the headphones hear the model as it is
        phrase.process(L, R, n);                                   // the room hears the phrase, when one is held
        {   // what is being listened to is what a loop is cut from
            const float *cl = cueOn ? cueL : L, *cr = cueOn ? cueR : R;
            for (int i = 0; i < n; i++) { const size_t q = (size_t)((w + i) % kCapN) * 2; cap_[q] = cl[i]; cap_[q + 1] = cr[i]; }
        }
        capW_.store(w + n, std::memory_order_release);
        const bool drp = dropping.load(std::memory_order_relaxed);
        const float tgt = cueOn ? 0.0f : 1.0f;
        const float up = 1.0f / (std::max(0.05f, drp ? dropSec.load(std::memory_order_relaxed) : 0.25f) * kSR), dn = 1.0f / (0.4f * kSR);
        const float cgT = cueOn ? std::min(2.0f, std::max(0.0f, cueLevel.load(std::memory_order_relaxed))) : 0.0f;
        float x = x_, cg = cueG_, cpk = 0;
        int st[kLoops]; float gT[kLoops], lpk[kLoops];
        for (int k = 0; k < kLoops; k++) { st[k] = loops[k].state.load(std::memory_order_acquire); gT[k] = st[k] == 1 ? std::min(1.5f, std::max(0.0f, loops[k].gain.load(std::memory_order_relaxed))) : 0.0f; lpk[k] = 0; }
        for (int i = 0; i < n; i++) {
            if (x < tgt) x = std::min(tgt, x + up); else if (x > tgt) x = std::max(tgt, x - dn);
            const bool moving = x > 0.0f && x < 1.0f;
            const float gm = moving ? std::sin(x * 1.5707963f) : x;             // equal power while it crosses
            const float duck = drp ? (moving ? std::cos(x * 1.5707963f) : 1.0f - x) : 1.0f;
            cg += (cgT - cg) * 0.0005f;
            const float ml = L[i], mr = R[i];
            cueL[i] *= cg; cueR[i] *= cg;
            const float ca = std::fabs(cueL[i]); if (ca > cpk) cpk = ca;
            float sl = 0, sr = 0;
            for (int k = 0; k < kLoops; k++) {
                if (!st[k]) continue;
                Loop& lp = loops[k];
                lp.gNow += (gT[k] - lp.gNow) * 0.0006f;
                const float a = lp.buf[(size_t)lp.pos * 2] * lp.gNow, b = lp.buf[(size_t)lp.pos * 2 + 1] * lp.gNow;
                sl += a; sr += b;
                const float pa = std::fabs(a); if (pa > lpk[k]) lpk[k] = pa;
                if (++lp.pos >= lp.len) lp.pos = 0;
            }
            L[i] = ml * gm + duck * sl; R[i] = mr * gm + duck * sr;
        }
        for (int k = 0; k < kLoops; k++) {
            if (!st[k]) continue;
            loops[k].peak.store(std::max(lpk[k], loops[k].peak.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
            if (st[k] == 2 && loops[k].gNow < 1e-4f) loops[k].state.store(0, std::memory_order_release);
        }
        if (drp && x >= 1.0f) {
            // the drop has landed: the model has the room, the loops are down (their faders bring them back)
            for (int k = 0; k < kLoops; k++) if (st[k] == 1) { loops[k].gain.store(0.0f); loops[k].gNow = 0; }
            dropping.store(false);
        }
        sup.shape(L, R, n);                    // the room only: the headphones hear the model as it is
        x_ = x; cueG_ = cg;
        roomModel.store(x, std::memory_order_relaxed);
        cuePeak.store(std::max(cpk, cuePeak.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
    }

    // ── listening ──
    // The beat of a passage (mono, 48 kHz): seconds from one beat to the next, and how sure (0 .. 1).
    static bool tempo(const float* x, int n, float& period, float& conf) {
        const int hop = 480, nb = n / hop;
        if (nb < 400) return false;
        std::vector<float> f((size_t)nb, 0.0f);
        float prev = 0; double mean = 0;
        for (int k = 0; k < nb; k++) {
            double s = 0; for (int j = 0; j < hop; j++) { const float v = x[(size_t)k * hop + j]; s += (double)v * v; }
            const float e = std::log(1.0f + 1000.0f * (float)std::sqrt(s / hop));
            f[(size_t)k] = k ? std::max(0.0f, e - prev) : 0.0f; prev = e; mean += f[(size_t)k];
        }
        mean /= nb;
        double r0 = 0; for (float& v : f) { v -= (float)mean; r0 += (double)v * v; }
        if (r0 < 1e-9) return false;
        // 50 to 200 beats a minute, leaning towards 100
        std::vector<double> r(131, 0.0);
        double best = -1e9; int bl = 0;
        for (int lag = 30; lag <= 120; lag++) {
            double s = 0; for (int k = lag; k < nb; k++) s += (double)f[(size_t)k] * f[(size_t)(k - lag)];
            // a beat repeats at twice its length too: counting that in tells a beat from one stray echo
            double s2 = 0; if (2 * lag < nb) for (int k = 2 * lag; k < nb; k++) s2 += (double)f[(size_t)k] * f[(size_t)(k - 2 * lag)];
            r[(size_t)lag] = (s + 0.5 * s2) / (1.5 * r0);
            const double oct = std::log2(lag * 0.01 / 0.6), wgt = std::exp(-0.5 * oct * oct / (0.9 * 0.9));
            if (r[(size_t)lag] * wgt > best) { best = r[(size_t)lag] * wgt; bl = lag; }
        }
        if (bl <= 30 || bl >= 120) { period = bl * 0.01f; conf = (float)std::max(0.0, r[(size_t)bl]); return conf > 0; }
        const double a = r[(size_t)bl - 1], b = r[(size_t)bl], c = r[(size_t)bl + 1], den = a - 2 * b + c;
        const double off = std::fabs(den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
        double per = bl + std::max(-0.5, std::min(0.5, off));      // in hops of 10 ms
        conf = (float)std::max(0.0, b);
        // the same beat measured over 4, then 16 beats: a small error in one beat is a large one over a loop
        for (int m : {4, 16}) {
            const int c0 = (int)std::lround(per * m), sp = std::max(2, (int)(0.02 * c0));
            if (c0 + sp + 1 >= nb / 2) break;
            double bb = -1e18; int bi = c0; std::vector<double> rr((size_t)(2 * sp + 3), 0.0);
            for (int lag = c0 - sp - 1; lag <= c0 + sp + 1; lag++) {
                double s = 0; for (int k = lag; k < nb; k++) s += (double)f[(size_t)k] * f[(size_t)(k - lag)];
                s /= (double)(nb - lag);
                rr[(size_t)(lag - (c0 - sp - 1))] = s;
                if (lag >= c0 - sp && lag <= c0 + sp && s > bb) { bb = s; bi = lag; }
            }
            const double a2 = rr[(size_t)(bi - 1 - (c0 - sp - 1))], b2 = rr[(size_t)(bi - (c0 - sp - 1))], c2 = rr[(size_t)(bi + 1 - (c0 - sp - 1))], d2 = a2 - 2 * b2 + c2;
            if (b2 <= 0) break;
            per = (bi + (std::fabs(d2) > 1e-18 ? std::max(-0.5, std::min(0.5, 0.5 * (a2 - c2) / d2)) : 0.0)) / m;
        }
        period = (float)(per * 0.01);
        return true;
    }
    // The note one voice or one instrument is sounding (YIN). x: mono at 48 kHz, n >= 4096 (the newest
    // samples last). hz 0 = nothing with a pitch; sure 0 .. 1 = how clearly it is one note; rms = its level.
    // lowHz: nothing under this is listened to (60 for a voice, 200 for a harmonica or a flute). The room's
    // music is mostly bass, so a high cut-off is what keeps the reader on the instrument when music is in the mic.
    static void pitch(const float* x, int n, float& hz, float& sure, float& rms, float lowHz = 60.0f) {
        hz = 0; sure = 0; rms = 0;
        const int N = 2048, W = 1024, tmin = 10;                  // at 24 kHz: up to 2400 Hz
        const int tmax = std::min(380, std::max(40, (int)(24000.0f / std::max(40.0f, lowHz * 0.9f))));
        if (n < 2 * N) return;
        float y[N];
        const float* s = x + (n - 2 * N);
        const float k = 1.0f - std::exp(-6.2831853f * std::max(30.0f, lowHz * 0.8f) / 24000.0f);
        float l1 = 0, l2 = 0, l3 = 0; double sq = 0;
        for (int pass = 0; pass < 2; pass++) {      // the first pass only settles the filter
            sq = 0;
            for (int i = 0; i < N; i++) {
                const float a = 0.25f * s[2 * i ? 2 * i - 1 : 0] + 0.5f * s[2 * i] + 0.25f * s[2 * i + 1];
                l1 += (a - l1) * k; const float h1 = a - l1;
                l2 += (h1 - l2) * k; const float h2 = h1 - l2;
                l3 += (h2 - l3) * k; const float h3 = h2 - l3;      // three in a row: 18 dB an octave under the cut-off
                y[i] = h3; sq += (double)h3 * h3;
            }
        }
        rms = (float)std::sqrt(sq / N);
        if (rms < 1e-5f) return;
        float d[382]; d[0] = 1;
        double run = 0;
        for (int t = 1; t <= tmax + 1; t++) {
            double a = 0;
            for (int j = 0; j < W && j + t < N; j++) { const float df = y[j] - y[j + t]; a += (double)df * df; }
            run += a;
            d[t] = run > 0 ? (float)(a * t / run) : 1.0f;
        }
        int bt = -1;
        for (int t = tmin; t <= tmax; t++)
            if (d[t] < 0.15f) { while (t + 1 <= tmax && d[t + 1] < d[t]) t++; bt = t; break; }
        if (bt < 0) { float m = 1e9f; for (int t = tmin; t <= tmax; t++) if (d[t] < m) { m = d[t]; bt = t; } }
        if (bt <= tmin || bt >= tmax) { sure = 0; return; }
        const float a = d[bt - 1], b = d[bt], c = d[bt + 1], den = a - 2 * b + c;
        const float off = std::fabs(den) > 1e-9f ? 0.5f * (a - c) / den : 0.0f;
        hz = 24000.0f / ((float)bt + std::max(-0.5f, std::min(0.5f, off)));
        sure = std::max(0.0f, 1.0f - b);
    }

private:
    std::vector<float> mic_, cap_;
    std::atomic<long long> micW_{0}, capW_{0};
    float x_ = 1.0f, cueG_ = 0.0f;
};
