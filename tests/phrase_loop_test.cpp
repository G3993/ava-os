// repeat to renew: c++ -std=c++17 -O2 -I src tests/phrase_loop_test.cpp -o /tmp/pl && /tmp/pl
#include "live_jam.h"
#include <cstdio>
#include <memory>
static int bad = 0;
static void ok(bool c, const char* what, double v = 0) { printf("%s  %s  (%.3f)\n", c ? "PASS" : "FAIL", what, v); if (!c) bad++; }
// a "model": a drum on every beat (louder on one) and a note that is different every beat. `shift` moves its beat.
struct Model {
    double per = 0.5; long long t = 0, shift = 0; double ph = 0; bool pad = false; float g = 1; unsigned r = 7; long long lastB = -1; double hz = 300;
    void run(float* L, float* R, int n) {
        for (int i = 0; i < n; i++, t++) {
            if (pad) { const double s = (double)t / 48000; const float v = g * 0.15f * (float)(std::sin(6.2831853 * 110 * s) + std::sin(6.2831853 * (165 + 20 * std::sin(s * 0.2)) * s)); L[i] = R[i] = v; continue; }
            const double b = (double)(t + shift) / 48000 / per; const long long k = (long long)b; const double x = (b - k) * per;
            if (k != lastB) { lastB = k; r = r * 1664525u + 1013904223u; hz = 200 + (r >> 20) % 900; }
            ph += 6.2831853 * hz / 48000;
            const float drum = (k % 4 ? 0.25f : 0.6f) * (float)(std::exp(-x * 40) * std::sin(6.2831853 * 90 * x)), note = 0.12f * (float)(std::exp(-x * 5) * std::min(1.0, x * 200) * std::sin(ph));
            L[i] = R[i] = g * (drum + note);
        }
    }
};
struct Rig {
    std::unique_ptr<LiveJam> j{new LiveJam}; Model m; std::vector<float> in, out;
    Rig() { j->sup.amount.store(0); }
    void run(double sec) {
        float L[512], R[512], a[512], b[512];
        for (long long k = 0; k < (long long)(sec * 48000 / 512); k++) {
            m.run(L, R, 512); in.insert(in.end(), L, L + 512);
            j->process(L, R, 512, a, b); out.insert(out.end(), L, L + 512);
            if (k % 24 == 0) j->phrase.align();
        }
    }
};
static double corr(const std::vector<float>& x, size_t a, size_t b, size_t n) {
    double s = 0, p = 0, q = 0; for (size_t i = 0; i < n; i++) { s += (double)x[a + i] * x[b + i]; p += (double)x[a + i] * x[a + i]; q += (double)x[b + i] * x[b + i]; } return s / (std::sqrt(p * q) + 1e-12);
}
static double rms(const std::vector<float>& x, size_t a, size_t n) { double s = 0; for (size_t i = 0; i < n; i++) s += (double)x[a + i] * x[a + i]; return std::sqrt(s / n); }
static double jump(const std::vector<float>& x, size_t a, size_t n) { double m = 0; for (size_t i = 1; i < n; i++) m = std::max(m, (double)std::fabs(x[a + i] - x[a + i - 1])); return m; }
int main() {
    {   Rig r; r.run(30); bool same = r.in == r.out; ok(same, "off: the model passes untouched"); }
    for (float v : {0.0f, 0.3f, 1.0f}) {
        Rig r; r.run(30); r.j->phrase.renew.store(v);
        auto g = r.j->holdPhrase(4, 0); ok(g.frames > 0 && std::fabs(g.seconds - 8) < 0.1, "cut: four bars at 120 are 8 s", g.seconds);
        const size_t a = r.out.size(), L = (size_t)g.frames; r.run(g.seconds * 26);
        const int st = r.j->phrase.steps; int kept = 0, all = 0;
        for (int p = 1; p < 24; p++) for (int s = 0; s < st; s++) { const size_t w = L / st, q = a + p * L + s * w + 4800; kept += corr(r.out, q, q + L, w - 9600) > 0.98; all++; }
        const double f = 1.0 - (double)kept / all; char t[80]; snprintf(t, sizeof t, "renew %.1f: that share of the half bars is new each time round", v);
        ok(std::fabs(f - v) < 0.09, t, f);
        ok(jump(r.out, a, r.out.size() - a) < 1.5 * jump(r.in, 0, r.in.size()), "no clicks", jump(r.out, a, r.out.size() - a) / jump(r.in, 0, r.in.size()));
        const double lv = 20 * std::log10(rms(r.out, r.out.size() - 5 * L, 5 * L) / rms(r.in, r.in.size() - 5 * L, 5 * L)); ok(std::fabs(lv) < 1.5, "level after 25 times round, dB off", lv);
    }
    {   // sixty times round at a third, with other dice each time: nothing builds up
        double worst = 0; for (int k = 0; k < 6; k++) { Rig r; r.run(30 + k * 1.37); r.j->phrase.renew.store(0.1f + 0.15f * k); auto g = r.j->holdPhrase(4, 0); r.run(g.seconds * 60 + k);
            const size_t n = (size_t)g.frames * 8; const double d = 20 * std::log10(rms(r.out, r.out.size() - n, n) / rms(r.in, r.in.size() - n, n)); if (std::fabs(d) > std::fabs(worst)) worst = d; }
        ok(std::fabs(worst) < 1.5, "sixty times round at six settings, worst dB off", worst); }
    {   // the model's beat slips by 0.23 s, then a whole new phrase is asked for: do the drums still land on the phrase's beat?
        Rig r; r.run(30); r.j->phrase.renew.store(0); auto g = r.j->holdPhrase(4, 0); const size_t a = r.out.size(), L = (size_t)g.frames; r.run(g.seconds);
        r.m.shift = 11040; r.run(g.seconds * 1.02); r.j->phrase.fresh.store(8); r.run(g.seconds * 3);
        double worst = 0; for (int b = 0; b < 16; b++) { // the drum in each beat of the renewed phrase against the first one
            auto peak = [&](size_t s) { size_t bi = 0; double bv = -1; const size_t w = L / 16; for (size_t i = 0; i < w; i += 48) { double e = 0; for (size_t k = 0; k < 480; k++) { const float v = r.out[s + b * w + i + k - w / 4]; e += v * v; } if (e > bv) { bv = e; bi = i; } } return (double)bi / 48; };
            worst = std::max(worst, std::fabs(peak(a) - peak(a + 3 * L))); }
        ok(r.j->phrase.changes.load() == 8, "NEW renews every half bar once", r.j->phrase.changes.load());
        ok(worst < 25, "after the model's beat slipped, new half bars land on the beat (ms off)", worst); }
    {   // the model falls silent
        Rig r; r.run(30); r.j->phrase.renew.store(0.7f); auto g = r.j->holdPhrase(4, 0); r.run(4); r.m.g = 0; const size_t q = r.out.size(); r.run(40);
        double lo = 1; for (size_t p = q + 4 * 48000; p + 48000 < r.out.size(); p += 48000) lo = std::min(lo, rms(r.out, p, 48000)); (void)g;
        ok(lo > 0.02, "the model goes silent: the phrase goes on, no holes", lo); }
    {   // the journey rises: a phrase held at a low point rises with it
        Rig r; r.m.g = 0.4f; r.j->phrase.level.store(0.4f); r.run(30); r.j->phrase.renew.store(0); auto g = r.j->holdPhrase(4, 0); const size_t L = (size_t)g.frames, a = r.out.size(); r.run(g.seconds * 2); r.j->phrase.level.store(0.8f); r.run(g.seconds * 2);
        const double k = rms(r.out, a + 3 * L, L) / rms(r.out, a + L, L); ok(std::fabs(k - 2) < 0.15, "journey twice as high: the held phrase twice as loud", k); }
    {   // no beat, then handing back
        Rig r; r.m.pad = true; r.run(30); r.j->phrase.renew.store(0.5f); auto g = r.j->holdPhrase(4, 0); const size_t a = r.out.size(); r.run(60);
        double lo = 9, hi = 0; for (size_t p = a; p + 24000 < r.out.size(); p += 24000) { const double v = rms(r.out, p, 24000); lo = std::min(lo, v); hi = std::max(hi, v); }
        ok(!g.beat, "a pad has no beat"); ok(hi / lo < 2.2, "a pad stays even (loudest over quietest half second)", hi / lo); ok(jump(r.out, a, r.out.size() - a) < 1.6 * jump(r.in, 0, r.in.size()), "a pad: no clicks", jump(r.out, a, r.out.size() - a) / jump(r.in, 0, r.in.size()));
        r.j->phrase.stop(); r.run(2); const size_t q = r.out.size(); r.run(2); bool same = true; for (size_t i = q; i < r.out.size(); i++) same &= r.in[i] == r.out[i]; ok(same && r.j->phrase.state.load() == 0, "handed back: the model as it is"); }
    printf(bad ? "%d FAILED\n" : "ALL PASS\n", bad); return bad;
}
