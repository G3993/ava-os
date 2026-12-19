// AVA OS <-> Magenta RealTime 2 bridge. A plain C surface over
// magentart::core::RealtimeRunner, built as libava_magenta.dylib and loaded by
// AVA OS at run time (src/magenta_src.h), so the app itself links none of
// MLX / TFLite and still builds for Windows and Intel.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct AvaMrt AvaMrt;

enum { AVA_MRT_SLOTS = 6, AVA_MRT_EMB = 768 };
enum {                       // ava_mrt_set_param ids
    AVA_MRT_TEMPERATURE = 0, // 0.5 .. 2     how adventurous
    AVA_MRT_TOPK = 1,        // 1 .. 200
    AVA_MRT_CFG_STYLE = 2,   // 0 .. 8       how hard it follows the prompts
    AVA_MRT_CFG_NOTES = 3,   // 0 .. 8       how hard it follows held notes
    AVA_MRT_VOLUME_DB = 4,
    AVA_MRT_MIDI_GATE = 5,   // 1 = silent unless a note is held
    AVA_MRT_DRUMLESS = 6,
    AVA_MRT_BUFFER = 7       // output ring, samples (latency against safety)
};

AvaMrt* ava_mrt_create(void);
void ava_mrt_destroy(AvaMrt*);
// Blocking (seconds): call off the UI thread. encoder may be null (no prefill).
// Returns 0, or <0: -1 assets, -2 model, -3 prefill encoder.
int ava_mrt_load(AvaMrt*, const char* resources_dir, const char* mlxfn_path, const char* spectrostream_encoder_mlxfn);
void ava_mrt_start(AvaMrt*);
void ava_mrt_stop(AvaMrt*);
// audio thread: n stereo samples at 48 kHz, from a reserve the bridge keeps
// ahead of the model (about a quarter second). If the reserve runs out the sound
// fades out, waits until it is refilled and fades back in: no clicks, no stutter.
// Returns 0 while it is silent for that reason.
int ava_mrt_read(AvaMrt*, float* L, float* R, int n);
// up to 6 slots. A slot holding an audio embedding ignores its text.
void ava_mrt_set_prompts(AvaMrt*, const char* const* texts, const float* weights, int n);
void ava_mrt_set_weights(AvaMrt*, const float* weights, int n);
// 768 floats = the style of a recording; null clears the slot back to text.
void ava_mrt_set_embedding(AvaMrt*, int slot, const float* emb);
// Blocking: play up to 28 s of 48 kHz interleaved stereo into the model so it
// continues from that recording. The model cannot play while it listens, so if
// the music is being heard the bridge first banks enough of it ahead to cover the
// listening (see ava_mrt_bank), then splices the continuation on with a short
// fade. Returns 1 on success.
int ava_mrt_prefill(AvaMrt*, const float* interleaved, int frames);
// The style of a piece of music, from the sound itself: up to 10 s of 16 kHz
// mono in, 768 floats out (the same thing ava_mrt_set_embedding takes). Takes a
// moment: call it off the UI and audio threads. Works while the model plays.
// Returns 1 on success.
int ava_mrt_embed_audio(AvaMrt*, const float* mono16k, int count, float* out768);
void ava_mrt_note(AvaMrt*, int note, int on);
void ava_mrt_all_notes_off(AvaMrt*);
void ava_mrt_set_param(AvaMrt*, int id, float v);
void ava_mrt_reset(AvaMrt*);          // click-free restart of the musical context
// Start growing the reserve to `seconds` ahead (0 = back to normal). Call it
// early when a listen is coming (while a stream downloads) so the wait is not
// spent twice. ava_mrt_buffered: seconds of sound in the reserve now.
void ava_mrt_bank(AvaMrt*, float seconds);
float ava_mrt_buffered(AvaMrt*);
// frame_ms: time the model takes per 40 ms frame · dropped: times the sound
// ran out and went silent while it was being heard ·
// enc: 0 idle 1 encoding prompts 2 ready 3 error
void ava_mrt_metrics(AvaMrt*, float* frame_ms, int* dropped, int* enc);

#ifdef __cplusplus
}
#endif
