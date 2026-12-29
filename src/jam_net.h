// A second Mac's sound over a cable (USB-C / Thunderbolt between the two): UDP in, a small buffer, stereo out.
// Packets: port 47800, 48 kHz stereo float32 interleaved, 120 frames each, little-endian. 24-byte header: "AVAL",
// u16 version 1, u16 channels 2, u32 rate 48000, u32 sequence, u64 frame position; then 960 bytes of audio.
// One network thread writes, the audio thread reads: no locks, no waiting. The two Macs' clocks are never quite equal,
// so the reader runs very slightly fast or slow (a resampler) to keep the buffer where it was set.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <mutex>
#include <vector>
#include <chrono>

class JamNet {
public:
    static constexpr int kPort = 47800, kF = 120, kHead = 24, kBytes = kHead + kF * 8, kSlots = 512;
    std::atomic<float> volume{1.0f}, bufferMs{20.0f};
    std::atomic<bool>  hear{true};              // also in the room, not only on the bed
    // for the screen
    std::atomic<float> level{0}, fillMs{0}, ppm{0};      // loudest lately · what is held now · how far apart the clocks are
    std::atomic<long>  packets{0}, lost{0}, late{0}, gaps{0}, bad{0};      // gaps = times the sound had to fade out
    std::atomic<bool>  sounding{false};
    JamNet() { for (auto& s : slot_) s.tag.store(-1); makeTable(); }
    ~JamNet() { stop(); }

    // network thread: one packet
    bool push(const uint8_t* b, int len) {
        uint16_t ver, ch; uint32_t rate, seq; uint64_t pos;
        if (len != kBytes || std::memcmp(b, "AVAL", 4)) { bad++; return false; }
        std::memcpy(&ver, b + 4, 2); std::memcpy(&ch, b + 6, 2); std::memcpy(&rate, b + 8, 4); std::memcpy(&seq, b + 12, 4); std::memcpy(&pos, b + 16, 8);
        if (ver != 1 || ch != 2 || rate != 48000) { bad++; return false; }
        const long long p = (long long)pos; long long v = -1;
        if (have_) { const long long d = p - base_; if (d % kF == 0) v = voff_ + d / kF; }
        const long long h = head_.load(std::memory_order_relaxed);
        if (v >= 0 && v < h - 200) v = -1;
        const bool old = v >= 0 && v < h && (v < start_.load(std::memory_order_relaxed) || slot_[v % kSlots].tag.load(std::memory_order_relaxed) == v || v * kF < readAt_.load(std::memory_order_relaxed));
        behind_ = old ? behind_ + 1 : 0;
        if (v < 0 || v > h + 200 || behind_ > 20) {      // the first packet, or the sender started again: a new stream, well clear of the old one
            have_ = true; base_ = p; voff_ = h + 2 * kSlots; v = voff_; behind_ = 0;
            head_.store(v, std::memory_order_release); start_.store(v, std::memory_order_release);
        } else if (old) { late++; packets++; touch(); return true; }
        Slot& s = slot_[v % kSlots]; s.tag.store(-1, std::memory_order_release); std::atomic_thread_fence(std::memory_order_release);
        float x[kF * 2]; std::memcpy(x, b + kHead, sizeof x);
        for (int i = 0; i < kF * 2; i++) s.d[i].store(std::isfinite(x[i]) ? std::min(4.0f, std::max(-4.0f, x[i])) : 0.0f, std::memory_order_relaxed);
        s.tag.store(v, std::memory_order_release);
        const long long h2 = head_.load(std::memory_order_relaxed);
        if (v >= h2) { lost += (long)(v - h2); head_.store(v + 1, std::memory_order_release); } else if (lost.load() > 0) lost--;      // it came after all, in time
        packets++; touch(); return true;
    }

    // audio thread: n frames, always filled (silence when there is nothing). True while something sounds
    bool read(float* L, float* R, int n) {
        const float v1 = std::min(4.0f, std::max(0.0f, volume.load(std::memory_order_relaxed)));
        const long long start = start_.load(std::memory_order_acquire) * kF, head = head_.load(std::memory_order_acquire) * kF;
        const double T = std::min(200.0f, std::max(5.0f, bufferMs.load(std::memory_order_relaxed))) * 48.0;
        std::fill(L, L + n, 0.0f); std::fill(R, R + n, 0.0f);
        if (playing_ && rp_ < (double)start) { playing_ = false; g_ = 0; }      // a new stream: begin again
        if (!playing_ && head > 0 && (double)(head - std::max(start, waitFrom_)) >= T + n) {
            playing_ = true; rp_ = (double)head - T - n; avg_ = T; g_ = 0; seek_ = false;      // what was learned about the clocks (int_) is kept
        }
        if (!playing_ || n > kMax) { fade(n); g0_ = v1; return false; }
        // how much is left once this block is taken, against what was asked for
        const double dt = n / 48000.0; avg_ += ((double)head - rp_ - n - avg_) * std::min(1.0, dt / 0.7);
        const double e = (avg_ - T) / 48000.0;
        if (std::fabs(e) > 0.015) seek_ = true;                                  // far off (the setting was moved, a long stall): jump, under a short fade
        else int_ = std::min(0.002, std::max(-0.002, int_ + 0.004 * e * dt));
        const double ratio = 1.0 + std::min(0.004, std::max(-0.004, 0.13 * e + int_));
        fillMs.store((float)(avg_ / 48.0), std::memory_order_relaxed); ppm.store((float)(int_ * 1e6), std::memory_order_relaxed);
        // this block's stretch of the stream, taken out of the slots once
        long long i0 = gather(n, ratio); float pk = 0; bool dry = false;
        for (int i = 0; i < n; i++) {
            long long f = (long long)std::floor(rp_); int k = (int)(f - i0);
            const bool whole = miss_[k + kLook + kTaps / 2 + 1] == miss_[k - kTaps / 2];      // nothing missing from here to a little ahead
            const float want = whole && !seek_ ? 1.0f : 0.0f; g_ = g_ < want ? std::min(1.0f, g_ + 1.0f / kF) : std::max(0.0f, g_ - 1.0f / kF);
            if (g_ > 0) {
                const float ph = (float)(rp_ - (double)f) * kPh; const int a = std::min(kPh - 1, (int)ph); const float fr = ph - a; const float *w = tab_[a], *w2 = tab_[a + 1]; float l = 0, r = 0;
                const float* x = &buf_[2 * (k - kTaps / 2 + 1)];
                for (int t = 0; t < kTaps; t++) { const float c = w[t] + fr * (w2[t] - w[t]); l += c * x[2 * t]; r += c * x[2 * t + 1]; }
                const float g = g_ * g_ * (3 - 2 * g_) * (g0_ + (v1 - g0_) * (i + 1) / n); L[i] = l * g; R[i] = r * g; pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
            }
            const bool on = g_ > 0; if (was_ && !on) gaps.fetch_add(1, std::memory_order_relaxed); was_ = on;
            rp_ += ratio;
            if (seek_ && g_ <= 0) { seek_ = false; rp_ = (double)head - T - (n - 1 - i); avg_ = T; if (i + 1 < n) i0 = gather(n - 1 - i, ratio); }
            if (rp_ >= (double)head) { dry = true; break; }
        }
        g0_ = v1; readAt_.store((long long)rp_, std::memory_order_relaxed);
        if (dry) { playing_ = false; g_ = 0; waitFrom_ = head; }                  // it ran out (already faded): fill the buffer before starting again
        level.store(std::max(pk, level.load(std::memory_order_relaxed) * (float)std::exp(-dt / 0.35)), std::memory_order_relaxed); sounding.store(playing_ && g_ > 0, std::memory_order_relaxed);
        return true;
    }
    bool connected() const { return packets.load() > 0 && nowMs() - lastMs_.load() < 500; }

    // the cable (jam_net.mm): listens only on a wired link between two computers, never on Wi-Fi
    void start(); void stop();
    bool listening() const { return run_.load(); }
    std::string status();                       // our address on the cable, or empty when there is no cable
    std::string from();                         // who is sending
    static long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
private:
    static constexpr int kTaps = 16, kPh = 256, kLook = kF, kMax = 4096, kSpan = kMax + 600;
    struct Slot { std::atomic<long long> tag; std::atomic<float> d[kF * 2]; };
    Slot slot_[kSlots];
    std::atomic<long long> head_{0}, start_{0}, readAt_{0}, lastMs_{0};      // in packets: one past the newest · where this stream began; readAt_ in frames
    bool have_ = false; long long base_ = 0, voff_ = 0; int behind_ = 0;      // network thread
    bool playing_ = false, seek_ = false, was_ = false; double rp_ = 0, avg_ = 0, int_ = 0; long long waitFrom_ = 0; float g_ = 0, g0_ = 1;      // audio thread
    float tab_[kPh + 1][kTaps], buf_[kSpan * 2]; int miss_[kSpan + 1];
    std::atomic<bool> run_{false}; std::thread th_; std::mutex mx_; std::string addr_, from_;
    void loop();
    void touch() { lastMs_.store(nowMs(), std::memory_order_relaxed); }
    void fade(int n) { level.store(level.load(std::memory_order_relaxed) * (float)std::exp(-n / 48000.0 / 0.35), std::memory_order_relaxed); fillMs.store(0, std::memory_order_relaxed); sounding.store(false, std::memory_order_relaxed); was_ = false; }
    long long gather(int n, double ratio) {
        const long long i0 = (long long)std::floor(rp_) - kTaps; const int cnt = std::min(kSpan, (int)(n * ratio) + kTaps * 3 + kLook + 8); miss_[0] = 0;
        for (int i = 0; i < cnt;) {
            const long long f = i0 + i; long long p = f >= 0 ? f / kF : -1; const int o = f >= 0 ? (int)(f - p * kF) : 0, m = std::min(cnt - i, f >= 0 ? kF - o : 1);
            Slot* s = p >= 0 ? &slot_[p % kSlots] : nullptr; bool ok = s && s->tag.load(std::memory_order_acquire) == p;
            if (ok) { for (int j = 0; j < m * 2; j++) buf_[2 * i + j] = s->d[2 * o + j].load(std::memory_order_relaxed); std::atomic_thread_fence(std::memory_order_acquire); ok = s->tag.load(std::memory_order_relaxed) == p; }
            if (!ok) std::memset(&buf_[2 * i], 0, sizeof(float) * 2 * m);
            for (int j = 0; j < m; j++) miss_[i + j + 1] = miss_[i + j] + !ok;
            i += m;
        }
        return i0;
    }
    void makeTable() {      // windowed sinc: flat to ~20 kHz whatever the fraction
        auto bes = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x / (2 * k) * x / (2 * k); s += t; } return s; };
        for (int p = 0; p <= kPh; p++) { double sum = 0; for (int t = 0; t < kTaps; t++) { const double x = t - (kTaps / 2 - 1) - (double)p / kPh, u = x / (kTaps / 2); const double w = std::fabs(u) >= 1 ? 0 : bes(7 * std::sqrt(1 - u * u)) / bes(7), s = std::fabs(x) < 1e-9 ? 1 : std::sin(M_PI * x) / (M_PI * x); tab_[p][t] = (float)(w * s); sum += w * s; } for (float& c : tab_[p]) c = (float)(c / sum); }
    }
};
