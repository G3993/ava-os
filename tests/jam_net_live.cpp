// the real network path in real time: AVA_JAM_IF=lo0 jnl <seconds>, with tools/fake_james sending to 127.0.0.1
// c++ -std=c++17 -O2 -Isrc tests/jam_net_live.cpp src/jam_net.mm -framework Foundation -o /tmp/jnl
#include "jam_net.h"
#include <pthread.h>
#include <cstdio>
#include <cstdlib>
int main(int c, char** v) {
    static JamNet j; j.start(); const double sec = c > 1 ? atof(v[1]) : 20; pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    float L[256], R[256], pl = 0; double step = 0, lo = 9, hi = 0, dmin = 1e9, dmax = 0, first = -1, last = 0; const auto t0 = std::chrono::steady_clock::now(); long k = 0; float amp = 0;
    for (; k * 256 / 48000.0 < sec; k++) {
        const double t = k * 256 / 48000.0; std::this_thread::sleep_until(t0 + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(t))); j.read(L, R, 256);
        for (int i = 0; i < 256; i++) { step = std::max(step, (double)fabsf(L[i] - pl)); pl = L[i]; const double e = std::hypot(L[i], R[i]); if (e > 0.01) { if (first < 0) first = t; last = t; } if (first >= 0 && t > first + 2 && j.connected()) { lo = std::min(lo, e); hi = std::max(hi, e); } }
        if (first >= 0 && t > first + 10 && j.connected()) { dmin = std::min(dmin, (double)j.fillMs.load()); dmax = std::max(dmax, (double)j.fillMs.load()); }
        if (k % 5625 == 5624) { printf("%4.0f s  packets %ld lost %ld late %ld gaps %ld bad %ld  held %.1f ms  clocks %+.0f ppm  level %.2f  %s\n", t, j.packets.load(), j.lost.load(), j.late.load(), j.gaps.load(), j.bad.load(), j.fillMs.load(), j.ppm.load(), j.level.load(), j.connected() ? "connected" : "not connected"); fflush(stdout); }
    }
    printf("END gaps %ld, level %.3f to %.3f, held %.1f to %.1f ms, steepest step %.4f (tone's own %.4f), sound from %.1f to %.1f s\n", j.gaps.load(), lo, hi, dmin, dmax, step, hi * 2 * 3.14159 * 440 / 48000, first, last); j.stop();
}
