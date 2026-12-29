// Orbits through the whole mixer: heard on the music pair, felt on its zone's channel, in every state the app can be in.
// c++ -std=c++17 -O2 -Isrc tests/orbit_mix_test.cpp src/audio_mix.cpp src/engine.cpp src/analysis.cpp src/stem_player.cpp src/audio_in_common.cpp src/jam_net.mm -framework Accelerate -framework Foundation
#include "audio_out.h"
#include "orbit_synth.h"
#include <cstdio>
#include <memory>
bool OutputUnit::start(unsigned, Engine* e, StereoRing* r) { engine_ = e; ring_ = r; return true; } void OutputUnit::stop() {}
static long gT = 0; static bool piece(void*, float* L, float* R, int n) { for (int i = 0; i < n; i++) L[i] = R[i] = 0.05f * (float)sin(6.283185307 * 300 * (gT + i) / 48000); return true; }
static int bad = 0;
static void run(const char* w, int zone, bool gen, bool take, int mode, bool choke) {
    double rms[2][8] = {{0}}, pk = 0;
    for (int turn = 0; turn < 3; turn++) {      // the first turn only settles what the mixer keeps from run to run
        const int with = turn == 2; for (double& r : rms[with]) r = 0;
        auto E = std::make_unique<Engine>(); E->init(); auto U = std::make_unique<OutputUnit>(); auto O = std::make_unique<OrbitSynth>(); StereoRing tap; tap.init(48000); auto& P = E->params;
        P.engineMode = mode; P.musicChanL = 0; P.surrChanL = -1; P.masterVolume = 1; P.vibOn = 1; P.takeOver = take; P.fxChoke = choke; for (int z = 0; z < 5; z++) { P.zoneChan[z] = 2 + z; P.zoneChan2[z] = -1; P.zoneTrim[z] = 1; }
        U->orbits = O.get(); U->tapMutesSource = take; if (gen) U->genRead = piece; U->start(0, E.get(), &tap); const int n = 256; std::vector<float> d(n * 8); gT = 0; long c = 0;
        static OrbitSynth::Sample s; if (s.x.empty()) for (int i = 0; i < 24000; i++) s.x.push_back(0.8f * (float)sin(i * 0.06) * (float)exp(-i / 9000.0));
        if (with) { O->bank[0] = &s; O->bpm = 120; O->g[zone][0].vel = 1; O->p[0].ring = zone; O->p[0].beats = 0.5f; O->p[0].put = 0.5f; O->p[0].on = true; O->run = true; }
        for (int b = 0; b < 48000 * 2 / n; b++, gT += n) { renderOutputBlock(U.get(), E.get(), d.data(), n, 8, 640); for (int i = 0; i < n * 8; i++) { if (!std::isfinite(d[i])) pk = 99; pk = std::max(pk, (double)std::fabs(d[i])); if (b > 20) rms[with][i % 8] += d[i] * d[i]; } c += b > 20 ? n : 0; }
        for (double& r : rms[with]) r = std::sqrt(r / c);
    }
    bool ok = pk < 0.981 && rms[1][0] > rms[0][0] + 0.005; for (int z = 0; z < 5; z++) { const double g = rms[1][2 + z] - rms[0][2 + z]; ok = ok && (z == zone && !choke ? g > 0.03 : std::fabs(g) < 0.01); }
    printf("%s  %-46s heard +%.3f  felt +%.3f  peak %.2f\n", ok ? "PASS" : "FAIL", w, rms[1][0] - rms[0][0], rms[1][2 + zone] - rms[0][2 + zone], pk); bad += !ok;
}
int main() {
    for (int z = 0; z < 5; z++) run("nothing else playing", z, false, false, 4, false);
    run("AVA plays the Mac's music", 2, false, true, 4, false); run("a Create piece playing", 2, true, false, 4, false); run("mono engine", 4, false, false, 2, false); run("choke: heard, bed still", 2, false, false, 4, true);
    printf(bad ? "%d FAILED\n" : "all good\n", bad); return bad;
}
