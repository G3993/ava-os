// AVA OS <-> Magenta RealTime 3 bridge (audio-to-audio). mrt3 listens to music
// and plays along with it in a chosen role, one 40 ms frame out per 40 ms in.
// A plain C surface over Google's hello_a2a processor, built as
// libava_a2a.dylib inside the Magenta RealTime tree (see CMakeLists.txt) and
// loaded by AVA OS at run time (src/a2a_src.h).
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct AvaA2a AvaA2a;

enum {                        // ava_a2a_set_role: what it plays
    AVA_A2A_ROLE_AUTO = -1,   // the model decides
    AVA_A2A_ROLE_BASS = 0, AVA_A2A_ROLE_DRUMS = 1, AVA_A2A_ROLE_OTHER = 2,
    AVA_A2A_ROLE_BASS_DRUMS = 3, AVA_A2A_ROLE_BASS_OTHER = 4, AVA_A2A_ROLE_DRUMS_OTHER = 5,
    AVA_A2A_ROLE_ALL = 6
};
enum {                        // ava_a2a_set_param ids
    AVA_A2A_TEMPERATURE = 0,  // 0.5 .. 2
    AVA_A2A_TOPK = 1,         // 1 .. 200
    AVA_A2A_CFG_STYLE = 2,    // how hard it follows the description (1.4)
    AVA_A2A_CFG_AUDIO = 3,    // how hard it follows what it hears (0.6)
    AVA_A2A_CFG_ROLE = 4,     // how hard it keeps to its role (3.6)
    AVA_A2A_INPUT_GAIN_DB = 5,
    AVA_A2A_LIVE_STYLE = 6,   // 0 .. 1: how much the heard music's own style replaces the description
    AVA_A2A_OFFSET_FRAMES = 7 // 0 .. 5 frames of 40 ms: how early its sound is let out, to land in time (1.5)
};

AvaA2a* ava_a2a_create(void);
void ava_a2a_destroy(AvaA2a*);
// Blocking (seconds): call off the UI thread. model_dir holds <name>.mlxfn and
// <name>_state.safetensors. Returns 0, or -1 with the reason in err.
int ava_a2a_load(AvaA2a*, const char* resources_dir, const char* model_dir, char* err, int err_len);
void ava_a2a_play(AvaA2a*, int on);
// audio thread, 48 kHz: what it listens to, and what it plays. Call both every
// block while playing; read returns 0 (and silence) when it has nothing ready.
void ava_a2a_write(AvaA2a*, const float* L, const float* R, int n);
int ava_a2a_read(AvaA2a*, float* L, float* R, int n);
void ava_a2a_set_prompt(AvaA2a*, const char* text);
void ava_a2a_set_role(AvaA2a*, int role);
// A style as a point in the model's own style space (768 floats, any length):
// what AVA's sound grid and articulations produce. Not for the audio thread
// (tens of ms). Returns 0, or -1 when the quantizer is not there.
int ava_a2a_set_style(AvaA2a*, const float* embedding);
// A description as that point (768 floats out), so it can be blended with
// others. Blocking, up to a few seconds the first time. Returns 0 or -1.
int ava_a2a_embed_text(AvaA2a*, const char* text, float* embedding);
// Start over: it forgets what it has played and heard. Blocking (its cushion
// is filled again); it comes back playing or paused as it was.
void ava_a2a_reset(AvaA2a*);
void ava_a2a_set_param(AvaA2a*, int id, float v);
// frame_ms: time per 40 ms frame · in_ms / out_ms: sound waiting on each side ·
// resyncs: times it fell behind and jumped
void ava_a2a_metrics(AvaA2a*, float* frame_ms, float* in_ms, float* out_ms, int* resyncs);

#ifdef __cplusplus
}
#endif
