// AVA OS — the model as an accompanist (Artifact > Create > LIVE > SUPPORT).
//
// Left to itself the model plays as if it were alone. This listens to the
// people in the room through the mic and has the model do what a good
// accompanist does when somebody else starts playing:
//   step back      its level comes down while you play, and comes back in your rests
//   make room      a dip is cut out of its sound where your instrument sits
//   leave space    it plays fewer notes and wanders less (the app hands these to the model)
//   answer         when your phrase ends it comes forward for a moment
//
// What is hard about it: the mic hears the model too (the speakers are in the
// room). So the mic's level is not "you". The part of the mic that rises and
// falls with the model is taken to be the model coming back through the room,
// and only what is left over counts as you.
//
// hearMic() and shape() run on the audio thread and never block or allocate.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

class JamSupport {
public:
    static constexpr int kSR = 48000;

    // ── what you set ──
    std::atomic<float> amount{0.0f};      // 0 the model leads (nothing here is done) .. 1 it supports
    std::atomic<float> duckDb{9.0f};      // how far it steps back while you play, at full support
    std::atomic<float> roomDb{7.0f};      // how deep the dip where your instrument sits
    std::atomic<float> space{0.6f};       // how much it thins out and settles (0 .. 1)
    std::atomic<float> answer{0.5f};      // how much it comes forward after your phrase (0 .. 1)
    std::atomic<bool> layOut{false};      // sit out: the machine is silent until this is let go
    std::atomic<float> backSec{1.4f};     // how long it takes to come back when you stop

    // ── what it hears (for the screen and for the app's steering) ──
    std::atomic<float> you{0.0f};         // 0 .. 1: you are playing right now
    std::atomic<float> youDb{-120.0f};    // how far you are over the room (the model in the mic, and the noise), dB
    std::atomic<float> notes{0.0f};       // notes a second you are playing
    std::atomic<float> centreHz{0.0f};    // where your sound sits (0 = not heard yet)
    std::atomic<float> gainDb{0.0f};      // what is being done to the model's level right now
    std::atomic<float> dipDb{0.0f};       // and the depth of the dip
    std::atomic<float> bleedDb{-120.0f};  // how much of the model the mic hears (dB under what was sent out)
    std::atomic<bool> micLive{false};     // the mic is being heard at all

    // audio thread: the mic as it came (before its effects)
    void hearMic(const float* L, const float* R, int n) {
        if (n <= 0) return;
        static const float kHz[kB - 1] = {160, 320, 640, 1280, 2560, 5120};
        if (kA_[0] == 0) for (int k = 0; k < kB - 1; k++) kA_[k] = 1.0f - std::exp(-6.2831853f * kHz[k] / kSR);
        const float hp = 1.0f - std::exp(-6.2831853f * 100.0f / kSR);      // the bed shakes under 80 Hz: none of that is an instrument
        double e[kB] = {0}, all = 0;
        for (int i = 0; i < n; i++) {
            const float x0 = 0.5f * (L[i] + R[i]);
            h1_ += (x0 - h1_) * hp; const float a = x0 - h1_;
            h2_ += (a - h2_) * hp; const float x = a - h2_;
            all += (double)x * x;
            float prev = 0;
            for (int k = 0; k < kB - 1; k++) { lp_[k] += (x - lp_[k]) * kA_[k]; const float b = lp_[k] - prev; prev = lp_[k]; e[k] += (double)b * b; }
            const float hi = x - prev; e[kB - 1] += (double)hi * hi;
        }
        const float T = (float)n / kSR, p = (float)(all / n);
        micP_ += (p - micP_) * std::min(1.0f, T / 0.12f);                   // the same smoothing as the model's side, so the two can be compared
        micFast_ += (p - micFast_) * std::min(1.0f, T / (p > micFast_ ? 0.008f : 0.09f));
        micSlow_ += (p - micSlow_) * std::min(1.0f, T / 0.35f);
        for (int k = 0; k < kB; k++) bandP_[k] += ((float)(e[k] / n) - bandP_[k]) * std::min(1.0f, T / 0.25f);
        micT_ += T;
        heard_ = true;
    }

    // audio thread: what the machine is about to play into the room (the model and its loops), shaped in place
    void shape(float* L, float* R, int n) {
        if (n <= 0) return;
        const float T = (float)n / kSR;
        const float amt = std::min(1.0f, std::max(0.0f, amount.load(std::memory_order_relaxed)));
        // 1. what went out last time, as the mic will hear it: the same high-pass and smoothing
        const float hp = 1.0f - std::exp(-6.2831853f * 100.0f / kSR);
        double all = 0;
        for (int i = 0; i < n; i++) {
            const float x0 = 0.5f * (L[i] + R[i]) * gNow_;                  // near enough: the level as it leaves, before this block's own change
            m1_ += (x0 - m1_) * hp; const float a = x0 - m1_;
            m2_ += (a - m2_) * hp; const float x = a - m2_;
            all += (double)x * x;
        }
        modP_ += ((float)(all / n) - modP_) * std::min(1.0f, T / 0.12f);
        listen(T);
        // 2. where the level and the dip should be
        const float y = you_;
        const float lift = amt * std::min(1.0f, std::max(0.0f, answer.load(std::memory_order_relaxed))) * 3.0f * lift_;
        const bool out = layOut.load(std::memory_order_relaxed);
        const float wantDb = out ? -80.0f : -amt * std::min(24.0f, std::max(0.0f, duckDb.load(std::memory_order_relaxed))) * y + lift;
        const float back = std::min(8.0f, std::max(0.2f, backSec.load(std::memory_order_relaxed)));
        dbNow_ += (wantDb - dbNow_) * std::min(1.0f, T / (out ? 0.5f : wantDb < dbNow_ ? 0.22f : back * 0.5f));
        const float wantDip = -amt * std::min(18.0f, std::max(0.0f, roomDb.load(std::memory_order_relaxed))) * y * (fc_ > 0 ? 1.0f : 0.0f);
        dipNow_ += (wantDip - dipNow_) * std::min(1.0f, T / (wantDip < dipNow_ ? 0.3f : back * 0.5f));
        const float g1 = std::pow(10.0f, dbNow_ / 20.0f), g0 = gNow_;
        // 3. the dip: one wide bell, cut only, where your instrument's sound sits
        const bool dip = dipNow_ < -0.05f && fcNow_ > 0;
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        if (dip) {
            const float A = std::pow(10.0f, dipNow_ / 40.0f), w = 6.2831853f * fcNow_ / kSR, al = std::sin(w) / (2.0f * 0.8f), c = std::cos(w);
            const float a0 = 1.0f + al / A;
            b0 = (1.0f + al * A) / a0; b1 = -2.0f * c / a0; b2 = (1.0f - al * A) / a0; a1 = -2.0f * c / a0; a2 = (1.0f - al / A) / a0;
        }
        for (int i = 0; i < n; i++) {
            const float g = g0 + (g1 - g0) * (float)(i + 1) / (float)n;
            float l = L[i], r = R[i];
            if (dip) {
                const float yl = b0 * l + zl_[0]; zl_[0] = b1 * l - a1 * yl + zl_[1]; zl_[1] = b2 * l - a2 * yl; l = yl;
                const float yr = b0 * r + zr_[0]; zr_[0] = b1 * r - a1 * yr + zr_[1]; zr_[1] = b2 * r - a2 * yr; r = yr;
            }
            L[i] = l * g; R[i] = r * g;
        }
        if (!dip) { zl_[0] = zl_[1] = zr_[0] = zr_[1] = 0; }
        gNow_ = g1;
        gainDb.store(dbNow_, std::memory_order_relaxed);
        dipDb.store(dip ? dipNow_ : 0.0f, std::memory_order_relaxed);
    }

    // The mic went off, or the piece stopped: forget who was playing (what was learned of the room is kept).
    void rest() { you_ = 0; hold_ = 0; lift_ = 0; playT_ = 0; you.store(0); notes.store(0); }

private:
    static constexpr int kB = 7;
    // Once a block, from shape(): decide whether you are playing.
    void listen(float T) {
        const bool mic = heard_; heard_ = false;
        if (!mic) { quiet_ += T; if (quiet_ > 0.5f) { micLive.store(false, std::memory_order_relaxed); rest(); } return; }
        quiet_ = 0; micLive.store(true, std::memory_order_relaxed);
        warm_ += T;
        // How much of the model the mic hears. Over the last seconds: does the mic rise and fall with what
        // was sent out? When it clearly does (nobody is playing over it), the slope between the two is the
        // room's gain. When somebody plays, the two stop moving together and the last answer is kept.
        const float a = std::min(1.0f, T / 6.0f);
        mx_ += (modP_ - mx_) * a; my_ += (micP_ - my_) * a;
        const float dx = modP_ - mx_, dy = micP_ - my_;
        cxx_ += (dx * dx - cxx_) * a; cyy_ += (dy * dy - cyy_) * a; cxy_ += (dx * dy - cxy_) * a;
        const float rho = cxy_ / (std::sqrt(cxx_ * cyy_) + 1e-20f);
        if (warm_ > 2.5f && mx_ > 1e-9f && rho > 0.7f && cxx_ > 1e-18f) {
            const float s = std::max(0.0f, cxy_ / cxx_);
            g2_ += (s - g2_) * std::min(1.0f, T / (s > g2_ ? 1.0f : 2.5f));
            known_ = true;
        }
        // the room's own noise: the lowest the mic has been lately (it creeps up slowly, so a long held note is not mistaken for it)
// What the model explains is taken out first, or a loud passage would raise the floor and hide a quiet player.
        // Under -40 dB it is not a room, it is headphones and a chance likeness in the noise: nothing is taken out.
        const float rest = std::max(2e-9f, micP_ - (known_ && g2_ > 1e-4f ? 1.3f * g2_ * modP_ : 0.0f));
        if (rest < floor_ || floor_ <= 0 || warm_ < 1.0f) floor_ = rest; else floor_ *= std::pow(10.0f, 0.02f * T);      // 1 dB in 5 s (the first second only settles the meter)
        const float room = g2_ * modP_ + std::max(floor_, 2e-9f) * 1.5f;
        const float over = 10.0f * std::log10(std::max(micP_, 1e-12f) / std::max(room, 1e-12f));
        youDb.store(over, std::memory_order_relaxed);
        bleedDb.store(known_ && g2_ > 0 ? 10.0f * std::log10(g2_) : -120.0f, std::memory_order_relaxed);
        // at first nothing is known about the room: nothing is decided for a few seconds
        const bool was = on_;
        if (warm_ < 3.0f) on_ = false;
        else if (!on_) on_ = over > 5.0f && micP_ > 4e-8f;
        else on_ = over > 2.5f;
        if (on_) hold_ = 0.45f; else hold_ = std::max(0.0f, hold_ - T);        // the gap between two notes is not a rest
        const bool play = on_ || hold_ > 0;
        const float back = std::min(8.0f, std::max(0.2f, backSec.load(std::memory_order_relaxed)));
        you_ += ((play ? 1.0f : 0.0f) - you_) * std::min(1.0f, T / (play ? 0.12f : back * 0.5f));
        you.store(you_, std::memory_order_relaxed);
        // a phrase and its end: after two seconds or more of playing, the rest that follows is answered
        if (play) { playT_ += T; lift_ += (0.0f - lift_) * std::min(1.0f, T / 0.3f); }
        else {
            if (was || playT_ > 0) { if (playT_ >= 2.0f) lift_ = 1.0f; playT_ = 0; }
            lift_ += (0.0f - lift_) * std::min(1.0f, T / 5.0f);
        }
        // how many notes: a jump in the mic's level while you are playing
        sinceOn_ += T;
        if (on_ && micFast_ > 2.2f * micSlow_ && sinceOn_ > 0.09f) { sinceOn_ = 0; rate_ += 1.0f / 4.0f; }
        rate_ *= std::exp(-T / 4.0f);
        notes.store(rate_, std::memory_order_relaxed);
        // where your sound sits: the middle of its energy, on a scale of octaves
        if (on_ && over > 6.0f) {
            static const float kMid[kB] = {120, 226, 452, 905, 1810, 3620, 7240};
            double s = 0, w = 0;
            for (int k = 0; k < kB; k++) { s += (double)bandP_[k] * std::log2(kMid[k]); w += bandP_[k]; }
            if (w > 1e-12) {
                const float hz = std::min(5000.0f, std::max(150.0f, std::pow(2.0f, (float)(s / w))));
                fc_ = fc_ > 0 ? fc_ * std::pow(hz / fc_, std::min(1.0f, T / 0.8f)) : hz;
                centreHz.store(fc_, std::memory_order_relaxed);
            }
        }
        if (fc_ > 0) fcNow_ = fcNow_ > 0 ? fcNow_ * std::pow(fc_ / fcNow_, std::min(1.0f, T / 0.5f)) : fc_;
    }

    float kA_[kB - 1] = {0}, lp_[kB - 1] = {0}, bandP_[kB] = {0};
    float h1_ = 0, h2_ = 0, m1_ = 0, m2_ = 0;
    float micP_ = 0, micFast_ = 0, micSlow_ = 0, modP_ = 0, micT_ = 0;
    bool heard_ = false, on_ = false, known_ = false;
    float quiet_ = 0, warm_ = 0;
    float mx_ = 0, my_ = 0, cxx_ = 0, cyy_ = 0, cxy_ = 0, g2_ = 0, floor_ = 0;
    float you_ = 0, hold_ = 0, playT_ = 0, lift_ = 0, sinceOn_ = 1, rate_ = 0;
    float fc_ = 0, fcNow_ = 0;
    float dbNow_ = 0, dipNow_ = 0, gNow_ = 1.0f;
    float zl_[2] = {0, 0}, zr_[2] = {0, 0};
};
