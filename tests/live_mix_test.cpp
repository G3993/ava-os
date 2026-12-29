// the whole mixer with a piece playing and someone playing live: heard once, felt, both sides. 
// c++ -std=c++17 -O2 -Isrc tests/live_mix_test.cpp src/audio_mix.cpp src/engine.cpp src/analysis.cpp src/stem_player.cpp src/audio_in_common.cpp src/jam_net.mm -framework Accelerate -framework Foundation
#include <atomic>
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <memory>
#include <functional>
#include <algorithm>
#include <map>
#include <deque>
#include <chrono>
#define private public
#include "audio_out.h"
#include "channel_feel.h"
#include "audio_in.h"
#include <memory>
#include <cstdio>
static int bad = 0; static void ok(bool c, const char* w, double v) { printf("%s  %-72s %.4f\n", c ? "PASS" : "FAIL", w, v); if (!c) bad++; }
static double amp(const std::vector<float>& x, double hz) { double a = 0, b = 0; for (size_t i = 0; i < x.size(); i++) { a += x[i] * sin(6.283185307 * hz * i / 48000); b += x[i] * cos(6.283185307 * hz * i / 48000); } return 2 * std::hypot(a, b) / x.size(); }
static double rms(const std::vector<float>& x) { double s = 0; for (float v : x) s += v * v; return std::sqrt(s / x.size()); }
static long gT = 0; static ChannelFeel* gF;
static bool piece(void*, float* L, float* R, int n) { for (int i = 0; i < n; i++) L[i] = R[i] = 0.1f * (float)sin(6.283185307 * 300 * (gT + i) / 48000); std::vector<float> z(n, 0.f); gF->recorded(2, L, R, n); return true; }
struct Out { std::vector<float> ch[8]; };
enum { None, Cable, Net, Link };
static Out run(int from, bool hear, bool song, bool mute, float feetHz, bool playing = true, float gap = 0) {
    auto E = std::make_unique<Engine>(); E->init(); auto U = std::make_unique<OutputUnit>(); auto F = std::make_unique<ChannelFeel>(); auto J = std::make_unique<LiveJam>(); auto N = std::make_unique<JamNet>(); gF = F.get(); gT = 0; J->sup.amount.store(0);
    StereoRing tap, in; tap.init(48000); in.init(48000); struct Hack : OutputUnit {}; E->params.engineMode.store(4); E->params.musicChanL.store(0); E->params.masterVolume.store(1); E->params.musicGain.store(1); E->params.vibOn.store(1); E->params.surrChanL.store(-1); E->params.takeOver.store(mute);
    for (int z = 0; z < 5; z++) { E->params.zoneChan[z].store(2 + z); E->params.zoneChan2[z].store(-1); E->params.zoneTrim[z].store(1); }
    if (playing) U->genRead = piece; U->chan = F.get(); U->jam = J.get(); U->songUnder = song; U->tapMutesSource = mute; F->on = true; F->src[2] = 1; F->amount[2] = 0.5f; for (int z = 0; z < 5; z++) F->tune[z] = z == 4 ? feetHz : 50;
    if (from == Cable) { U->inRing = &in; U->inToSpeakers = hear; } if (from == Net) { U->net = N.get(); N->hear = hear; }
    StereoRing lk; lk.init(48000); if (from == Link) { U->linkRing = &lk; U->linkOn = true; U->linkInTap = true; }
    const int n = 256, C = 8; std::vector<float> d(n * C), x(n * 2), t(n * 2); Out o; uint32_t seq = 0; long sent = 0;
    U->start(0, E.get(), &tap);
    for (int b = 0; b < 48000 * 12 / n; b++, gT += n) {
        for (int i = 0; i < n; i++) { const double s = (gT + i) / 48000.0, e = (gap > 0 && s > 8) ? 0 : 1; x[2 * i] = (float)(e * 0.2 * sin(6.283185307 * 700 * s)); x[2 * i + 1] = (float)(e * 0.2 * sin(6.283185307 * 1100 * s)); t[2 * i] = t[2 * i + 1] = song ? (float)(0.1 * sin(6.283185307 * 500 * s)) : 0; }
        if (from == Link) { lk.push(x.data(), n); for (int i = 0; i < n * 2; i++) t[i] += x[i]; }      // the main capture hears that app too
        tap.push(t.data(), n); if (from == Cable) in.push(x.data(), n);
        if (from == Net) for (; sent < gT + n; sent += 120) { uint8_t p[984]; memcpy(p, "AVAL", 4); uint16_t v = 1, c = 2; uint32_t r = 48000; uint64_t q = sent; memcpy(p + 4, &v, 2); memcpy(p + 6, &c, 2); memcpy(p + 8, &r, 4); memcpy(p + 12, &seq, 4); memcpy(p + 16, &q, 8); seq++; float y[240]; for (int i = 0; i < 120; i++) { const double s = (sent + i) / 48000.0; y[2 * i] = (float)(0.2 * sin(6.283185307 * 700 * s)); y[2 * i + 1] = (float)(0.2 * sin(6.283185307 * 1100 * s)); } memcpy(p + 24, y, 960); N->push(p, 984); }
        renderOutputBlock(U.get(), E.get(), d.data(), n, C, 640);
        if (gT > 48000 * 10) for (int i = 0; i < n; i++) for (int c = 0; c < C; c++) o.ch[c].push_back(d[i * C + c]);
    }
    return o;
}
// a stand-in for the device: only remembers the ring and the engine
static bool gOpen = false; bool OutputUnit::start(unsigned, Engine* e, StereoRing* r) { engine_ = e; ring_ = r; gOpen = true; return true; } void OutputUnit::stop() {}
int main() {
    const Out base = run(None, false, false, false, 40); printf("piece alone: heard %.3f, felt feet %.3f belly %.3f\n", amp(base.ch[0], 300), rms(base.ch[6]), rms(base.ch[4]));
    for (int from : {Cable, Net}) {
        const char* w = from == Cable ? "cable" : "USB-C"; printf("-- %s, with a piece\n", w);
        Out o = run(from, true, false, false, 40); ok(fabs(amp(o.ch[0], 700) - 0.2) < 0.01, "left is heard once, on the left (0.2 in)", amp(o.ch[0], 700)); ok(fabs(amp(o.ch[1], 1100) - 0.2) < 0.01, "right is heard once, on the right", amp(o.ch[1], 1100)); ok(amp(o.ch[0], 1100) < 0.002 && amp(o.ch[1], 700) < 0.002, "the sides stay apart", amp(o.ch[0], 1100)); ok(fabs(amp(o.ch[0], 300) - amp(base.ch[0], 300)) < 0.01, "the piece is as loud as before", amp(o.ch[0], 300));
        ok(rms(o.ch[3]) > rms(base.ch[3]) + 0.05, "felt on the bed (heart, over the piece alone)", rms(o.ch[3])); double pk = 0; for (auto& c : o.ch) for (float v : c) pk = std::max(pk, (double)fabsf(v)); ok(pk <= 0.981, "nothing over the limit", pk);
        o = run(from, false, false, false, 40); ok(amp(o.ch[0], 700) < 0.002 && rms(o.ch[3]) > rms(base.ch[3]) + 0.05, "'hear' off: felt, not heard", amp(o.ch[0], 700));
        for (bool mute : {true, false}) { o = run(from, true, true, mute, 40); ok(fabs(amp(o.ch[0], 700) - 0.2) < 0.01, mute ? "with a song under it (AVA plays the song): heard once" : "with a song under it (Spotify plays it): heard once", amp(o.ch[0], 700)); }
        o = run(from, true, false, false, 40, false); ok(fabs(amp(o.ch[0], 700) - 0.2) < 0.01 && rms(o.ch[3]) > 0.02, "no piece at all: heard once, and felt", amp(o.ch[0], 700));
    }
    printf("-- Audio Link: it plays into the room by itself, AVA only adds the feeling\n");
    { Out o = run(Link, true, false, false, 40); ok(amp(o.ch[0], 700) < 0.002, "with a piece: AVA does not play it a second time", amp(o.ch[0], 700)); ok(rms(o.ch[3]) > rms(base.ch[3]) + 0.05, "with a piece: felt", rms(o.ch[3]));
      o = run(Link, true, false, true, 40); ok(fabs(amp(o.ch[0], 700) - 0.2) < 0.01, "AVA has the music (that app is silenced): heard once from AVA", amp(o.ch[0], 700));
      o = run(Link, true, false, false, 40, false); ok(amp(o.ch[0], 700) < 0.002 && rms(o.ch[3]) > 0.02, "no piece: felt, not played twice", rms(o.ch[3]));
      Out c = run(None, false, true, false, 40); o = run(Link, true, true, true, 40); ok(fabs(amp(o.ch[0], 700) - 0.2) < 0.01, "a song and a piece, AVA has the music: heard once", amp(o.ch[0], 700)); }
    printf("-- the tuner, with a piece on the belly and a player\n"); for (float hz : {25.f, 40.f, 66.f}) { Out o = run(Cable, false, false, false, hz); double best = 0, at = 0; std::vector<float>& f = o.ch[6]; for (double h = 12; h < 80; h += 0.5) { const double a = amp(f, h); if (a > best) { best = a; at = h; } } printf("   feet tuned to %.0f: strongest at %.1f Hz (level %.4f)\n", hz, at, best); }
    printf("-- which inputs\n"); auto pick = [](int l, int r, std::vector<float> lv) { auto u = std::make_unique<InputUnit>(); StereoRing ring; ring.init(480000); u->ring_ = &ring; u->chanL = l; u->chanR = r; std::vector<float> x(480 * 10); for (int b = 0; b < 500; b++) { for (int i = 0; i < 480; i++) for (int c = 0; c < 10; c++) x[i * 10 + c] = c < (int)lv.size() ? lv[c] * (float)sin(0.05 * (b * 480 + i)) : 0; u->processBlock(x.data(), 10, 480); } return u->chanL * 10 + u->chanR; };
    ok(pick(3, 3, {0.3f, 0.2f}) == 1, "set to 4, James on 1+2: goes to 1+2 as a pair", pick(3, 3, {0.3f, 0.2f})); ok(pick(0, 1, {0, 0, 0, 0.5f}) == 1, "set to 1+2, James quiet, a guitar on 4: stays on 1+2", pick(0, 1, {0, 0, 0, 0.5f})); ok(pick(0, 0, {0, 0, 0, 0.5f}) == 33, "one cable alone on 4: goes there, as before", pick(0, 0, {0, 0, 0, 0.5f}));
    printf(bad ? "%d FAILED\n" : "ALL PASS\n", bad); return bad;
}
