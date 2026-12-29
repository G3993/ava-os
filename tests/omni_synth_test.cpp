// c++ -std=c++17 -O2 -Isrc tests/omni_synth_test.cpp -o t && ./t [out.wav]
// Every OmniSynth sound on every zone: heard, felt inside the band its transducer can move, no clicks past full scale,
// and silent again after letting go. Then the orbit: each path plays only the rings that are switched on, in time.
#include "omni_synth.h"
#include <cstdio>
#include <memory>
static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { bad++; printf("FAIL %s\n", what); } }
struct Out { std::vector<float> L, R, z[5]; };
static void run(OmniSynth& s, Out& o, float sec) {
    const int B = 512; for (int left = (int)(sec * 48000); left > 0; left -= B) {
        const size_t at = o.L.size(); o.L.resize(at + B); o.R.resize(at + B); float* z[5]; for (int k = 0; k < 5; k++) { o.z[k].resize(at + B); z[k] = &o.z[k][at]; }
        s.render(&o.L[at], &o.R[at], z, B); } }
static float peak(const std::vector<float>& v, size_t a = 0) { float p = 0; for (size_t i = a; i < v.size(); i++) { if (!std::isfinite(v[i])) return 1e9f; p = std::max(p, std::fabs(v[i])); } return p; }
static double rms(const std::vector<float>& v) { double e = 0; for (float x : v) e += x * x; return std::sqrt(e / std::max<size_t>(1, v.size())); }
int main(int argc, char** argv) {
    for (int p = 0; p < OmniSynth::NP; p++) {
        printf("%-7s", OmniSynth::sound(p).name);
        for (int z = 4; z >= 0; z--) {
            auto s = std::make_unique<OmniSynth>(); s->space = 0; for (int k = 0; k < 5; k++) s->patch[k] = p;
            Out o; run(*s, o, 0.1f); s->press(1, z, 3, 0.9f); run(*s, o, 1.0f); const double h = rms(o.L), f = rms(o.z[z]);
            dsp::BandPass bp; const float hi = z == 4 ? 200.0f : 90.0f; bp.design(9, hi, 48000); std::vector<float> in; for (float x : o.z[z]) in.push_back(bp.process(x));
            printf("  %d: %.3f/%.3f %3.0f%%", z, h, f, 100 * rms(in) / std::max(1e-9, f));
            check(h > 0.01, "heard"); check(f > 0.05, "felt"); check(rms(in) / std::max(1e-9, f) > 0.85, "felt inside the band"); check(peak(o.L) <= 0.85f && peak(o.z[z]) <= 0.9f, "level");
            for (int k = 0; k < 5; k++) if (k != z) check(peak(o.z[k]) < 1e-6f, "only its own zone");
            s->release(1); run(*s, o, 7.0f); check(peak(o.L, o.L.size() - 4800) < 1e-3f && peak(o.z[z], o.z[z].size() - 4800) < 1e-3f, "silent after"); check(s->voices.load() == 0, "voices end");
        }
        printf("\n");
    }
    for (int w = 0; w < OmniSynth::NPATH; w++) {
        auto s = std::make_unique<OmniSynth>(); s->way = w; s->bpm = 120; static const int sp[5] = {0, 3, 2, 0, 1}; for (int z = 0; z < 5; z++) s->speed[z] = sp[z];
        s->orbit = true; Out o; run(*s, o, 8.0f); int c[5] = {0}; for (int z = 0; z < 5; z++) for (int k = 0; k < 8; k++) c[z] += s->hits[z][k];
        printf("%-7s notes in 8 s: head %d heart %d belly %d root %d feet %d\n", OmniSynth::path(w).name, c[0], c[1], c[2], c[3], c[4]);
        check(!c[0] && !c[3], "still rings stay still"); check(c[1] > c[2] && c[2] > c[4] && c[4] > 0, "speeds"); if (w == 0) check(c[1] == 32 && c[2] == 16 && c[4] == 8, "in time");
        s->hush(); run(*s, o, 6); check(peak(o.L, o.L.size() - 4800) < 1e-3f, "hush");
    }
    {   // more fingers than voices, everything loud: still finite and inside full scale
        auto s = std::make_unique<OmniSynth>(); s->heard = 1; s->felt = 1; s->space = 1; for (int i = 0; i < 40; i++) s->press(i, i % 5, i % 8, 1); Out o; run(*s, o, 3); check(peak(o.L) <= 0.81f, "full chord heard"); for (auto& z : o.z) check(peak(z) <= 0.86f, "full chord felt"); }
    for (int k = 0; k < 12; k++) for (int sc = 0; sc < 4; sc++) { OmniSynth s; s.key = k; s.scale = sc; for (int z = 0; z < 5; z++) for (int i = 0; i < 8; i++) { const float f = s.feltHz(s.cellNote(z, i)); check(f >= 20 && f < 80, "felt note range"); } }
    if (argc > 1) {
        auto s = std::make_unique<OmniSynth>(); Out o; s->orbit = true; for (int w : {1, 2, 5, 4}) { s->way = w; run(*s, o, 8); } s->orbit = false; run(*s, o, 3);
        FILE* f = fopen(argv[1], "wb"); const uint32_t n = o.L.size(), by = n * 4, rate = 48000, br = rate * 4, sz = 36 + by, fl = 16; const uint16_t pcm = 1, ch = 2, al = 4, bi = 16;
        fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bi, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&by, 4, 1, f);
        for (uint32_t i = 0; i < n; i++) { int16_t a = (int16_t)(o.L[i] * 32000), b = (int16_t)(o.R[i] * 32000); fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f); } fclose(f); printf("peak %.2f rms %.3f\n", peak(o.L), rms(o.L));
    }
    printf(bad ? "%d FAILED\n" : "all good\n", bad); return bad != 0;
}
