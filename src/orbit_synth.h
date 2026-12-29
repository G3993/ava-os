// ORBITS: planets travel round the bed's five rings and play their sound each time they pass a gate, or each other.
// AVA's own code. The idea (planets, gates, chaos) comes from playing with Orbitonic by voboku; nothing of it was copied.
// The window thread only writes atomics; the audio thread owns the clock, takes no lock and never allocates.
#pragma once
#include "dsp.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

struct OrbitSynth {
    static constexpr int NZ = 5, NP = 24, NG = 8, NB = 64, kPeaks = 160; static constexpr float SR = 48000;
    struct Sample { std::vector<float> x; float tune = 0; float peak[kPeaks] = {0}; };      // mono, 48 kHz. tune: semitones that bring it onto the shared scale
    struct Planet {
        std::atomic<bool> on{false}, mute{false}; std::atomic<int> ring{0}, dir{1}, snd{0}; std::atomic<uint32_t> seed{1};
        std::atomic<float> beats{4}, level{0.8f}, pitch{0}, in{0}, out{1};
        std::atomic<float> put{-1}, poke{0};      // from the window: go to this part of the lap (0..1), sound now this hard
        std::atomic<float> u{0}, pos{0}; std::atomic<uint32_t> hits{0};      // to the window: part of the lap, place on the ring (0 = top, clockwise), strikes so far
    } p[NP];
    struct Gate { std::atomic<float> vel{0}, at{0}; } g[NZ][NG];      // vel 0 = no gate here
    std::atomic<const Sample*> bank[NB];
    std::atomic<bool> run{false}, rec{false};
    std::atomic<float> bpm{84}, gravity{0.25f}, chaos{0}, heard{0.8f}, felt{0.8f}, hz[NZ], level[NZ];
    // what was played, for the recorder (left, right, left ...)
    static constexpr unsigned kFifo = 1u << 18; std::vector<float> fifo = std::vector<float>(kFifo, 0.0f); std::atomic<unsigned> fw{0}, fr{0}; std::atomic<bool> recLost{false};

    OrbitSynth() {
        static const float f[NZ] = {64, 60, 48, 40, 32}; for (auto& b : bank) b = nullptr;
        for (int z = 0; z < NZ; z++) { hz[z] = f[z]; level[z] = 0; const float hi = z == 4 ? 120.0f : 80.0f, lo = z == 4 ? 8.0f : 12.0f; lp_[z][0].lowpass(hi, SR, 0.5412f); lp_[z][1].lowpass(hi, SR, 1.3066f); hp_[z].highpass(lo, SR); }
    }
    static float frac(float x) { return x - std::floor(x); }
    // where on the ring a planet is, a part `u` into its lap. A lap always takes the same time: gravity makes it linger at the
    // top and fall through the bottom, chaos cuts it into 5 to 11 uneven steps (its own, always the same ones)
    static float place(float u, uint32_t seed, float grav, float cha) {
        u = frac(u); float x = u;
        if (cha > 0.001f) {
            uint32_t r = seed * 2654435761u + 1; auto rnd = [&] { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (float)(r >> 8) / 16777216.0f; }; rnd();
            const int n = 5 + 2 * (int)(rnd() * 3.999f); float w[11], s = 0; for (int i = 0; i < n; i++) s += w[i] = 1 + cha * (0.15f + 2.2f * rnd() * rnd() - 1) * 0.95f;
            const float t = u * n; const int k = std::min(n - 1, (int)t); x = 0; for (int i = 0; i < k; i++) x += w[i]; x = (x + w[k] * (t - k)) / s;
        }
        return std::min(0.9999999f, std::max(0.0f, x - 0.78f * grav * std::sin(6.2831853f * x) / 6.2831853f));
    }
    static float unplace(float x, uint32_t seed, float grav, float cha) { float a = 0, b = 1; for (int i = 0; i < 26; i++) { const float m = (a + b) / 2; (m < 1 && place(m, seed, grav, cha) < x ? a : b) = m; } return a; }

    // audio thread: ADDS to outL/outR (heard) and zone[z] (felt). False = silent, nothing was touched
    bool render(float* L, float* R, float* const* zone, int n) {
        if (n <= 0) return false;
        const bool go = run.load(), tape = rec.load(); bool wake = go || tape || tail_ > 0;
        for (auto& q : p) if (q.poke.load() > 0 || q.put.load() >= 0) wake = true;
        for (auto& v : v_) wake = wake || v.on;
        if (!wake) { for (auto& l : level) l.store(0); return false; }
        for (int done = 0; done < n;) { const int m = std::min(32, n - done); step(m, go); mix(L + done, R + done, zone, done, m, tape); done += m; }
        bool live = false; for (auto& v : v_) live = live || v.on; if (live || go) tail_ = (int)SR * 2; else tail_ -= n;
        return true;
    }

private:
    struct Voice { bool on = false; int i = 0; const Sample* s = nullptr; double pos = 0, end = 0; float vel = 1, env = 0, lp = 0; bool bye = false; } v_[NP * 2];
    double u_[NP] = {0}; float was_[NP] = {0}, gap_[NP][NP] = {{0}}, env_[NZ] = {0}, want_[NZ] = {0}, ph_[NZ] = {0}, hg_ = 0, fg_ = 0; bool had_[NP] = {false}; int quiet_[NP] = {0}, met_[NP][NP] = {{0}}, tail_ = 0;
    dsp::Biquad lp_[NZ][2], hp_[NZ];

    void strike(int i, float vel) {
        Planet& q = p[i]; if (q.mute.load()) return; q.hits.fetch_add(1);
        const int z = std::min(NZ - 1, std::max(0, q.ring.load())); want_[z] = std::min(1.2f, std::max(want_[z], vel * (0.35f + 0.65f * std::min(1.0f, q.level.load()))));
        const Sample* s = bank[std::min(NB - 1, std::max(0, q.snd.load()))].load(std::memory_order_acquire); if (!s || s->x.empty()) return;
        Voice *a = &v_[i * 2], *b = a + 1; if (a->on && !a->bye) { a->bye = true; std::swap(a, b); } else if (b->on) b->bye = true;      // the last one steps aside
        const double len = (double)s->x.size(); *a = Voice(); a->on = true; a->i = i; a->s = s; a->vel = vel; const double in = std::min(0.98f, std::max(0.0f, q.in.load())); a->pos = in * len; a->end = std::max(in + 0.02, (double)std::min(1.0f, q.out.load())) * len;
    }
    void step(int m, bool go) {
        const float gr = gravity.load(), ch = chaos.load(); const double beat = 60.0 / std::max(20.0f, bpm.load()) * SR; bool jumped[NP] = {false};
        for (int i = 0; i < NP; i++) {
            Planet& q = p[i]; quiet_[i] -= m; if (!q.on.load(std::memory_order_acquire)) { had_[i] = false; continue; }
            if (const float t = q.put.exchange(-1); t >= 0) { u_[i] = t; jumped[i] = true; } if (!had_[i]) { had_[i] = jumped[i] = true; }
            if (const float k = q.poke.exchange(0); k > 0) strike(i, k);
            const int d = q.dir.load() < 0 ? -1 : 1, z = std::min(NZ - 1, std::max(0, q.ring.load()));
            if (go) { u_[i] += d * m / (beat * std::max(0.25f, q.beats.load())); u_[i] -= std::floor(u_[i]); }
            const float x = place((float)u_[i], q.seed.load(), gr, ch); q.u.store((float)u_[i]); q.pos.store(x);
            if (go && !jumped[i]) { const float mv = frac((x - was_[i]) * d); if (mv > 0 && mv < 0.4f && quiet_[i] <= 0) for (auto& k : g[z]) if (const float vel = k.vel.load(); vel > 0) { const float to = frac((k.at.load() - was_[i]) * d); if (to > 0 && to <= mv) { strike(i, vel); quiet_[i] = (int)(0.04f * SR); break; } } }
            was_[i] = x;
        }
        for (int i = 0; i < NP; i++) if (had_[i]) for (int j = i + 1; j < NP; j++) {      // two on one ring, meeting or overtaking
            met_[i][j] -= m; if (!had_[j] || p[i].ring.load() != p[j].ring.load()) { gap_[i][j] = 0; continue; }
            float d = frac(was_[i] - was_[j]); if (d > 0.5f) d -= 1; const float o = gap_[i][j]; gap_[i][j] = d; if (!go || jumped[i] || jumped[j]) continue;
            if (o != 0 && o * d <= 0 && std::fabs(o) < 0.1f && std::fabs(d) < 0.1f && met_[i][j] <= 0 && !p[i].mute.load() && !p[j].mute.load()) { met_[i][j] = (int)(0.08f * SR); for (int k : {i, j}) if (quiet_[k] <= 0) { strike(k, 0.7f); quiet_[k] = (int)(0.04f * SR); } }
        }
    }
    void mix(float* L, float* R, float* const* zone, int off, int m, bool tape) {
        float l[32] = {0}, r[32] = {0};
        for (auto& v : v_) if (v.on) {
            const Planet& q = p[v.i]; const auto& x = v.s->x; const double rate = std::exp2((q.pitch.load() + v.s->tune) / 12); const float lv = q.level.load() * v.vel * 0.55f, cut = 0.16f + 0.84f * std::min(1.0f, v.vel), pan = 0.35f * std::sin(6.2831853f * q.pos.load());
            if (q.mute.load() || !q.on.load()) v.bye = true;
            for (int i = 0; i < m; i++) {
                const size_t k = (size_t)v.pos; if (v.pos >= v.end || k + 1 >= x.size()) { v.on = false; break; }
                const float f = (float)(v.pos - k), s = x[k] + (x[k + 1] - x[k]) * f, left = (float)((v.end - v.pos) / rate);
                if (v.bye) { v.env -= 1 / 240.0f; if (v.env <= 0) { v.on = false; break; } } else v.env = std::min(1.0f, v.env + 1 / 60.0f);
                v.lp += (s - v.lp) * cut; const float o = v.lp * v.env * std::min(1.0f, left / 300) * lv; l[i] += o * (1 - pan); r[i] += o * (1 + pan); v.pos += rate;
            }
        }
        const float ht = heard.load(), ft = felt.load();
        for (int z = 0; z < NZ; z++) {      // felt: each strike is a push at the ring's own tuning, long enough to be a few waves
            const float f = std::min(110.0f, std::max(10.0f, hz[z].load())), die = std::exp(-1 / (std::max(0.13f, 3.0f / f) * SR)); float pk = 0;
            for (int i = 0; i < m; i++) { if (want_[z] > env_[z]) { env_[z] += (want_[z] * 1.03f - env_[z]) * 0.006f; if (env_[z] >= want_[z]) want_[z] = 0; } else { want_[z] = 0; env_[z] *= die; }
                ph_[z] += f / SR; if (ph_[z] >= 1) ph_[z] -= 1; const float o = hp_[z].process(lp_[z][1].process(lp_[z][0].process(std::sin(6.2831853f * ph_[z]) * env_[z] + 1e-20f)));
                zone[z][off + i] += 0.85f * std::tanh(1.1f * o) * fg_; pk = std::max(pk, env_[z]); if (z == 0) fg_ += (ft - fg_) * 0.002f; }
            level[z].store(pk > 1e-4f ? pk : 0);
        }
        for (int i = 0; i < m; i++) {
            hg_ += (ht - hg_) * 0.002f; l[i] = 0.85f * std::tanh(l[i] * hg_ * 1.3f); r[i] = 0.85f * std::tanh(r[i] * hg_ * 1.3f); L[i] += l[i]; R[i] += r[i];
            if (tape) { const unsigned w = fw.load(std::memory_order_relaxed); if (w - fr.load(std::memory_order_acquire) + 2 <= kFifo) { fifo[w & (kFifo - 1)] = l[i]; fifo[(w + 1) & (kFifo - 1)] = r[i]; fw.store(w + 2, std::memory_order_release); } else recLost.store(true); }
        }
    }
};
