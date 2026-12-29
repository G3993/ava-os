// AVA OS — OmniSynth, played by the octagon.
//
// The nine sounds and the note paths are ported from OmniSynth DSP by Omar Barazanji / OmniAura
// (github.com/omniaura/omnisynth-dsp, Apache License 2.0, see third_party/omnisynth-dsp). Changed for AVA OS:
// rewritten from SuperCollider to C++, levels evened out, one "character" control a sound, a room, and a second
// copy of every note transposed into the band its body zone can move (nothing here comes from the newer AGPL app).
//
// One thread sends (the window), one renders (audio). No locks, no allocation after init().
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "dsp.h"

struct OmniSynth {
    static constexpr int NZ = 5, NS = 8, NV = 28, NP = 9, kMax = 4096, kScope = 512;
    static constexpr float SR = 48000.0f;
    // zones as in engine.h: 0 head · 1 heart · 2 belly · 3 root · 4 feet
    struct Sound { const char* name; const char* from; const char* knob; float knob0, atk, rel, gain; };
    static const Sound& sound(int p) {
        static const Sound s[NP] = {
            {"Glow",   "tone 1 \xC2\xB7 triangle and octave",  "Octave",  0.50f, 0.010f, 1.0f, 0.50f},
            {"Boil",   "tone 2 \xC2\xB7 outer space, boiling", "Heat",    0.35f, 0.020f, 1.0f, 0.40f},
            {"Dive",   "tone 3 \xC2\xB7 sine that falls",      "Fall",    0.45f, 0.004f, 0.6f, 0.95f},
            {"Vowel",  "tone 4 \xC2\xB7 formant voice",        "Mouth",   0.35f, 0.030f, 0.8f, 0.60f},
            {"Metal",  "tone 5 \xC2\xB7 FM",                   "Edge",    0.40f, 0.010f, 1.0f, 0.55f},
            {"Spark",  "tone 6 \xC2\xB7 FM, struck",           "Ring",    0.45f, 0.004f, 1.0f, 0.70f},
            {"Laser",  "tone 7 \xC2\xB7 saw that falls",       "Fall",    0.55f, 0.004f, 0.5f, 0.50f},
            {"Grains", "tone 8 \xC2\xB7 grains of FM",         "Scatter", 0.35f, 0.020f, 1.0f, 0.60f},
            {"Bell",   "tone 910 \xC2\xB7 one long grain",     "Glass",   0.35f, 0.002f, 1.2f, 0.65f}};
        return s[std::min(NP - 1, std::max(0, p))];
    }
    // the ways a light can travel: the note orders and rhythms of the original patterns, one side of the octagon a note
    struct Path { const char* name; const char* hint; int n; struct { int8_t side[3]; uint8_t len; } st[8]; };   // len in quarters of a step; side -1 = rest
    static constexpr int NPATH = 6;
    static const Path& path(int i) {
        static const Path p[NPATH] = {
            {"Round",  "side after side, clockwise",      8, {{{0,-1,-1},4},{{1,-1,-1},4},{{2,-1,-1},4},{{3,-1,-1},4},{{4,-1,-1},4},{{5,-1,-1},4},{{6,-1,-1},4},{{7,-1,-1},4}}},
            {"Walk",   "song 1: down four steps",         4, {{{4,-1,-1},4},{{3,-1,-1},4},{{1,-1,-1},4},{{0,-1,-1},4}}},
            {"Climb",  "song 1: up, over the top, down",  6, {{{0,-1,-1},4},{{1,-1,-1},4},{{2,-1,-1},4},{{7,-1,-1},4},{{6,-1,-1},4},{{5,-1,-1},4}}},
            {"Stairs", "song 1: four steps up",           4, {{{0,-1,-1},4},{{1,-1,-1},4},{{2,-1,-1},4},{{3,-1,-1},4}}},
            {"Chords", "song 2: two chords in turn",      2, {{{2,4,5},8},{{6,1,7},8}}},
            {"Groove", "song 2: the broken beat",         8, {{{0,-1,-1},4},{{-1,-1,-1},2},{{1,-1,-1},2},{{2,-1,-1},4},{{3,-1,-1},4},{{0,-1,-1},2},{{1,-1,-1},4},{{-1,-1,-1},2}}}};
        return p[std::min(NPATH - 1, std::max(0, i))];
    }
    static constexpr int NSCALE = 4;
    static const char* scaleName(int s) { static const char* n[NSCALE] = {"Minor", "Melodic", "Major", "Five notes"}; return n[s & 3]; }
    static int degree(int scale, int side) {
        static const int8_t t[NSCALE][NS] = {{0,2,3,5,7,8,10,12}, {0,2,3,5,7,9,11,12}, {0,2,4,5,7,9,11,12}, {0,3,5,7,10,12,15,17}};
        return t[scale & 3][side & 7];
    }

    // ── what the window sets ──
    std::atomic<int> patch[NZ], key{0}, scale{0};
    std::atomic<float> knob[NP], atk[NP], rel[NP];
    std::atomic<float> bright{0.75f}, space{0.30f}, heard{0.7f}, felt{0.8f}, bpm{84.0f};
    std::atomic<bool> orbit{false};
    std::atomic<int> way{1}, speed[NZ];          // speed: 0 still · 1 slow (two beats) · 2 steady (one) · 3 quick (half) · 4 rapid (quarter)
    std::atomic<float> bend{0};                  // semitones
    // ── what it shows ──
    std::atomic<uint32_t> hits[NZ][NS];          // counts up each time a cell sounds
    std::atomic<float> hitVel[NZ][NS], level[NZ];
    std::atomic<int> at[NZ];                     // the side each ring's light is on (-1 = none)
    std::atomic<int> voices{0};
    float scope[kScope] = {0}; std::atomic<unsigned> scopeW{0};

    OmniSynth() {
        static const int first[NZ] = {8, 7, 0, 4, 2}, sp[NZ] = {3, 2, 3, 2, 1};
        for (int z = 0; z < NZ; z++) { patch[z] = first[z]; speed[z] = sp[z]; at[z] = -1; level[z] = 0; for (int s = 0; s < NS; s++) { hits[z][s] = 0; hitVel[z][s] = 0; } }
        for (int p = 0; p < NP; p++) { knob[p] = sound(p).knob0; atk[p] = sound(p).atk; rel[p] = sound(p).rel; }
        static const int len[4] = {1801, 2137, 2473, 2953};
        for (int i = 0; i < 4; i++) { line_[i].assign(len[i], 0.0f); lp_[i] = 0; pos_[i] = 0; }
        for (int z = 0; z < NZ; z++) { const float hi = z == 4 ? 120.0f : 80.0f, lo = z == 4 ? 8.0f : 12.0f;
            zl_[z][0].lowpass(hi, SR, 0.5412f); zl_[z][1].lowpass(hi, SR, 1.3066f); zh_[z].highpass(lo, SR); }
    }

    // the note a cell plays (midi) and where the body feels it (Hz): the same step of the scale, from a root between 20 and 41 Hz
    int cellNote(int z, int s) const { static const int base[NZ] = {84, 72, 60, 48, 36}; int k = key.load(); if (k > 6) k -= 12; return base[z] + k + degree(scale.load(), s); }
    static float hz(float midi) { return 440.0f * std::exp2((midi - 69.0f) / 12.0f); }
    float feltHz(int midi) const {
        int st = midi - key.load(); st = ((st % 12) + 12) % 12;
        float root = hz((float)(24 + key.load())); while (root >= 41.0f) root *= 0.5f; while (root < 20.5f) root *= 2;
        return root * std::exp2(st / 12.0f);
    }
    // window thread. id names the finger, so the same one can let go
    void press(int id, int z, int s, float vel) { push({1, (int16_t)id, (int8_t)z, (int8_t)s, (int16_t)cellNote(z, s), vel}); }
    void note(int id, int z, int s, int midi, float vel) { push({1, (int16_t)id, (int8_t)z, (int8_t)s, (int16_t)midi, vel}); }
    void release(int id) { push({2, (int16_t)id, 0, 0, 0, 0}); }
    void hush() { orbit.store(false); push({3, 0, 0, 0, 0, 0}); }

    // audio thread: ADDS to outL/outR (heard) and to zone[z] (felt). False = silent, nothing was touched.
    bool render(float* outL, float* outR, float* const* zone, int n) {
        if (n <= 0 || n > kMax) return false;
        Ev e; while (pop(e)) {
            if (e.type == 1) start(e.id, e.z, e.s, e.midi, e.vel, 0);
            else if (e.type == 2) { for (auto& v : v_) if (v.on && v.held && v.id == e.id) let(v); }
            else for (auto& v : v_) if (v.on) { v.held = false; v.rel = 0.08f; seg(v, 3, 0, 0.08f); }
        }
        const bool run = orbit.load();
        if (run != ran_) { ran_ = run; for (int z = 0; z < NZ; z++) { left_[z] = 0; i_[z] = 0; at[z] = -1; } if (!run) for (auto& v : v_) if (v.on && v.held && v.id < 0) let(v); }
        int live = 0; for (auto& v : v_) live += v.on;
        if (!run && !live && tail_ <= 0) { voices.store(0); for (auto& l : level) l.store(0); return false; }

        int done = 0;
        while (done < n) {
            int m = std::min(n - done, 64);
            if (run) for (int z = 0; z < NZ; z++) {                       // each ring keeps its own time; a note lands within 1.3 ms of it
                const int sp = speed[z].load(); if (sp <= 0) { at[z] = -1; left_[z] = 0; i_[z] = 0; continue; }
                if (left_[z] <= 0) {
                    const Path& p = path(way.load()); if (i_[z] >= p.n) i_[z] = 0; const auto& st = p.st[i_[z]++];
                    const double step = 60.0 / std::max(30.0f, bpm.load()) * SR * (sp == 1 ? 2.0 : sp == 2 ? 1.0 : sp == 3 ? 0.5 : 0.25), len = step * st.len / 4.0;
                    left_[z] += len; for (auto& v : v_) if (v.on && v.held && v.id == -1 - z) let(v);
                    for (int k = 0; k < 3; k++) if (st.side[k] >= 0) start(-1 - z, z, st.side[k], cellNote(z, st.side[k]), (k ? 0.5f : 0.72f) + 0.12f * noise(), (int)(len * 0.8));
                    if (st.side[0] >= 0) at[z] = st.side[0];
                }
                left_[z] -= m;
            }
            chunk(outL + done, outR + done, zone, done, m); done += m;
        }
        live = 0; for (auto& v : v_) live += v.on; voices.store(live);
        if (live) tail_ = 4 * (int)SR; else tail_ -= n;
        return true;
    }

private:
    struct Ev { int type; int16_t id; int8_t z, s; int16_t midi; float vel; };
    Ev q_[256]; std::atomic<unsigned> qw_{0}, qr_{0};
    void push(const Ev& e) { const unsigned w = qw_.load(std::memory_order_relaxed); if (w - qr_.load(std::memory_order_acquire) >= 256) return; q_[w & 255] = e; qw_.store(w + 1, std::memory_order_release); }
    bool pop(Ev& e) { const unsigned r = qr_.load(std::memory_order_relaxed); if (r == qw_.load(std::memory_order_acquire)) return false; e = q_[r & 255]; qr_.store(r + 1, std::memory_order_release); return true; }

    struct Gen { float ph = 0, mp = 0, last = 0, sh = 440, tick = 0, idx = 3, idxTo = 3, t = 0; };   // one copy of the sound: heard, or felt
    struct Voice {
        bool on = false, held = false; int id = 0, z = 0, p = 0, left = 0, stage = 0; float rel = 1, f = 440, g = 60, vel = 1, pan = 0;
        float A = 0, B = 0, gr = 1, end = 1, env = 0, dive = 1, strike = 1, lpL = 0, lpR = 0; int segN = 0; unsigned born = 0; Gen h, b;
    } v_[NV];
    unsigned born_ = 0; bool ran_ = false; double left_[NZ] = {0}; int i_[NZ] = {0}, tail_ = 0;
    dsp::Biquad zl_[NZ][2], zh_[NZ]; std::vector<float> line_[4]; int pos_[4]; float lp_[4];
    float hg_ = 0, fg_ = 0, sg_ = 0; int sdec_ = 0;
    uint32_t rng_ = 0x51ED270Bu;
    float noise() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return (float)(rng_ >> 8) / 8388608.0f - 1.0f; }

    // SuperCollider's envelope curve (-4): from where it is now to `to` in `sec`
    static void seg(Voice& v, int stage, float to, float sec) { const float c = -4.0f; v.stage = stage; v.segN = std::max(1, (int)(sec * SR)); v.B = -(to - v.env) / (1 - std::exp(c)); v.A = v.env - v.B; v.gr = std::exp(c / v.segN); v.end = to; }
    void let(Voice& v) { v.held = false; seg(v, 3, 0, v.rel); }
    void start(int id, int z, int s, int midi, float vel, int hold) {
        z = std::min(NZ - 1, std::max(0, z)); s &= 7;
        Voice* b = nullptr; for (auto& v : v_) if (!v.on) { b = &v; break; }
        if (!b) { b = &v_[0]; for (auto& v : v_) if ((v.held ? 1.0f : 0.0f) + v.env < (b->held ? 1.0f : 0.0f) + b->env) b = &v; }
        const float env = b->on ? b->env : 0; *b = Voice(); Voice& v = *b;
        v.on = v.held = true; v.id = id; v.z = z; v.p = std::min(NP - 1, std::max(0, patch[z].load())); v.left = hold; v.born = ++born_; v.env = env * 0.2f;
        v.f = hz((float)midi); v.g = feltHz(midi); v.vel = std::min(1.0f, std::max(0.05f, vel)); v.rel = std::max(0.03f, rel[v.p].load());
        const float a = 6.2831853f * (s + 1) / 8 - 1.5707963f; v.pan = 0.45f * std::cos(a);
        seg(v, 0, 1, std::max(0.002f, atk[v.p].load()));
        hitVel[z][s].store(v.vel); hits[z][s].fetch_add(1);
    }
    static float blep(float t, float dt) { if (t < dt) { t /= dt; return t + t - t * t - 1; } if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; } return 0; }
    static float sn(float p) { return std::sin(6.2831853f * p); }
    static void adv(float& p, float d) { p += d; p -= std::floor(p); }

    // one sample of sound `p` at `f`; r = how far down it has been moved (1 = as heard), so every inner frequency moves with it
    float gen(Gen& g, const Voice& v, float f, float r, float k, bool low) {
        const float dt = 1 / SR; float y = 0; g.t += dt;
        switch (v.p) {
        case 0: { const float o = sn(g.ph * 2); y = (1 - std::fabs(4 * g.ph - 2)) + 2 * k * o * 0.8f; adv(g.ph, f * dt); return y * 0.62f; }
        case 1: {   // a new pitch, picked at random, at the speed of the note
            const float rate = low ? 5 + 14 * k : f * (0.15f + 1.7f * k); g.tick += rate * dt;
            if (g.tick >= 1) { g.tick -= std::floor(g.tick); const float u = 0.5f + 0.5f * noise(); g.sh = low ? 24 * std::exp2(1.4f * u) : 200 * std::exp2(2.32f * u); }
            g.last += (g.sh - g.last) * (low ? 0.004f : 1.0f); y = sn(g.ph); adv(g.ph, g.last * dt); return y; }
        case 2: { const float ff = low ? std::max(f * v.dive, 24.0f) : f * v.dive; y = sn(g.ph); adv(g.ph, ff * dt); return low ? y : y * std::min(1.0f, v.dive * 14 + 0.25f); }
        case 3: {   // a sine at the formant, windowed afresh every period
            const float fm = low ? std::min(70.0f, f * (1 + k)) : 220 * std::exp2(3.4f * k), bw = std::max(f, low ? f : 260.0f), t = g.ph / f, w = t * bw;
            y = w < 1 ? 0.5f * (1 - std::cos(6.2831853f * w)) * sn(std::fmod(t * fm, 1.0f)) : 0; adv(g.ph, f * dt);
            g.last += (y - g.last) * 0.0008f; return (y - g.last) * 1.35f; }
        case 4: case 5: { const float mf = 100 * r, ma = (v.p == 5 ? 420.0f : 60 + 600 * k) * r; y = sn(g.ph); adv(g.ph, (f + ma * sn(g.mp)) * dt); adv(g.mp, mf * dt); return v.p == 5 ? y * v.strike : y; }
        case 6: { const float ff = std::min(low ? std::max(f * v.dive, 24.0f) : f * v.dive, 16000.0f), d = ff * dt; if (low) y = sn(g.ph) + 0.35f * sn(g.ph * 2); else y = 2 * g.ph - 1 - blep(g.ph, std::max(d, 1e-6f)); adv(g.ph, d); return low ? y * 0.8f : y * std::min(1.0f, v.dive * 14); }
        case 7: {   // ten grains a second, each its own brightness
            g.tick += (low ? 6 + 3 * k : 10.0f) * dt; if (g.tick >= 1) { g.tick -= 1; g.idx = g.idxTo; g.idxTo = 1 + (0.5f + 0.5f * noise()) * (1 + 9 * k); if (low) g.idxTo = std::min(g.idxTo, 2.5f); }
            const float mf = 100 * r; y = 0.5f * (1 - std::cos(6.2831853f * g.tick)) * sn(g.ph); adv(g.ph, (f + g.idx * mf * sn(g.mp)) * dt); adv(g.mp, mf * dt); return y * 1.3f; }
        default: {  // one grain, a second long
            const float mf = (180 + 900 * k) * r, w = std::exp(-g.t * 3.2f); y = sn(g.ph) * w; adv(g.ph, (f + 1.6f * w * mf * sn(g.mp)) * dt); adv(g.mp, mf * dt); return y; }
        }
    }

    void chunk(float* L, float* R, float* const* zone, int off, int m) {
        float dryL[64] = {0}, dryR[64] = {0}, body[NZ][64] = {{0}}; float pk[NZ] = {0};
        const float bd = std::exp2(bend.load() / 12), brt = 1 - std::exp(-6.2831853f * 250 * std::exp2(6.2f * std::min(1.0f, std::max(0.0f, bright.load()))) / SR);
        for (auto& v : v_) if (v.on) {
            const Sound& sd = sound(v.p); const float k = std::min(1.0f, std::max(0.0f, knob[v.p].load()));
            // what falls: from 1.6 times the note to nearly nothing, in 60 ms to 2 s. What is struck: 60 dB in 0.2 to 4 s
            const float fall = std::exp(-6.2f / ((0.06f * std::exp2(5 * k)) * SR)), die = std::exp(-6.9f / ((0.2f * std::exp2(4.3f * k)) * SR));
            if (v.h.t == 0) v.dive = 1.6f;
            // high notes are eased back a little: the same level sounds louder and harder up there
            const float g = sd.gain * v.vel * std::min(1.0f, std::sqrt(500.0f / std::max(500.0f, v.f))) * 0.42f, gl = g * (1 - v.pan), gr = g * (1 + v.pan), ff = v.f * bd, fb = v.g * bd, r = fb / ff;
            for (int i = 0; i < m; i++) {
                if (v.left > 0 && --v.left == 0) let(v);
                v.B *= v.gr; v.env = v.A + v.B;
                if (--v.segN <= 0) { v.env = v.end; if (v.stage == 0) seg(v, 1, 0.6f, 0.3f); else if (v.stage == 1) { v.stage = 2; v.A = v.env; v.B = 0; v.gr = 1; v.segN = 1 << 30; } else if (v.stage == 3) { v.on = false; break; } }
                const float h = gen(v.h, v, ff, 1, k, false), b = gen(v.b, v, fb, r, k, true);
                if (v.p == 2 || v.p == 6) v.dive = std::max(0.0016f, v.dive * fall); if (v.p == 5) v.strike *= die;
                v.lpL += (h - v.lpL) * brt; v.lpR += (v.lpL - v.lpR) * brt; const float x = v.lpR * v.env;
                dryL[i] += x * gl; dryR[i] += x * gr; body[v.z][i] += b * v.env * v.vel; pk[v.z] = std::max(pk[v.z], v.env * v.vel * (v.p == 5 ? v.strike : v.p == 8 ? std::exp(-v.h.t * 3.2f) : 1));
            }
        }
        const float ht = std::max(0.0f, heard.load()), ft = std::max(0.0f, felt.load()), st = std::min(1.0f, std::max(0.0f, space.load()));
        for (int i = 0; i < m; i++) {
            hg_ += (ht - hg_) * 0.002f; fg_ += (ft - fg_) * 0.002f; sg_ += (st - sg_) * 0.001f;
            // the room: four crossed delays, darker the longer they ring
            float o[4], s = 0; for (int j = 0; j < 4; j++) { o[j] = line_[j][pos_[j]]; lp_[j] += (o[j] - lp_[j]) * 0.32f; s += lp_[j]; }
            const float fb = 0.80f + 0.14f * sg_;
            for (int j = 0; j < 4; j++) { line_[j][pos_[j]] = (j & 1 ? dryR[i] : dryL[i]) * 0.6f + fb * (lp_[j] - 0.5f * s) + 1e-20f; if (++pos_[j] >= (int)line_[j].size()) pos_[j] = 0; }
            const float wl = sg_ * 0.9f, l = std::tanh((dryL[i] * (1 - 0.35f * sg_) + wl * (o[0] + o[2])) * hg_ * 1.4f), r = std::tanh((dryR[i] * (1 - 0.35f * sg_) + wl * (o[1] + o[3])) * hg_ * 1.4f);
            L[i] += 0.8f * l; R[i] += 0.8f * r;
            if (++sdec_ >= 3) { sdec_ = 0; const unsigned w = scopeW.load(std::memory_order_relaxed); scope[w % kScope] = 0.5f * (l + r); scopeW.store(w + 1, std::memory_order_release); }
            for (int z = 0; z < NZ; z++) { const float x = zh_[z].process(zl_[z][1].process(zl_[z][0].process(body[z][i]))); zone[z][off + i] += 0.85f * std::tanh(1.25f * x) * fg_; }
        }
        for (int z = 0; z < NZ; z++) level[z].store(std::max(pk[z], level[z].load() * 0.985f));
    }
};
