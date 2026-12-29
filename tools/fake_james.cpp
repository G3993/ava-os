// A stand-in for James's Mac: sends a test tone the way his sender does.
// c++ -std=c++17 -O2 tools/fake_james.cpp -o /tmp/fake_james && /tmp/fake_james 127.0.0.1 [seconds 60] [clock ppm 0] [lost % 0] [late % 0] [level 0.3]
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <pthread.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
int main(int c, char** v) {
    if (c < 2) { printf("fake_james <ip> [seconds] [ppm] [lost %%] [late %%] [level]\n"); return 1; }
    auto A = [&](int i, double d) { return c > i ? atof(v[i]) : d; }; const double sec = A(2, 60), ppm = A(3, 0), lost = A(4, 0), late = A(5, 0), amp = A(6, 0.3);
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    const int s = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in to{}; to.sin_family = AF_INET; to.sin_port = htons(47800); inet_pton(AF_INET, v[1], &to.sin_addr);
    const auto t0 = std::chrono::steady_clock::now(); const double per = 120 / (48000 * (1 + ppm * 1e-6)); unsigned char held[984]; long heldAt = -1, fail = 0;
    for (long k = 0; k * per < sec; k++) {
        std::this_thread::sleep_until(t0 + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(k * per)));
        unsigned char b[984]; memcpy(b, "AVAL", 4); uint16_t ver = 1, ch = 2; uint32_t r = 48000, seq = (uint32_t)k; uint64_t pos = 120ull * k; memcpy(b + 4, &ver, 2); memcpy(b + 6, &ch, 2); memcpy(b + 8, &r, 4); memcpy(b + 12, &seq, 4); memcpy(b + 16, &pos, 8);
        float x[240]; for (int i = 0; i < 120; i++) { const double t = (pos + i) / 48000.0, e = amp * std::fmin(1.0, t * 4); x[2 * i] = (float)(e * std::sin(6.283185307 * 440 * t)); x[2 * i + 1] = (float)(e * std::cos(6.283185307 * 440 * t)); } memcpy(b + 24, x, 960);
        const double u = rand() * 100.0 / RAND_MAX; if (u < lost) continue;
        if (u < lost + late && heldAt < 0) { memcpy(held, b, 984); heldAt = k; continue; }
        if (sendto(s, b, 984, 0, (sockaddr*)&to, sizeof to) < 0) fail++;
        if (heldAt >= 0 && k - heldAt > 20) { sendto(s, held, 984, 0, (sockaddr*)&to, sizeof to); heldAt = -1; }      // 50 ms late
        if (k % 4000 == 0) { printf("%.0f s, %ld packets, %ld not sent\n", k * per, k, fail); fflush(stdout); }
    }
}
