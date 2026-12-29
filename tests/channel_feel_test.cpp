// c++ -std=c++17 -O2 -Isrc tests/channel_feel_test.cpp src/engine.cpp src/analysis.cpp -framework Accelerate  — one instrument, one channel, through the real engine
#include "engine.h"
#include "channel_feel.h"
#include <cstdio>
#include <vector>
int main() {
    static Engine e; e.init(); static ChannelFeel f; e.params.engineMode.store(4); for (auto& z : e.params.zoneLevel) z.store(0.7f);
    for (int k = 0; k < 5; k++) { f.src[k] = 1; f.amount[k] = 0.5f; f.zone[k] = 4 - k; f.root[k] = 40; }      // reversed: instrument 0 on FEET
    f.on = true; const int n = 256; std::vector<float> L(n), R(n), z0(n, 0.0f), o[5]; float* out[5]; for (int z = 0; z < 5; z++) { o[z].resize(n); out[z] = o[z].data(); }
    double rms[5][5] = {{0}}; float peak = 0, own = 0; long t = 0; bool ok = true;
    for (int part = -1; part < 6; part++) for (int b = 0; b < 48000 * 3 / n; b++) {      // each instrument alone for three seconds; the last part: the engine's own zones
        for (int i = 0; i < n; i++, t++) L[i] = R[i] = part < 0 ? 0 : 0.2f * std::sin(6.2831853f * 440 * t / 48000.0f) * (0.6f + 0.4f * std::sin(6.2831853f * 2 * t / 48000.0f));
        for (int k = 0; k < 5; k++) f.recorded(k, k == part ? L.data() : z0.data(), k == part ? R.data() : z0.data(), n); if (part >= 0 && b == 0) f.note(part, 60 + part);
        const float* zo[5]; const bool fed = f.finish(zo, n, e.lookaheadSamples()); e.zoneFeed = fed && part < 5 ? zo : nullptr; e.process(L.data(), R.data(), out, n); e.zoneFeed = nullptr;
        for (int z = 0; z < 5; z++) for (int i = 0; i < n; i++) { if (!std::isfinite(o[z][i])) ok = false; if (part == 5) own = std::max(own, std::fabs(o[z][i])); else { peak = std::max(peak, std::fabs(o[z][i])); if (part >= 0 && b > 48000 * 3 / n / 2) rms[part][z] += o[z][i] * o[z][i]; } }
    }
    for (int k = 0; k < 5; k++) { double all = 1e-12; for (double v : rms[k]) all += v; const double mine = rms[k][4 - k] / all; printf("instrument %d: %.1f%% in its channel, rms %.3f\n", k, 100 * mine, std::sqrt(rms[k][4 - k] / 72000)); ok = ok && mine > 0.95; }
    printf("peak %.2f (the engine's own zones %.2f)\n%s\n", peak, own, ok && peak <= 1 ? "ALL PASS" : "FAILED"); return !(ok && peak <= 1);
}
