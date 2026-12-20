// File in, file out, paced like the sound card would: plays a 48 kHz stereo
// float32 raw file to mrt3 and writes what it plays along (same format).
//   ava_a2a_test <magenta home> <in.f32> <out.f32> [role -1..6] [description]
#include "ava_a2a.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s <magenta home> <in.f32> <out.f32> [role] [description]\n", argv[0]); return 2; }
    char res[1024], mdl[1024], err[512] = "";
    snprintf(res, sizeof res, "%s/resources", argv[1]);
    snprintf(mdl, sizeof mdl, "%s/models/mrt3_base", argv[1]);
    FILE* fi = fopen(argv[2], "rb"); FILE* fo = fopen(argv[3], "wb");
    if (!fi || !fo) { fprintf(stderr, "cannot open files\n"); return 2; }
    AvaA2a* a = ava_a2a_create();
    double t0 = now();
    if (ava_a2a_load(a, res, mdl, err, sizeof err) != 0) { fprintf(stderr, "load failed: %s\n", err); return 1; }
    printf("loaded in %.1f s\n", now() - t0);
    ava_a2a_set_role(a, argc > 4 ? atoi(argv[4]) : 0);
    ava_a2a_set_prompt(a, argc > 5 ? argv[5] : "warm deep bass");
    ava_a2a_play(a, 1);
    enum { N = 512 };
    float in[N * 2], L[N], R[N], oL[N], oR[N], io[N * 2];
    long blocks = 0, got = 0; double sumIn = 0, sumOut = 0, worst = 0, fsum = 0; long fn = 0;
    double start = now();
    for (;;) {
        size_t n = fread(in, sizeof(float) * 2, N, fi);
        if (n < N) break;
        for (int i = 0; i < N; i++) { L[i] = in[2 * i]; R[i] = in[2 * i + 1]; sumIn += L[i] * L[i]; }
        ava_a2a_write(a, L, R, N);
        got += ava_a2a_read(a, oL, oR, N);
        for (int i = 0; i < N; i++) { io[2 * i] = oL[i]; io[2 * i + 1] = oR[i]; sumOut += oL[i] * oL[i]; }
        fwrite(io, sizeof(float) * 2, N, fo);
        blocks++;
        if (blocks % 94 == 0) { float fm, im, om; int rs; ava_a2a_metrics(a, &fm, &im, &om, &rs); if (fm > worst) worst = fm; fsum += fm; fn++;
            if (blocks % 470 == 0) printf("  %5.1f s  frame %.1f ms  in %.0f ms  out %.0f ms  resyncs %d\n", blocks * N / 48000.0, fm, im, om, rs); }
        double due = start + blocks * (double)N / 48000.0, d = due - now();   // real time, like a sound card
        if (d > 0) usleep((useconds_t)(d * 1e6));
    }
    float fm, im, om; int rs; ava_a2a_metrics(a, &fm, &im, &om, &rs);
    printf("blocks %ld, with sound ready %ld (%.0f%%), resyncs %d\n", blocks, got, 100.0 * got / (blocks ? blocks : 1), rs);
    printf("frame time: mean %.1f ms, worst seen %.1f ms (real time needs under 40)\n", fn ? fsum / fn : 0, worst);
    printf("level in %.1f dBFS, out %.1f dBFS\n", 10 * log10(sumIn / (blocks * N) + 1e-12), 10 * log10(sumOut / (blocks * N) + 1e-12));
    ava_a2a_destroy(a);
    fclose(fi); fclose(fo);
    return 0;
}
