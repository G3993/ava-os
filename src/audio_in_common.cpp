// Live input, the platform-neutral half: one captured block in, the picked
// L/R pair (with gain, the clip/loop guard and the meter) into the ring.
#include "audio_in.h"
#include <algorithm>
#include <cmath>

void InputUnit::processBlock(const float* in, int ch, int nFrames) {
    if (ch <= 0 || nFrames <= 0 || !ring_) return;
    int cl = std::min(std::max(chanL.load(), 0), ch - 1);
    int cr = std::min(std::max(chanR.load(), 0), ch - 1);
    float g = gain.load();
    static thread_local std::vector<float> L, R;
    L.resize(nFrames); R.resize(nFrames);
    // the interface's own peak (before GAIN) decides the guard; the guard's
    // trim is then applied with a ~50 ms slew so steps are inaudible
    float pkRaw = 0, pkGain = 0;
    for (int i = 0; i < nFrames; i++) {
        float l = in[(size_t)i * ch + cl], r = in[(size_t)i * ch + cr];
        pkRaw = std::max(pkRaw, std::max(std::fabs(l), std::fabs(r)));
        L[i] = l * g; R[i] = r * g;
    }
    pkGain = pkRaw * g;
    // what is on the line: a one-second look for mains hum (50/60 Hz and its
    // overtones) beside the whole level, so a buzz can be told from music
    {
        static const double f[8] = {50, 60, 100, 120, 180, 240, 75, 90};
        double c[8]; for (int k = 0; k < 8; k++) c[k] = 2.0 * std::cos(2.0 * M_PI * f[k] / 48000.0);
        for (int i = 0; i < nFrames; i++) {
            double m = 0.5 * (in[(size_t)i * ch + cl] + in[(size_t)i * ch + cr]);
            gzSq_ += m * m;
            for (int k = 0; k < ch && k < 16; k++) { double v = in[(size_t)i * ch + k]; chSq_[k] += v * v; }
            for (int k = 0; k < 8; k++) { double s0 = m + c[k] * gz1_[k] - gz2_[k]; gz2_[k] = gz1_[k]; gz1_[k] = s0; }
            if (++gzN_ >= 48000) {
                for (int k = 0; k < 8; k++) {
                    double p = gz1_[k] * gz1_[k] + gz2_[k] * gz2_[k] - c[k] * gz1_[k] * gz2_[k];
                    humDbg[k].store((float)std::sqrt(std::max(0.0, 2.0 * p / ((double)gzN_ * gzN_))));
                    gz1_[k] = gz2_[k] = 0;
                }
                // follow the cable: on an interface, when the chosen inputs are dead and
                // another input clearly carries something, listen to that one instead
                if (ch >= 4) {
                    int best = -1; double bestSq = 0;
                    for (int k = 0; k < ch && k < 16; k++) if (chSq_[k] > bestSq) { bestSq = chSq_[k]; best = k; }
                    const double mine = std::max(chSq_[std::min(cl, 15)], chSq_[std::min(cr, 15)]) / gzN_;
                    // another input is far louder (20 dB) than the chosen one, two seconds running: the cable is there
                    // (never away from a left and right chosen on purpose: that would fold a stereo cable to one side)
                    const bool louder = cl == cr && best >= 0 && best != cl && bestSq / gzN_ > 2.5e-7 && bestSq / gzN_ > 100.0 * mine;
                    followSec_ = louder ? followSec_ + 1 : 0;
                    if (followSec_ >= 2) {
                        // two cables side by side (1+2, 3+4, ...) with sound in both are one stereo pair
                        const int a = best & ~1, b2 = a + 1; const bool pair = b2 < ch && b2 < 16 && std::min(chSq_[a], chSq_[b2]) > 0.01 * bestSq;
                        chanL.store(pair ? a : best); chanR.store(pair ? b2 : best); followSec_ = 0;
                    }
                }
                for (int k = 0; k < 16; k++) { chRmsDbg[k].store((float)std::sqrt(chSq_[k] / gzN_)); chSq_[k] = 0; }
                totalDbg.store((float)std::sqrt(gzSq_ / gzN_)); gzSq_ = 0; gzN_ = 0;
            }
        }
    }
    // hum removal: narrow notches on the mains note and its next three overtones
    {
        const float hz = humHz.load();
        if (hz != nHz_) {
            nHz_ = hz;
            for (int k = 0; k < 4; k++) {
                const double w = 2.0 * M_PI * hz * (k + 1) / 48000.0, al = std::sin(w) / (2.0 * 12.0 * (k + 1)), a0 = 1.0 + al;   // about 5 Hz wide each
                nb0_[k] = (float)(1.0 / a0); nb1_[k] = (float)(-2.0 * std::cos(w) / a0); nb2_[k] = (float)(1.0 / a0);
                na1_[k] = (float)(-2.0 * std::cos(w) / a0); na2_[k] = (float)((1.0 - al) / a0);
            }
            for (auto& c2 : nz_) for (auto& k2 : c2) k2[0] = k2[1] = 0;
        }
        if (hz > 20.0f) {
            for (int side = 0; side < 2; side++) {
                float* x = side ? R.data() : L.data();
                for (int k = 0; k < 4; k++) {
                    float z1 = nz_[side][k][0], z2 = nz_[side][k][1];
                    for (int i = 0; i < nFrames; i++) {          // transposed direct form II
                        const float in0 = x[i], o = nb0_[k] * in0 + z1;
                        z1 = nb1_[k] * in0 - na1_[k] * o + z2; z2 = nb2_[k] * in0 - na2_[k] * o;
                        x[i] = o;
                    }
                    nz_[side][k][0] = z1; nz_[side][k][1] = z2;
                }
            }
        }
    }
    const float dt = nFrames / 48000.0f;
    // FIT: remember the loudest post-GAIN peak, letting it fall over ~4 s
    hotPk_ = std::max(pkGain, hotPk_ * std::exp(-dt / 4.0f));
    hotPeak.store(hotPk_);
    float clip = clipHold.load();
    if (pkRaw > 0.97f) {
        clip = 1.5f;
        hotSec_ += dt;
        coolSec_ = 0;
        if (hotSec_ > 0.25f) {            // sustained full scale: clip or loop
            hotSec_ = 0;
            trimTarget_ = std::max(0.25f, trimTarget_ * 0.5f);   // never below a quarter: a loud room must not silence the bed
        }
    } else {
        clip = std::max(0.0f, clip - dt);
        hotSec_ = std::max(0.0f, hotSec_ - dt);
        if (pkRaw < 0.9f) {
            coolSec_ += dt;
            if (coolSec_ > 1.0f && trimTarget_ < 1.0f) {   // quiet: ease back 1 dB
                coolSec_ = 0;
                trimTarget_ = std::min(1.0f, trimTarget_ * 1.122f);
            }
        } else coolSec_ = 0;
    }
    clipHold.store(clip);
    // noise gate: a connected but idle line (a mixer with nothing playing puts
    // out hiss and a little hum) must not move the bed. The gate listens below
    // ~500 Hz, where the music the bed plays lives, and learns the line's own
    // noise floor: the quietest level it has heard lately. It opens when the
    // level stands 12 dB clear of that floor, and stays open 1.5 s after the
    // last sound. Anything above -26 dB always passes, whatever the floor.
    float pkLow = 0, sqLow = 0;
    {
        const float a = 0.0634f;                       // one-pole at 500 Hz, twice
        float l1 = gateLp1_, l2 = gateLp2_;
        for (int i = 0; i < nFrames; i++) {
            float m = 0.5f * (in[(size_t)i * ch + cl] + in[(size_t)i * ch + cr]);
            l1 += (m - l1) * a; l2 += (l1 - l2) * a;
            pkLow = std::max(pkLow, std::fabs(l2));
            sqLow += l2 * l2;
        }
        gateLp1_ = l1; gateLp2_ = l2;
    }
    const float rmsLow = std::sqrt(sqLow / nFrames);
    gateSlow_ += (rmsLow * rmsLow - gateSlow_) * std::min(1.0f, dt / 0.2f);        // power over ~200 ms
    const float slow = std::sqrt(gateSlow_);
    const float cap = gateThresh.load() / 4.0f;                                    // the floor never climbs past this
    if (cap != gateCap_) { gateCap_ = cap; gateWarm_ = 0.0f; }                     // switched on or changed: learn the floor afresh
    if (gateWarm_ < 1.0f) {                                                        // the first second: the average is still filling
        gateWarm_ += dt;
        gateFloor_ = gateWarm_ >= 1.0f ? std::min(cap, std::max(1e-5f, slow)) : cap;
    } else
    if (slow < gateFloor_) gateFloor_ = std::max(1e-5f, slow);                     // quieter than ever: that is the floor
    else gateFloor_ = std::min(cap, gateFloor_ * std::pow(10.0f, 0.1f * dt / 20.0f));   // else creep up 0.1 dB a second
    const float openAt = std::min(gateThresh.load(), std::max(0.7f * gateThresh.load(), 4.0f * gateFloor_));   // never lower than 3 dB under the set level: a rumbling line dips and would fool a learned floor
    dbgRaw_ = std::max(pkRaw, dbgRaw_ * std::exp(-dt / 1.0f)); dbgLow_ = std::max(rmsLow, dbgLow_ * std::exp(-dt / 1.0f));
    rawPeakDbg.store(dbgRaw_); lowPeakDbg.store(dbgLow_); floorDbg.store(gateFloor_); openAtDbg.store(openAt);
    if (rmsLow > openAt) gateHold_ = 1.5f; else gateHold_ = std::max(0.0f, gateHold_ - dt);
    const float gateTarget = gateHold_ > 0.0f ? 1.0f : 0.0f;
    const float gateA = gateTarget > gateG_ ? 1.0f / (0.01f * 48000.0f) : 1.0f / (0.3f * 48000.0f);
    for (int i = 0; i < nFrames; i++) {
        gateG_ += (gateTarget - gateG_) * gateA;
        L[i] *= gateG_; R[i] *= gateG_;
    }
    gateOpen.store(gateG_);
    const float aT = 1.0f / (0.05f * 48000.0f);
    const float ceil = std::min(1.0f, std::max(0.25f, limitCeil.load()));
    const float rel = 1.0f - std::exp(-1.0f / (0.1f * 48000.0f));
    float t = trim_, pk = 0, lg = limG_, minG = 1.0f;
    for (int i = 0; i < nFrames; i++) {
        t += (trimTarget_ - t) * aT;
        float l = L[i] * t, r = R[i] * t;
        float a = std::max(std::fabs(l), std::fabs(r));
        lg += (1.0f - lg) * rel;
        if (a * lg > ceil) lg = ceil / a;            // never over the ceiling
        minG = std::min(minG, lg);
        L[i] = l * lg; R[i] = r * lg;
        pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
    }
    trim_ = t; limG_ = lg;
    limitRed.store(-20.0f * std::log10(std::max(minG, 1e-4f)));
    autoTrim.store(t);
    float prev = peak.load() * 0.9f;
    peak.store(pk > prev ? pk : prev);
    ring_->pushPlanar(L.data(), R.data(), nFrames);
}
