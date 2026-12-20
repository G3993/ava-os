// See ava_a2a.h. Wraps hello_a2a::HelloA2aProcessor (examples/hello_a2a in the
// Magenta RealTime tree), which owns the model, the streaming encoder and the
// inference thread; this file only loads it the way Google's app does and
// passes sound in and out of its rings.
#include "ava_a2a.h"
#include "HelloA2aProcessor.h"
#include "magenta_paths.h"
#include "magentart/mlx_engine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

using hello_a2a::HelloA2aProcessor;

struct AvaA2a {
    HelloA2aProcessor proc;
    bool loaded = false;
    // the processor keeps its own style encoder to itself: this one turns AVA's
    // styles (points in the style space) into the tokens the model is given
    std::unique_ptr<magentart::core::MLXEngine> styles;
    std::mutex stylesMx;
};

// the export's own description of itself (safetensors header: 8-byte length, JSON)
static void applyModelMetadata(const std::string& modelDir, HelloA2aProcessor::Config& config) {
    std::string mlxfn = magentart::paths::find_mlxfn_in_dir(modelDir);
    if (mlxfn.empty()) return;
    std::string statePath = mlxfn.substr(0, mlxfn.size() - std::strlen(".mlxfn")) + "_state.safetensors";
    FILE* f = std::fopen(statePath.c_str(), "rb");
    if (!f) return;
    uint64_t headerLen = 0;
    NSDictionary* meta = nil;
    if (std::fread(&headerLen, sizeof headerLen, 1, f) == 1 && headerLen > 0 && headerLen < (64u << 20)) {
        std::vector<char> header(headerLen);
        if (std::fread(header.data(), 1, headerLen, f) == headerLen) {
            NSData* data = [NSData dataWithBytes:header.data() length:headerLen];
            NSDictionary* json = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
            id m = [json isKindOfClass:[NSDictionary class]] ? json[@"__metadata__"] : nil;
            if ([m isKindOfClass:[NSDictionary class]]) meta = m;
        }
    }
    std::fclose(f);
    NSString* negs = meta[@"signature_num_negative_inputs"];
    NSString* scales = meta[@"signature_num_float_scales"];
    if (!negs || !scales) return;
    config.has_cfg = negs.intValue > 0;
    config.distilled = negs.intValue == 0 && scales.intValue > 0;
    config.dad_alpha = [meta[@"signature_has_dad_alpha"] isEqualToString:@"true"];
    config.role_conditioning = [meta[@"signature_cond_size"] intValue] > 20;
}

AvaA2a* ava_a2a_create(void) { return new AvaA2a(); }
void ava_a2a_destroy(AvaA2a* a) {
    if (!a) return;
    a->proc.stop();
    delete a;
}
int ava_a2a_load(AvaA2a* a, const char* resources_dir, const char* model_dir, char* err, int err_len) {
    @autoreleasepool {
        HelloA2aProcessor::Config c;
        c.model_dir = model_dir;
        c.resources_dir = resources_dir;
        c.audio_encoder_path = c.resources_dir + "/spectrostream/spectrostream_encoder_step.mlxfn";
        applyModelMetadata(c.model_dir, c);
        std::string why;
        try { why = a->proc.init(c); }
        catch (const std::exception& e) { why = e.what(); }
        if (!why.empty()) {
            if (err && err_len > 0) snprintf(err, (size_t)err_len, "%s", why.c_str());
            return -1;
        }
        a->proc.ring_L().reset(); a->proc.ring_R().reset();
        a->proc.ring_mic_L().reset(); a->proc.ring_mic_R().reset();
        a->proc.force_silence().store(false);
        a->proc.start_and_prime();          // returns paused, with its output cushion filled
        a->styles = std::make_unique<magentart::core::MLXEngine>();
        a->styles->set_use_musiccoca_mapper(true);          // as AVA's stored styles were made
        if (!a->styles->init_assets(c.resources_dir.c_str(), "musiccoca")) a->styles.reset();
        a->loaded = true;
        return 0;
    }
}
void ava_a2a_play(AvaA2a* a, int on) { if (a->loaded) a->proc.paused().store(!on); }
int ava_a2a_set_style(AvaA2a* a, const float* e) {
    if (!a->loaded || !a->styles || !e) return -1;
    std::vector<int> tokens;
    {
        std::lock_guard<std::mutex> lk(a->stylesMx);
        if (!a->styles->quantize_musiccoca_embedding(e, tokens) || tokens.empty()) return -1;
    }
    a->proc.set_style_tokens(tokens);
    return 0;
}
int ava_a2a_embed_text(AvaA2a* a, const char* text, float* e) {
    if (!a->loaded || !a->styles || !text || !text[0] || !e) return -1;
    std::lock_guard<std::mutex> lk(a->stylesMx);
    a->styles->set_text_prompt(text);
    for (int i = 0; i < 400; i++) {                      // the encoder works on its own thread
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const int st = a->styles->get_text_encoder_status();
        if (st == 3) return -1;
        if (st == 2) {
            const std::vector<int> t = a->styles->get_musiccoca_tokens();
            if (t.empty() || t[0] < 0) return -1;
            return a->styles->dequantize_musiccoca_tokens(t.data(), t.size(), e) ? 0 : -1;
        }
    }
    return -1;
}
void ava_a2a_reset(AvaA2a* a) {
    if (!a->loaded) return;
    const bool was = a->proc.paused().load();
    a->proc.stop();
    a->proc.ring_L().reset(); a->proc.ring_R().reset();
    a->proc.ring_mic_L().reset(); a->proc.ring_mic_R().reset();
    a->proc.start_and_prime();
    a->proc.paused().store(was);
}
void ava_a2a_write(AvaA2a* a, const float* L, const float* R, int n) {
    if (!a->loaded || a->proc.paused().load()) return;
    a->proc.ring_mic_L().write(L, (size_t)n);
    a->proc.ring_mic_R().write(R, (size_t)n);
}
int ava_a2a_read(AvaA2a* a, float* L, float* R, int n) {
    bool ok = a->loaded && !a->proc.paused().load();
    if (ok) {
        bool l = a->proc.ring_L().read(L, (size_t)n), r = a->proc.ring_R().read(R, (size_t)n);
        ok = l && r;
    }
    if (!ok) { std::memset(L, 0, sizeof(float) * (size_t)n); std::memset(R, 0, sizeof(float) * (size_t)n); }
    return ok ? 1 : 0;
}
void ava_a2a_set_prompt(AvaA2a* a, const char* text) { if (a->loaded) a->proc.set_text_prompt(text ? text : ""); }
void ava_a2a_set_role(AvaA2a* a, int role) { a->proc.target_role().store(role < -1 || role > 6 ? 6 : role); }
void ava_a2a_set_param(AvaA2a* a, int id, float v) {
    switch (id) {
        case AVA_A2A_TEMPERATURE: a->proc.temperature().store(v); break;
        case AVA_A2A_TOPK: a->proc.top_k().store((int)v); break;
        case AVA_A2A_CFG_STYLE: a->proc.cfg_musiccoca().store(v); break;
        case AVA_A2A_CFG_AUDIO: a->proc.cfg_audio().store(v); break;
        case AVA_A2A_CFG_ROLE: a->proc.cfg_role().store(v); break;
        case AVA_A2A_INPUT_GAIN_DB: a->proc.input_gain_db().store(v); break;
        case AVA_A2A_LIVE_STYLE: a->proc.live_input_style().store(v); break;
        case AVA_A2A_OFFSET_FRAMES: a->proc.io_offset_frames().store(v); break;
    }
}
void ava_a2a_metrics(AvaA2a* a, float* frame_ms, float* in_ms, float* out_ms, int* resyncs) {
    const auto& m = a->proc.metrics();
    if (frame_ms) *frame_ms = m.frame_ms.load();
    if (in_ms) *in_ms = m.mic_backlog_ms.load();
    if (out_ms) *out_ms = m.out_queue_ms.load();
    if (resyncs) *resyncs = m.resync_events.load();
}
