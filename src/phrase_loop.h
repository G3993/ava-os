// AVA OS — repeat to renew (Artifact > Create > LIVE).
//
// The model never says the same thing twice, so nobody can learn what it plays. This holds
// its last few bars as a phrase and goes round them. Every half bar the dice are thrown: with
// the chance `renew` that half bar is what the model is playing now, and it is KEPT, so the
// next time round it is part of the phrase. 0 = the same phrase for ever, 1 = always new
// (the phrase is out of the way and the model is heard as it is). The idea is the "deja vu"
// knob of Mutable Instruments' Marbles, on sound instead of on random voltages.
//
// The model keeps no clock, so its new half bar is taken from a moment ago (`delay`, at most a
// bar), chosen so its beat falls on the phrase's beat.
//
// process() runs on the audio thread: it never blocks or allocates. The rest is the window's thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

class PhraseLoop {
public:
    static constexpr int kSR = 48000;
    static constexpr int kMax = kSR * 33;      // the longest phrase
    static constexpr int kRawN = kSR * 16;     // the model as it came: what new half bars are taken from
    static constexpr int kSteps = 32;

    PhraseLoop() : buf_((size_t)kMax * 2, 0.0f), raw_((size_t)kRawN * 2, 0.0f) {}

    std::atomic<float> renew{1.0f};            // 0 the same again .. 1 always new
    std::atomic<float> level{1.0f};            // the journey's level now: a phrase kept at a low point still rises with a peak
    std::atomic<int> fresh{0};                 // renew this many half bars whatever the dice say (the NEW button)
    // for the screen
    std::atomic<int> state{0};                 // 0 off · 1 going round · 2 handing back to the model
    std::atomic<int> at{0};                    // the half bar it is in
    std::atomic<int> age[kSteps] = {};         // how many times each has come round unchanged
    std::atomic<bool> renewing{false};
    std::atomic<int> changes{0};
    int len = 0, steps = 0, bars = 0; float bpm = 0; bool beat = false;     // written while state is 0

    float* store() { return buf_.data(); }     // fill len frames of it (while state is 0), then start()
    // endAt: frames() at the end of the passage the phrase was cut from, so it carries straight on
    void start(int L, int nb, float tempo, bool hasBeat, long long endAt) {
        if (state.load(std::memory_order_acquire) != 0 || L < kSR / 2 || L > kMax) return;
        len = L; bars = nb; bpm = tempo; beat = hasBeat;
        steps = std::min((int)kSteps, std::max(2, hasBeat ? nb * 2 : nb));
        for (auto& a : age) a.store(0);
        const float lv = std::max(0.05f, level.load());
        for (float& l : lv_) l = lv;
        base_.store(endAt); delay.store(0); fresh.store(0); changes.store(0);
        step_ = -1; r_ = 0; rT_ = 0; e_ = 0; d_ = 0; g_ = 1;
        makeTemplate();
        state.store(1, std::memory_order_release);
    }
    void stop() { int one = 1; state.compare_exchange_strong(one, 2); }
    bool on() const { return state.load(std::memory_order_acquire) == 1; }
    long long frames() const { return w_.load(std::memory_order_acquire); }
    std::atomic<int> delay{0};                 // frames: how long ago a new half bar is taken from

    // audio thread. L, R: the model in, what is heard out.
    void process(float* L, float* R, int n) {
        const long long w = w_.load(std::memory_order_relaxed);
        for (int i = 0; i < n; i++) {
            const size_t q = (size_t)((w + i) % kRawN) * 2; raw_[q] = L[i]; raw_[q + 1] = R[i];
            const float m = 0.5f * (L[i] + R[i]); nowMs_ += (m * m - nowMs_) * (1.0f / (0.4f * kSR));
        }
        w_.store(w + n, std::memory_order_release);
        const int st = state.load(std::memory_order_acquire);
        if (st == 0) return;
        const long long base = base_.load(std::memory_order_relaxed);
        const float lvNow = std::max(0.0f, level.load(std::memory_order_relaxed));
        const float eT = st == 1 ? 1.0f : 0.0f, eS = 1.0f / ((beat ? 0.06f : 0.6f) * kSR), rS = 1.0f / ((beat ? 0.04f : 0.7f) * kSR);
        for (int i = 0; i < n; i++) {
            const long long t = w + i;
            const int pos = (int)((t - base) % len);
            const int s = std::min(steps - 1, (int)((long long)pos * steps / len));
            if (s != step_) next(s, st == 1);
            if (e_ < eT) e_ = std::min(eT, e_ + eS); else if (e_ > eT) e_ = std::max(eT, e_ - eS);
            if (r_ < rT_) r_ = std::min(rT_, r_ + rS); else if (r_ > rT_) r_ = std::max(rT_, r_ - rS);
            float* b = &buf_[(size_t)pos * 2];
            g_ += (std::min(4.0f, lvNow / lv_[s]) - g_) * (1.0f / (0.05f * kSR));
            const float hc = r_ > 0 ? std::cos(r_ * 1.5707963f) : 1.0f, hs = r_ > 0 ? std::sin(r_ * 1.5707963f) : 0.0f;
            float ol = b[0] * g_, orr = b[1] * g_;
            if (r_ > 0) {
                const size_t q = (size_t)((t - d_) % kRawN) * 2;
                // where old and new are the same sound (the same drum on the same beat) an even-power
                // fade would double it, and again every time round: take back as much as they are alike
                const float ho = 0.5f * (ol + orr), hn = 0.5f * (raw_[q] + raw_[q + 1]), k = 1.0f / (0.004f * kSR);
                xy_ += (ho * hn - xy_) * k; xx_ += (ho * ho - xx_) * k; yy_ += (hn * hn - yy_) * k;
                const float px = hc * hc * xx_ + hs * hs * yy_, like = px > 1e-10f ? 2.0f * hc * hs * std::max(0.0f, xy_) / px : 0.0f;
                const float even = 1.0f / std::sqrt(1.0f + std::min(1.0f, like));
                ol = even * (hc * ol + hs * raw_[q]); orr = even * (hc * orr + hs * raw_[q + 1]);
                // kept as heard, written at the level this half bar's sound is stored at
                const float back = 1.0f / std::max(0.05f, g_);
                b[0] = ol * back; b[1] = orr * back;
            }
            const float m = 0.5f * (ol + orr); heldMs_ += (m * m - heldMs_) * (1.0f / (4.0f * kSR));
            if (e_ < 1.0f) {
                const float a = std::sin(e_ * 1.5707963f), c = std::cos(e_ * 1.5707963f);
                ol = a * ol + c * L[i]; orr = a * orr + c * R[i];
            }
            L[i] = ol; R[i] = orr;
        }
        if (st == 2 && e_ <= 0.0f) { renewing.store(false); state.store(0, std::memory_order_release); }
    }

    // the window's thread, a few times a second: where the model's beat is against the phrase's
    void align() {
        if (!on() || !beat || bpm <= 0) { delay.store(0); return; }
        const int hop = 480;
        const int bar = std::max(20, (int)std::lround((double)len * 2.0 / steps / hop));      // hops of 10 ms in a bar
        const long long w = frames();
        const int nb = std::min((int)(8 * kSR), bar * hop * 4) / hop;
        if (w < (long long)(nb + 2) * hop || (int)tmpl_.size() != bar) { delay.store(0); return; }
        std::vector<float> f((size_t)bar, 0.0f); float prev = 0;
        const long long base = base_.load();
        for (int k = 0; k < nb; k++) {
            const long long a = w - (long long)(nb - k) * hop; double s = 0;
            for (int j = 0; j < hop; j += 2) { const size_t q = (size_t)((a + j) % kRawN) * 2; const float v = raw_[q] + raw_[q + 1]; s += (double)v * v; }
            const float e = std::log(1.0f + 1000.0f * (float)std::sqrt(s / hop));
            if (k) f[(size_t)(((a - base) % len + len) % len / hop % bar)] += std::max(0.0f, e - prev);
            prev = e;
        }
        level0(f);
        double best = -1e18, at0 = 0; int bd = 0;
        for (int d = 0; d < bar; d++) {
            double s = 0; for (int k = 0; k < bar; k++) s += (double)tmpl_[(size_t)((k + d) % bar)] * f[(size_t)k];
            if (d == 0) at0 = s;
            s *= 1.0 - 0.1 * d / bar;          // nearly as good and sooner is better
            if (s > best) { best = s; bd = d; }
        }
        if (at0 > 0.92 * best) bd = 0;
        delay.store(bd * hop);
    }

private:
    void next(int s, bool may) {
        if (step_ >= 0) age[step_].store(rT_ > 0 ? 0 : std::min(999, age[step_].load(std::memory_order_relaxed) + 1), std::memory_order_relaxed);
        const bool was = rT_ > 0;
        step_ = s; at.store(s, std::memory_order_relaxed);
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        const int must = fresh.load(std::memory_order_relaxed);
        // the model has gone quiet (or was asked to leave space): keep the phrase, do not punch a hole in it
        const bool there = nowMs_ > 1e-7f && nowMs_ > heldMs_ * 0.004f;
        const bool yes = may && there && (must > 0 || (float)(rng_ >> 8) / 16777216.0f < renew.load(std::memory_order_relaxed));
        if (yes) {
            if (must > 0) fresh.store(must - 1, std::memory_order_relaxed);
            if (!was && r_ <= 0) d_ = delay.load(std::memory_order_relaxed);      // two in a row are one continuous passage
            changes.fetch_add(1, std::memory_order_relaxed);
            // this half bar will hold sound at today's level (kept whole: the old sound is on its way out)
            lv_[s] = std::max(0.05f, level.load(std::memory_order_relaxed));
        }
        rT_ = yes ? 1.0f : 0.0f;
        renewing.store(yes, std::memory_order_relaxed);
    }
    void makeTemplate() {
        const int hop = 480, bar = std::max(20, (int)std::lround((double)len * 2.0 / steps / hop)), nb = len / hop;
        tmpl_.assign((size_t)bar, 0.0f); float prev = 0;
        for (int k = 0; k < nb; k++) {
            double s = 0; for (int j = 0; j < hop; j += 2) { const size_t q = ((size_t)k * hop + j) * 2; const float v = buf_[q] + buf_[q + 1]; s += (double)v * v; }
            const float e = std::log(1.0f + 1000.0f * (float)std::sqrt(s / hop));
            if (k) tmpl_[(size_t)(k % bar)] += std::max(0.0f, e - prev);
            prev = e;
        }
        level0(tmpl_);
    }
    static void level0(std::vector<float>& f) {      // smoothed over 30 ms, its mean taken off
        std::vector<float> g(f); const int n = (int)f.size(); double m = 0;
        for (int i = 0; i < n; i++) { f[(size_t)i] = 0.25f * g[(size_t)((i + n - 1) % n)] + 0.5f * g[(size_t)i] + 0.25f * g[(size_t)((i + 1) % n)]; m += f[(size_t)i]; }
        for (float& v : f) v -= (float)(m / n);
    }
    std::vector<float> buf_, raw_, tmpl_;
    std::atomic<long long> w_{0}, base_{0};
    float lv_[kSteps] = {};
    int step_ = -1, d_ = 0; float r_ = 0, rT_ = 0, e_ = 0, g_ = 1, nowMs_ = 0, heldMs_ = 0, xy_ = 0, xx_ = 0, yy_ = 0;
    unsigned rng_ = 0x9E3779B9u;
};
