// c++ -std=c++17 -O2 -Isrc tests/orbit_synth_test.cpp -o t && ./t
#include "orbit_synth.h"
#include <cstdio>
#include <memory>
static int bad = 0; static void ok(bool c, const char* t, double v = 0) { printf("%s  %s (%.4f)\n", c ? "ok  " : "FAIL", t, v); bad += !c; }
struct Out { double pk = 0, z[5] = {0}; bool any = false, fin = true; };
static Out play(OrbitSynth& o, double sec, int block) {
    Out r; std::vector<float> b[7]; long left = (long)(sec * 48000); while (left > 0) { const int n = (int)std::min<long>(block, left); left -= n; float* q[7]; for (int i = 0; i < 7; i++) { b[i].assign(n, 0); q[i] = b[i].data(); }
        r.any |= o.render(q[0], q[1], q + 2, n); for (int i = 0; i < 7; i++) for (float x : b[i]) { r.fin &= std::isfinite(x); (i < 2 ? r.pk : r.z[i - 2]) = std::max(i < 2 ? r.pk : r.z[i - 2], (double)std::fabs(x)); } } return r; }
int main() {
    OrbitSynth::Sample s; for (int i = 0; i < 9600; i++) s.x.push_back(0.8f * std::sin(i * 0.06f) * std::exp(-i / 2500.0f));
    auto mk = [&] { auto o = std::make_unique<OrbitSynth>(); o->bank[0] = &s; o->bpm = 120; o->gravity = 0; return o; };
    auto add = [](OrbitSynth& o, int i, int z, float beats, float u, int dir = 1) { o.p[i].ring = z; o.p[i].beats = beats; o.p[i].dir = dir; o.p[i].seed = 77 + i; o.p[i].put = u; o.p[i].on = true; };
    { auto o = mk(); ok(!play(*o, 0.5, 512).any, "nothing on it: silent, untouched"); add(*o, 0, 1, 2, 0.5f); o->g[1][0].vel = 1; const Out r = play(*o, 3, 512); ok(o->p[0].hits == 0 && r.pk == 0, "stopped: no strike"); }
    for (float ch : {0.0f, 1.0f}) for (float gr : {0.0f, 1.0f}) for (int dir : {1, -1}) for (int bl : {64, 127, 512, 1024}) { auto o = mk(); o->chaos = ch; o->gravity = gr; add(*o, 0, 1, 2, 0.5f, dir); o->g[1][0].vel = 1; o->run = true; const Out r = play(*o, 10, bl); if (o->p[0].hits != 10 || !r.fin) { printf("chaos %.0f gravity %.0f dir %d block %d: ", ch, gr, dir, bl); ok(false, "ten laps, ten strikes", o->p[0].hits); } }
    ok(true, "ten laps give ten strikes: chaos, gravity, both ways, any block");
    { auto o = mk(); add(*o, 0, 2, 2, 0.5f); for (int k = 0; k < 4; k++) { o->g[2][k].at = k / 4.0f + 0.1f; o->g[2][k].vel = 1; } o->run = true; const Out r = play(*o, 10, 512); ok(o->p[0].hits == 40, "four gates: four a lap", o->p[0].hits); ok(r.z[2] > 0.3 && r.z[0] + r.z[1] + r.z[3] + r.z[4] < 1e-6, "felt on its own ring only", r.z[2]); ok(r.pk > 0.05 && r.pk < 0.9, "heard, not too loud", r.pk); }
    { auto o = mk(); add(*o, 0, 0, 4, 0.0f); add(*o, 1, 0, 4, 0.5f, -1); o->run = true; play(*o, 10, 512); ok(o->p[0].hits == 10 && o->p[1].hits == 10, "opposite ways: they meet twice a lap", o->p[0].hits); }
    { auto o = mk(); add(*o, 0, 0, 4, 0.2f); add(*o, 1, 0, 4, 0.2f); o->run = true; play(*o, 5, 512); ok(o->p[0].hits == 0, "side by side for ever: no flood", o->p[0].hits); }
    { auto o = mk(); add(*o, 0, 1, 2, 0.5f); o->g[1][0].vel = 1; o->p[0].mute = true; o->run = true; const Out r = play(*o, 5, 512); ok(r.pk == 0 && r.z[1] < 1e-6, "muted: neither heard nor felt", r.pk); }
    { auto o = mk(); o->bpm = 190; for (int i = 0; i < 24; i++) { add(*o, i, i % 5, 0.5f + 0.13f * i, i / 24.0f, i % 2 ? 1 : -1); o->p[i].level = 1.5f; } for (auto& z : o->g) for (int k = 0; k < 8; k++) { z[k].at = k / 8.0f; z[k].vel = 1.4f; } o->chaos = 1; o->run = true; o->rec = true; const Out r = play(*o, 1, 512); ok(r.fin && r.pk < 0.86, "all 24 at once: held in", r.pk); ok(o->fw == 96000, "recorder has every sample", o->fw); o->run = false; o->rec = false; for (int i = 0; i < 24; i++) o->p[i].on = false; play(*o, 6, 512); ok(!play(*o, 0.1, 512).any, "stopped: falls silent"); }
    { float e = 0, back = 0; for (int k = 0; k < 40; k++) for (float ch : {0.0f, 0.5f, 1.0f}) { float w = -1; for (int i = 0; i < 1000; i++) { const float x = OrbitSynth::place(i / 1000.0f, k, 1, ch); back = std::max(back, w - x); w = x; e = std::max(e, std::fabs(OrbitSynth::place(OrbitSynth::unplace(x, k, 1, ch), k, 1, ch) - x)); } } ok(back <= 0, "never goes backwards", back); ok(e < 1e-3, "a dropped planet lands where it was dropped", e); }
    printf(bad ? "%d FAILED\n" : "all passed\n", bad); return bad; }
