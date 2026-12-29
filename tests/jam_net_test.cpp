// c++ -std=c++17 -O2 -Isrc tests/jam_net_test.cpp -o /tmp/jnt && /tmp/jnt      — the buffer against a made-up clock: ten minutes run in seconds
#include "jam_net.h"
#include <cstdio>
#include <deque>
#include <random>
#include <memory>
void JamNet::start() {} void JamNet::stop() {}
static int bad = 0;
static void ok(bool c, const char* w, double v) { printf("%s  %-66s %.4f\n", c ? "PASS" : "FAIL", w, v); if (!c) bad++; }
static void packet(uint8_t* b, uint32_t seq, uint64_t pos, double hz, float amp) {
    memcpy(b, "AVAL", 4); uint16_t v = 1, c = 2; uint32_t r = 48000; memcpy(b + 4, &v, 2); memcpy(b + 6, &c, 2); memcpy(b + 8, &r, 4); memcpy(b + 12, &seq, 4); memcpy(b + 16, &pos, 8);
    float x[240]; for (int i = 0; i < 120; i++) { const double p = 6.283185307179586 * hz * (double)(pos + i) / 48000; x[2 * i] = amp * (float)sin(p); x[2 * i + 1] = amp * (float)cos(p); } memcpy(b + 24, x, sizeof x);
}
struct Res { double maxStep = 0, ripple = 0, delayMin = 1e9, delayMax = 0, silent = 0, ppm = 0; long gaps = 0, lost = 0, late = 0; double first = -1, lastSound = 0; };
// ppmOff: how much faster the sender's clock is · loss, lateP: share of packets · jitter in ms · burst: packets sent together · stopAt/backAt/restart in seconds
static Res run(double sec, double ppmOff, double loss, double lateP, double jitter, int burst, int n, float buf, double stopAt = 1e9, double backAt = 1e9, bool restart = false, float buf2 = 0) {
    auto j = std::make_unique<JamNet>(); j->bufferMs = buf; std::mt19937 g(7); std::uniform_real_distribution<double> u(0, 1); Res o; const float amp = 0.5f;
    struct P { double at; std::vector<uint8_t> b; }; std::vector<P> fly; double tSend = 0; uint64_t pos = 1000000; uint32_t seq = 5; std::vector<float> L(n), R(n); double t = 0; float pl = 0; bool rs = false;
    const double per = 120.0 / (48000 * (1 + ppmOff * 1e-6)), step = 2 * 3.14159265 * 440 / 48000 * amp; long k = 0; double sm = 0; int sn = 0; double lo = 9, hi = 0;
    for (; t < sec; t += n / 48000.0) {
        while (tSend <= t) {
            for (int q = 0; q < burst; q++) { const double at = tSend; if (at >= stopAt && at < backAt) { if (restart && !rs) { rs = true; pos = 0 - 120ull * 0; seq = 0; } if (!restart) { pos += 120; seq++; } continue; }
                P p; p.b.resize(984); packet(p.b.data(), seq++, pos, 440, amp); pos += 120; p.at = at + u(g) * jitter / 1000 + (u(g) < lateP ? 0.060 : 0); if (u(g) >= loss) fly.push_back(std::move(p)); }
            tSend += per * burst;
        }
        std::sort(fly.begin(), fly.end(), [](const P& a, const P& b) { return a.at < b.at; }); size_t m = 0; while (m < fly.size() && fly[m].at <= t) j->push(fly[m++].b.data(), 984); fly.erase(fly.begin(), fly.begin() + m);
        if (buf2 > 0 && t > sec / 2) j->bufferMs = buf2;
        j->read(L.data(), R.data(), n); k++;
        for (int i = 0; i < n; i++) { o.maxStep = std::max(o.maxStep, (double)fabsf(L[i] - pl)); pl = L[i]; const double e = std::hypot(L[i], R[i]); if (e > 0.01) { if (o.first < 0) o.first = t; o.lastSound = t; } if (o.first >= 0 && t > o.first + 1 && e < 0.01) o.silent += 1 / 48000.0; if (t > 5) { lo = std::min(lo, e); hi = std::max(hi, e); } }
        if (t > 40 || (sec <= 40 && t > sec - 5)) { const double f = j->fillMs; o.delayMin = std::min(o.delayMin, f); o.delayMax = std::max(o.delayMax, f); }
    }
    o.ripple = hi - lo; o.gaps = j->gaps; o.lost = j->lost; o.late = j->late; o.ppm = j->ppm; o.maxStep /= step; return o;
}
int main() {
    for (int n : {128, 512}) for (double d : {0.0, 60.0, -60.0, 300.0, -300.0}) {
        Res r = run(600, d, 0, 0, 1.0, 1, n, 20); printf("-- ten minutes, clocks %+.0f ppm apart, block %d: held %.1f to %.1f ms, measured %+.0f ppm\n", d, n, r.delayMin, r.delayMax, r.ppm);
        ok(r.gaps == 0 && r.silent == 0, "never a gap", r.gaps); ok(r.ripple < 0.005, "the tone keeps its level (ripple)", r.ripple); ok(r.delayMin > 17 && r.delayMax < 23, "the delay stays where it was set (spread, ms)", r.delayMax - r.delayMin); ok(r.maxStep < 1.02, "no click (steepest step against the tone's own)", r.maxStep);
    }
    { Res r = run(60, 80, 0, 0, 2, 4, 512, 20); ok(r.gaps == 0, "packets sent four at a time (a 512-sample sender): gaps", r.gaps); }
    { Res r = run(60, 80, 0.01, 0, 1, 1, 256, 20); printf("-- 1%% lost: %ld lost, %ld short fades, silent %.2f s of 60\n", r.lost, r.gaps, r.silent); ok(r.lost > 150 && r.lost < 350, "lost packets are counted", r.lost); ok(r.maxStep < 1.1, "lost packets do not click", r.maxStep); ok(r.silent < 2, "only the hole itself goes quiet (seconds)", r.silent); }
    { Res r = run(60, 80, 0, 0.01, 1, 1, 256, 20); printf("-- 1%% arrive 60 ms late: %ld late, %ld fades\n", r.late, r.gaps); ok(r.late > 150, "late packets are counted and not played out of place", r.late); ok(r.maxStep < 1.1, "late packets do not click", r.maxStep); }
    { Res r = run(60, 80, 0, 0.01, 1, 1, 256, 80); ok(r.gaps == 0, "the same with an 80 ms buffer: none missed", r.gaps); }
    { Res r = run(20, 0, 0, 0, 1, 1, 256, 20, 10); ok(r.maxStep < 1.1, "the sender stops: fades, no click", r.maxStep); ok(r.lastSound < 10.06, "and is silent (last sound at, s)", r.lastSound); }
    { Res r = run(20, 0, 0, 0, 1, 1, 256, 20, 8, 12); ok(r.lastSound > 19.9 && r.maxStep < 1.1, "it comes back after 4 s, same stream", r.lastSound); }
    { Res r = run(20, 0, 0, 0, 1, 1, 256, 20, 8, 8.2, true); ok(r.lastSound > 19.9 && r.maxStep < 1.1, "the sender is restarted from zero", r.lastSound); ok(r.silent < 0.4, "back within (s silent)", r.silent); }
    { Res r = run(40, 50, 0, 0, 1, 1, 256, 20, 1e9, 1e9, false, 60); ok(r.delayMin > 55 && r.delayMax < 65 && r.maxStep < 1.1, "the buffer is moved 20 to 60 ms while playing", r.delayMin); }
    { JamNet j; uint8_t b[984] = {0}; ok(!j.push(b, 984) && !j.push(b, 10), "anything that is not ours is refused", j.bad); packet(b, 0, 0, 440, 1); float nan = NAN; memcpy(b + 24, &nan, 4); ok(j.push(b, 984), "a broken sample does not get through", 0); }
    printf(bad ? "%d FAILED\n" : "ALL PASS\n", bad); return bad;
}
