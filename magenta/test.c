// ava_magenta_test <magenta home> <preset dir> <preset id> <seconds> <out.f32>
// Loads the model, plays a preset's passage in, then renders in real time.
#include "ava_magenta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static float* slurp(const char* path, long* nFloats) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    float* b = (float*)malloc(sz);
    fread(b, 1, sz, f); fclose(f);
    *nFloats = sz / 4;
    return b;
}

int main(int argc, char** argv) {
    if (argc < 6) { fprintf(stderr, "usage\n"); return 2; }
    char res[1024], mdl[1024], enc[1024], p[1024];
    snprintf(res, sizeof res, "%s/resources", argv[1]);
    snprintf(mdl, sizeof mdl, "%s/models/mrt2_base/mrt2_base.mlxfn", argv[1]);
    snprintf(enc, sizeof enc, "%s/resources/spectrostream/spectrostream_encoder.mlxfn", argv[1]);
    AvaMrt* m = ava_mrt_create();
    int rc = ava_mrt_load(m, res, mdl, enc);
    printf("load: %d\n", rc);
    if (rc < 0 && rc != -3) return 1;
    long n = 0;
    snprintf(p, sizeof p, "%s/%s.emb", argv[2], argv[3]);
    float* emb = slurp(p, &n);
    printf("embedding: %ld floats\n", n);
    if (emb && n == AVA_MRT_EMB) ava_mrt_set_embedding(m, 0, emb);
    const char* texts[AVA_MRT_SLOTS] = {"", "deep sub bass drone", "", "", "", ""};
    float w[AVA_MRT_SLOTS] = {1, 0, 0, 0, 0, 0};
    if (!emb) { w[0] = 0; w[1] = 1; }
    ava_mrt_set_prompts(m, texts, w, AVA_MRT_SLOTS);
    for (int i = 0; i < 100; i++) { int e; ava_mrt_metrics(m, 0, 0, &e); if (e == 2 || e == 3) { printf("prompts: %d after %d ms\n", e, i * 100); break; } usleep(100000); }
    snprintf(p, sizeof p, "%s/%s.prefill.f32", argv[2], argv[3]);
    float* pre = slurp(p, &n);
    if (pre) printf("prefill (%ld frames): %d\n", n / 2, ava_mrt_prefill(m, pre, (int)(n / 2)));
    ava_mrt_start(m);
    int secs = atoi(argv[4]), blocks = secs * 48000 / 480, bad = 0;
    FILE* out = fopen(argv[5], "wb");
    float L[480], R[480], il[960];
    usleep(400000);
    for (int b = 0; b < blocks; b++) {
        if (!ava_mrt_read(m, L, R, 480)) bad++;
        for (int i = 0; i < 480; i++) { il[2 * i] = L[i]; il[2 * i + 1] = R[i]; }
        fwrite(il, 4, 960, out);
        usleep(10000);
    }
    fclose(out);
    float ms; int dr, e;
    ava_mrt_metrics(m, &ms, &dr, &e);
    printf("rendered %d s · short reads %d · frame %.1f ms (budget 40) · dropped %d\n", secs, bad, ms, dr);
    ava_mrt_stop(m);
    ava_mrt_destroy(m);
    return 0;
}
