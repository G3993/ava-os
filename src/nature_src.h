// AVA OS — the Nature journey: real recordings and real instruments, no model.
// Five places, one sound each. Loops (sea, birds, wind) breathe slowly; harp, kalimba, chimes and wine glasses play
// short phrases in one scale (D major pentatonic), written 34 seconds ahead, so the canvas can show what is coming.
#pragma once
#include "looper.h"
#include <chrono>
#include "channel_feel.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <thread>
#include <vector>
#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
#include <dirent.h>
#endif

class NatureSrc {
public:
    static constexpr int kLanes = 5;
    enum Kind { Loop, Notes, Deep, Beat };
    static constexpr int kDeep = 11;
    struct Voice { const char* key; const char* file; Kind kind; float gain; int lo, hi; float rest; };      // rest: seconds between phrases
    static constexpr int kVoices = 22;
    static const Voice& voice(int i) {
        static const Voice v[kVoices] = {
            {"ocean waves, slow", "ocean", Loop, 0.85f, 0, 0, 0}, {"waves in a sea cave", "caves", Loop, 0.80f, 0, 0, 0},
            {"mountain stream", "stream", Loop, 0.45f, 0, 0, 0}, {"gentle rain on leaves, soft", "rain", Loop, 0.45f, 0, 0, 0},
            {"wind through tall trees, slow", "wind", Loop, 0.60f, 0, 0, 0}, {"birds in the woods", "birds", Loop, 0.42f, 0, 0, 0},
            {"night insects, soft and wide", "night", Loop, 0.28f, 0, 0, 0},
            {"harp, slow and open", "harp", Notes, 0.42f, 45, 76, 7}, {"kalimba, soft and slow", "kalimba", Notes, 0.40f, 57, 74, 9},
            {"hand chimes, sparse and soft", "chimes", Notes, 0.34f, 54, 74, 11}, {"wine glasses, long and pure", "glass", Notes, 0.26f, 62, 76, 10},
            {"the deep, felt more than heard", "", Deep, 0.30f, 0, 0, 0},
            {"grand piano, soft", "piano", Notes, 0.50f, 45, 76, 5}, {"nylon guitar, fingerpicked", "guitar", Notes, 0.55f, 43, 71, 5}, {"warm synth pad, slow", "pad", Notes, 0.22f, 45, 69, 4},
            {"synth pluck, round", "pluck", Notes, 0.34f, 45, 74, 5}, {"crystal synth, glassy and long", "crystal", Notes, 0.24f, 57, 81, 8},
            {"drum kit, soft", "kit", Beat, 0.60f, 0, 0, 0}, {"frame drum, slow", "frame", Beat, 0.62f, 1, 0, 0}, {"hand drums, warm", "hands", Beat, 0.50f, 2, 0, 0}, {"shaker, light", "shaker", Beat, 0.26f, 3, 0, 0}, {"metronome", "click", Beat, 0.30f, 4, 0, 0}};
        return v[i < 0 || i >= kVoices ? 0 : i];
    }
    static int find(const std::string& key) { for (int i = 0; i < kVoices; i++) if (key == voice(i).key) return i; return -1; }

    std::atomic<bool> on{false};
    std::atomic<int> ready{0};                       // 0 not loaded · 1 loading · 2 ready · 3 missing
    std::atomic<int> want[kLanes]; std::atomic<float> gain[kLanes], lvl[kLanes], pos[kLanes][3];      // pos: where it was put on the grid, -1 .. 1: dark to bright, still to moving, close to far
    std::atomic<float> bpm{66.0f};
    std::atomic<double> pieceNow{-1.0}, pieceLen{720.0};      // where the piece is, in seconds (-1: no chapters)
    struct Theme { std::vector<int> step; std::vector<float> gap; float base = 0.5f, pace = 1; int voice = -1, n = 0, life = 3; } theme_[kLanes][2];
    float bands[kVoices][9] = {{0}};              // what each sound is made of, from its recordings (bands.txt)
    bool any() const { for (int k = 0; k < kLanes; k++) if (want[k].load() >= 0 || lvl[k].load() > 0.01f) return true; return false; }
    struct Note { double t = 0; int s = 0; float rate = 1, vel = 0, pan = 0, y = 0; };      // y: -1 low .. 1 high, for the picture
    std::deque<Note> plan[kLanes];                   // UI thread: what is coming, and what has just been
    double now() const { return (double)clock_.load() / 48000.0; }
    NatureSrc() { for (int k = 0; k < kLanes; k++) { want[k] = -1; gain[k] = 0; lvl[k] = 0; for (auto& p : pos[k]) p = 0; } }
    ~NatureSrc() { if (th_.joinable()) th_.join(); }

    void load(const std::string& dir) {
#ifdef __APPLE__
        if (ready.load()) return;
        ready = 1;
        if (FILE* f = fopen((dir + "/bands.txt").c_str(), "r")) { char nm[32]; float b[9]; while (fscanf(f, "%31s %f %f %f %f %f %f %f %f %f", nm, b, b + 1, b + 2, b + 3, b + 4, b + 5, b + 6, b + 7, b + 8) == 10) for (int i = 0; i < kVoices; i++) if (!std::strcmp(nm, voice(i).file)) std::memcpy(bands[i], b, sizeof b); fclose(f); }
        bands[kDeep][0] = 1; bands[kDeep][1] = 0.8f; bands[kDeep][2] = 0.2f;
        th_ = std::thread([this, dir] {
            bool ok = true;
            for (int i = 0; i < kVoices; i++) if (voice(i).kind == Loop) ok &= decode(dir + "/" + voice(i).file + ".m4a", 2, loop_[i]) && loop_[i].size() > 48000 * 40;
            if (DIR* d = opendir(dir.c_str())) {
                while (dirent* e = readdir(d)) for (int i = 0; i < kVoices; i++) { const std::string n = e->d_name, p = std::string(voice(i).file) + "_"; if (voice(i).kind != Loop && voice(i).file[0] && n.rfind(p, 0) == 0) { Sample s; s.midi = (float)atof(n.c_str() + p.size()); if (decode(dir + "/" + n, 1, s.x)) notes_[i].push_back(std::move(s)); } }
                closedir(d);
            }
            for (int i = 0; i < kVoices; i++) if (voice(i).kind == Notes || voice(i).kind == Beat) ok &= !notes_[i].empty();
            ready = ok ? 2 : 3;
        });
#endif
    }
    // UI thread: write the phrases ahead
    void tick() {
        if (ready.load() != 2) return;
        const double t = now(), beat = 60.0 / bpm.load(); bool beats = false; for (int k = 0; k < kLanes; k++) { const int v = want[k].load(); beats |= v >= 0 && voice(v).kind == Beat; }
        if (bpm.load() != bpmWas_) { bpmWas_ = bpm.load(); for (int& h : had_) if (h >= 0 && voice(h).kind == Beat) h = -2; }
        for (int k = 0; k < kLanes; k++) { const float y = pos[k][1].load(); if (std::fabs(y - yWas_[k]) > 0.10f && t - yT_[k] > 0.4) { yWas_[k] = y; yT_[k] = t; if (had_[k] >= 0 && voice(had_[k]).kind != Loop) had_[k] = -2; } }      // still or moving: what was planned is planned again now, not in half a minute
        for (int k = 0; k < kLanes; k++) {
            const int v = want[k].load();
            if (v != had_[k]) { const bool again = had_[k] == -2; had_[k] = v; plan[k].clear(); next_[k] = again ? t + 0.15 : t + 1.0 + 1.7 * k; gen_[k].fetch_add(1); }
            while (!plan[k].empty() && plan[k].front().t < t - 60) plan[k].pop_front();
            if (v >= 0 && voice(v).kind == Beat) {      // sixteen steps, on one clock for everybody: 0 rests, else the drum (6 low, 8 middle, 2 high, 5 tom)
                static const char* pat[5] = {"6.2.8.2.6.628.25", "6...8..26...8.2.", "6..86.2.6..82.8.", "6.8.6.8.6.8.6.8.", "6...8...8...8..."}; const double st = beat / 4; const float dens = pos[k][1].load();
                long i = (long)std::ceil(std::max(t + 0.15, next_[k]) / st - 1e-6);
                for (; i * st < t + 8; i++) { const char c = pat[voice(v).lo][i & 15]; const bool ghost = c == '.' && voice(v).lo != 4 && dens > 0 && u() < dens * 0.35f; if (voice(v).lo != 4) { const long bar = i >> 4; if (c != '.' && (i & 15) && ((bar * 7 + i * 5) % 11) == (bar % 5)) continue; if ((bar & 3) == 3 && c == '6' && (i & 15) > 7) continue; } if ((c == '.' && !ghost) || (voice(v).lo != 4 && (i & 15) && dens < 0 && u() < -dens * 0.7f)) continue;
                    const float m = c == '6' ? 36 : c == '8' ? 38 : c == '5' ? 45 : 42; int b = 0; const auto& S = notes_[v]; for (int s = 1; s < (int)S.size(); s++) if (std::fabs(S[s].midi - m) < std::fabs(S[b].midi - m)) b = s;
                    Note e; e.t = i * st + (voice(v).lo == 4 ? 0 : (u() - 0.5f) * 0.012f); e.s = v * 256 + b; e.vel = voice(v).lo == 4 ? ((i & 15) ? 0.55f : 0.9f) : (ghost ? 0.22f : (i & 3) ? 0.5f : 0.75f) * (0.85f + 0.3f * u()); e.pan = m == 42 ? 0.35f : m == 38 ? -0.15f : 0; e.y = m == 36 ? -0.8f : m == 42 ? 0.8f : 0; plan[k].push_back(e); push(k, e); }
                next_[k] = i * st; continue;
            }
            if (v < 0 || voice(v).kind != Notes) continue;
            while (next_[k] < t + 34) {
                static const int pent[5] = {2, 4, 6, 9, 11};
                std::vector<int> sc; for (int m = voice(v).lo; m <= voice(v).hi; m++) for (int p : pent) if (m % 12 == p) sc.push_back(m);
                const int top = (int)sc.size() - 1; const double pn = pieceNow.load(); const Looper::At ca = Looper::at(pn + next_[k] - t, pieceLen.load()); Theme& M = theme_[k][pn < 0 ? 0 : ca.i & 1];
                // like a loop: one phrase that is known again. It comes back as it was, a little higher, with another ending, then its answer. Every other chapter has the second phrase
                // It is heard two to four times and never twice the same: each time a note or a breath in it has changed. Then a new one grows, not far from where the last one was
                if (M.step.size() > 1 && M.voice == v && M.n > 0) { const int i = 1 + (int)(u() * (M.step.size() - 1.001f)); static const int st[6] = {-3, -2, -1, 1, 2, 3}; M.step[i] = st[(int)(u() * 5.99f)]; M.gap[(int)(u() * (M.gap.size() - 0.001f))] = u() < 0.3f ? 2.5f : u() < 0.5f ? 1.5f : 1.0f; if (u() < 0.35f && M.step.size() < 7) { M.step.push_back(u() < 0.5f ? 1 : -2); M.gap.push_back(1.5f); } else if (u() < 0.35f && M.step.size() > 2) { M.step.pop_back(); M.gap.pop_back(); } }
                if (M.step.empty() || M.voice != v || M.n >= M.life) { const float was = M.voice == v ? M.base : 0.48f; M = Theme(); M.voice = v; M.life = 2 + (int)(u() * 2.99f); const int c = 2 + (int)(u() * 4.5f), w0 = u() < 0.5f ? -1 : 1; M.base = std::min(0.80f, std::max(0.12f, was + 0.55f * (u() - 0.5f))); M.pace = 0.55f + 0.55f * u(); for (int i = 0; i < c; i++) { M.step.push_back(i ? (u() < 0.72f ? w0 : -w0 * 2) : 0); M.gap.push_back(u() < 0.25f ? 2.0f : 1.0f); } }
                M.n++; const int form = (int)(u() * 3.99f), n = (int)M.step.size(), lift = (form == 1 ? 1 : 0) + (pn >= 0 && ca.kind == Looper::Everyone ? 2 : 0), end = form == 2 ? (u() < 0.5f ? 1 : -1) : 0; const float mv = pos[k][1].load(), pace = M.pace * std::pow(2.0f, -0.6f * mv) * (std::strcmp(voice(v).file, "pad") ? 1.0f : 2.6f); at_[k] = std::min(top, std::max(0, (int)std::lround(M.base * top) + lift));
                double q = next_[k]; 
                for (int i = 0; i < n; i++) {
                    if (i) { at_[k] += (form == 3 ? -1 : 1) * M.step[i] + (i == n - 1 ? end : 0); if (at_[k] < 0) at_[k] = 1; if (at_[k] > top) at_[k] = std::max(0, top - 1); }
                    const int m = sc[at_[k]]; int b = 0; const auto& S = notes_[v]; for (int s = 1; s < (int)S.size(); s++) if (std::fabs(S[s].midi - m) < std::fabs(S[b].midi - m)) b = s;
                    if (beats) q = std::round(q / (beat / 2)) * (beat / 2);      // with drums, the players keep time
                    for (int s = 0, seen = 0; s < (int)S.size(); s++) if (std::fabs(S[s].midi - m) < 3.6f && u() < 1.0f / ++seen) b = s;      // not always the same recording of a note
                    Note e; e.t = q; e.s = v * 256 + b; e.rate = std::pow(2.0f, (m - S[b].midi) / 12.0f); e.vel = (0.45f + 0.40f * u()) * (i == n - 1 ? 0.8f : 1.0f); e.pan = (u() - 0.5f) * 1.1f; e.y = top ? 2.0f * at_[k] / top - 1 : 0;
                    plan[k].push_back(e); push(k, e); q += pace * (0.94f + 0.14f * u()) * M.gap[i];      // by hand: never quite even
                }
                next_[k] = q + voice(v).rest * (u() < 0.22f ? 1.7f + 0.8f * u() : 0.35f + 0.9f * u()) * std::pow(2.0f, -1.5f * mv);
            }
        }
    }
    // audio thread
    struct ChannelFeel* feel = nullptr;      // each lane goes to its own channel of the bed
    void render(float* L, float* R, int n) {
        std::memset(L, 0, n * sizeof(float)); std::memset(R, 0, n * sizeof(float));
        if (ready.load() != 2) return;
        const uint64_t c0 = clock_.load(); const double T = c0 / 48000.0;
        static thread_local std::vector<float> wet, la[kLanes], ra[kLanes]; wet.assign(n, 0.0f); for (int k = 0; k < kLanes; k++) { la[k].assign(n, 0.0f); ra[k].assign(n, 0.0f); }
        for (int k = 0; k < kLanes; k++) {
            const int w = want[k].load(); if (w != cur_[k]) { if (g_[k] < 0.002f) { cur_[k] = w; mix_[k] = 0; stay_[k] = (long)(48000 * (9 + 17 * ur())); pos_[k] = w >= 0 && voice(w).kind == Loop ? (size_t)(ur() * (float)(loop_[w].size() / 2 - 2 * kX)) : 0; } }
            const int v = cur_[k]; const float tg = v >= 0 && v == w ? gain[k].load() * voice(v).gain : 0; double e = 0;
            const int gn = gen_[k].load(); if (gn != genSeen_[k]) { genSeen_[k] = gn; }
            // two slow breaths that never line up: gusts, and sets of waves
            const float br = v >= 0 && voice(v).kind == Loop ? 0.80f + 0.20f * (float)(std::sin(T * 0.071 + k * 2.1) + std::sin(T * 0.113 + k * 1.3)) * 0.7f : 1, pan = 0.28f * (float)std::sin(T * 0.05 + k * 1.9);
            const float a = 1.0f - std::exp(-1.0f / 48000.0f / 0.9f);
            if (v >= 0 && voice(v).kind == Loop) {
                // never round and round: after a while it melts, over six seconds, into another moment of the same recording
                const std::vector<float>& x = loop_[v]; const size_t N = x.size() / 2, E = N - kX - 1; size_t p = std::min(pos_[k], N - 1);
                for (int i = 0; i < n; i++) {
                    if (!mix_[k] && (stay_[k] <= 0 || p >= E)) { size_t q = 0; for (int c = 0; c < 6; c++) { q = (size_t)(ur() * (float)(E - kX)); const size_t d = q > p ? q - p : p - q; if (d > 48000 * 9) break; } to_[k] = q; mix_[k] = 1; }
                    g_[k] += (tg - g_[k]) * a; float l = 1.4f * x[2 * p], r = 1.4f * x[2 * p + 1];
                    if (mix_[k]) { const float f = (float)mix_[k] / kX, fi = std::sin(f * 1.5707963f), fo = std::cos(f * 1.5707963f); const size_t q = to_[k] + mix_[k]; l = l * fo + 1.4f * x[2 * q] * fi; r = r * fo + 1.4f * x[2 * q + 1] * fi; if (++mix_[k] >= kX) { p = q; mix_[k] = 0; stay_[k] = (long)(48000 * (9 + 17 * ur())); } } else stay_[k]--;
                    l *= g_[k] * br * (1 - pan); r *= g_[k] * br * (1 + pan); la[k][i] += l; ra[k][i] += r; e += l * l + r * r; if (p + 1 < N) p++;
                }
                pos_[k] = p;
            } else if (v >= 0 && voice(v).kind == Deep) {
                for (int i = 0; i < n; i++) {
                    g_[k] += (tg - g_[k]) * a; const double t = T + i / 48000.0; const float sw = 0.35f + 0.65f * std::pow(0.5f + 0.5f * (float)std::sin(t * 0.52), 1.5f), s2 = 0.5f + 0.5f * (float)std::sin(t * 0.31 + 1);
                    ph_[0] += 36.708 / 48000; ph_[1] += 55.0 / 48000; ph_[2] += 73.416 / 48000; ph_[3] += 110.2 / 48000; for (double& q : ph_) if (q >= 1) q -= 1;
                    const float s = g_[k] * sw * (0.62f * si(ph_[0]) + 0.40f * s2 * si(ph_[1]) + 0.14f * si(ph_[2]) + 0.05f * s2 * si(ph_[3])); la[k][i] += s; ra[k][i] += s; e += s * s;
                }
            } else for (int i = 0; i < n; i++) g_[k] += (tg - g_[k]) * a;
            le_[k] = e;
        }
        Ev ev; while (peek(ev)) {      // notes due in this block
            if (ev.n.t * 48000 >= (double)(c0 + n)) break;
            pop(); if (ev.gen != gen_[ev.k].load() || ev.n.t < T - 0.25) continue;
            Play* q = &play_[0]; for (Play& p : play_) if (!p.x) { q = &p; break; } else if (p.p > q->p) q = &p;
            const Sample& s = notes_[ev.n.s / 256][ev.n.s % 256]; q->x = &s.x; q->p = 0; if (feel) feel->note(ev.k, voice(ev.n.s / 256).kind == Beat ? 33 : s.midi + 12 * std::log2(ev.n.rate)); q->rate = ev.n.rate; q->vel = ev.n.vel; q->pan = ev.n.pan; q->k = ev.k; q->off = std::max(0, (int)(ev.n.t * 48000 - (double)c0));
        }
        for (Play& p : play_) if (p.x) {
            const std::vector<float>& x = *p.x; const float l0 = p.vel * std::sqrt(0.5f * (1 - p.pan * 0.8f)) * 1.41f, r0 = p.vel * std::sqrt(0.5f * (1 + p.pan * 0.8f)) * 1.41f; double e = 0;
            for (int i = p.off; i < n; i++) { const size_t j = (size_t)p.p; if (j + 1 >= x.size()) { p.x = nullptr; break; } const float f = (float)(p.p - j), s = (x[j] + (x[j + 1] - x[j]) * f) * g_[p.k]; la[p.k][i] += s * l0; ra[p.k][i] += s * r0; e += s * s * p.vel * p.vel; p.p += p.rate; }
            p.off = 0; le_[p.k] += 2 * e;
        }
        for (int k = 0; k < kLanes; k++) {      // where it was put: dark to bright, close to far
            float* c = pz_[k]; const int v = cur_[k]; const Kind kd = v >= 0 ? voice(v).kind : Loop; const float base = kd == Notes ? 0.30f : kd == Beat ? 0.10f : kd == Loop ? 0.06f : 0.0f;
            for (int i = 0; i < n; i++) {
                for (int a = 0; a < 3; a++) c[a] += (pos[k][a].load(std::memory_order_relaxed) - c[a]) * 0.0004f;
                float* z = tn_[k]; const float l = la[k][i], r = ra[k][i]; z[0] += (l - z[0]) * 0.10f; z[1] += (r - z[1]) * 0.10f; z[2] += (z[0] - z[2]) * 0.10f; z[3] += (z[1] - z[3]) * 0.10f;
                const float dk = std::max(0.0f, -c[0]), br = std::max(0.0f, c[0]) * 0.9f, far = std::max(0.0f, c[2]), near = std::max(0.0f, -c[2]);
                const float ol = l + (z[2] - l) * dk * 0.95f + (l - z[0]) * br, orr = r + (z[3] - r) * dk * 0.95f + (r - z[1]) * br; const float dry = 1 - 0.65f * far + 0.2f * near;
                L[i] += ol * dry; R[i] += orr * dry; wet[i] += (ol + orr) * base * (1 + 2.2f * far - 0.85f * near);
            }
        }
        if (feel) for (int k = 0; k < kLanes; k++) feel->recorded(k, la[k].data(), ra[k].data(), n);
        // a wide, soft room: eight delays feeding each other
        static const int D[8] = {1949, 2333, 2819, 3307, 3691, 4177, 4657, 5119};
        for (int i = 0; i < n; i++) {
            float o[8], sum = 0; for (int d = 0; d < 8; d++) { o[d] = fd_[d][(fp_ - D[d]) & 8191]; lp_[d] += (o[d] - lp_[d]) * 0.32f; sum += lp_[d]; }
            for (int d = 0; d < 8; d++) fd_[d][fp_ & 8191] = wet[i] * 0.35f + (lp_[d] - sum * 0.25f) * 0.93f;
            fp_++; L[i] += 0.55f * (o[0] + o[2] - o[4] + o[6]); R[i] += 0.55f * (o[1] - o[3] + o[5] + o[7]);
        }
        for (int k = 0; k < kLanes; k++) { const float db = 10 * std::log10((float)(le_[k] / (2 * n)) + 1e-9f), v = std::min(1.0f, std::max(0.0f, (db + 52) / 34)); lvl[k] = lvl[k].load() + (v - lvl[k].load()) * std::min(1.0f, n / 48000.0f / (v > lvl[k].load() ? 0.06f : 0.5f)); }
        clock_.store(c0 + n);
    }
private:
    size_t to_[kLanes] = {0}, mix_[kLanes] = {0}; long stay_[kLanes] = {0}; uint32_t rs_ = (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count() | 1u; float ur() { rs_ ^= rs_ << 13; rs_ ^= rs_ >> 17; rs_ ^= rs_ << 5; return (rs_ >> 8) / 16777216.0f; }      // audio thread
    static constexpr size_t kX = 48000 * 6;          // the loop's end melts into its beginning
    struct Sample { float midi = 60; std::vector<float> x; };
    struct Play { const std::vector<float>* x = nullptr; double p = 0; float rate = 1, vel = 0, pan = 0; int k = 0, off = 0; };
    struct Ev { Note n; int k = 0, gen = 0; };
    std::vector<float> loop_[kVoices]; std::vector<Sample> notes_[kVoices]; std::thread th_;
    std::atomic<uint64_t> clock_{0}; std::atomic<int> gen_[kLanes] = {}; int genSeen_[kLanes] = {0}, had_[kLanes] = {-1, -1, -1, -1, -1}, at_[kLanes] = {-1, -1, -1, -1, -1}, cur_[kLanes] = {-1, -1, -1, -1, -1};
    float yWas_[kLanes] = {0}; double yT_[kLanes] = {0}; float bpmWas_ = 66, pz_[kLanes][3] = {{0}}, tn_[kLanes][4] = {{0}}; double next_[kLanes] = {0}, le_[kLanes] = {0}, ph_[4] = {0}; size_t pos_[kLanes] = {0}; float g_[kLanes] = {0}, fd_[8][8192] = {{0}}, lp_[8] = {0}; unsigned fp_ = 8192; Play play_[40];
    std::mt19937 rng_{std::random_device{}()}; float u() { return std::uniform_real_distribution<float>(0, 1)(rng_); }
    static float si(double p) { return (float)std::sin(p * 6.283185307179586); }
    // one queue a lane, UI to audio
    Ev q_[kLanes][256]; std::atomic<unsigned> qw_[kLanes] = {}, qr_[kLanes] = {}; int pk_ = 0;
    void push(int k, const Note& n) { const unsigned w = qw_[k].load(); if (w - qr_[k].load() >= 256) return; Ev& e = q_[k][w & 255]; e.n = n; e.k = k; e.gen = gen_[k].load(); qw_[k].store(w + 1); }
    bool peek(Ev& e) { bool any = false; for (int k = 0; k < kLanes; k++) { const unsigned r = qr_[k].load(); if (r != qw_[k].load() && (!any || q_[k][r & 255].n.t < e.n.t)) { e = q_[k][r & 255]; pk_ = k; any = true; } } return any; }
    void pop() { qr_[pk_].fetch_add(1); }
#ifdef __APPLE__
    static bool decode(const std::string& f, int ch, std::vector<float>& out) {
        CFURLRef u = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)f.c_str(), (CFIndex)f.size(), false); ExtAudioFileRef a = nullptr; const OSStatus s = u ? ExtAudioFileOpenURL(u, &a) : -1; if (u) CFRelease(u); if (s || !a) return false;
        AudioStreamBasicDescription d = {}; d.mSampleRate = 48000; d.mFormatID = kAudioFormatLinearPCM; d.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked; d.mBitsPerChannel = 32; d.mChannelsPerFrame = (UInt32)ch; d.mFramesPerPacket = 1; d.mBytesPerFrame = d.mBytesPerPacket = 4 * (UInt32)ch;
        bool ok = !ExtAudioFileSetProperty(a, kExtAudioFileProperty_ClientDataFormat, sizeof d, &d); std::vector<float> b((size_t)16384 * ch);
        while (ok) { AudioBufferList l; l.mNumberBuffers = 1; l.mBuffers[0] = {(UInt32)ch, (UInt32)(b.size() * 4), b.data()}; UInt32 n = 16384; if (ExtAudioFileRead(a, &n, &l)) ok = false; if (!n) break; out.insert(out.end(), b.begin(), b.begin() + (long)n * ch); }
        ExtAudioFileDispose(a); return ok && !out.empty();
    }
#endif
};
