#include "a2a_stream.h"

#if defined(__APPLE__) && defined(__arm64__)
#include "../magenta/ava_a2a.h"
#include <algorithm>
#include <cmath>
#include <dlfcn.h>
#include <nlohmann/json.hpp>

namespace {
struct Api {
    AvaA2a* (*create)();
    void (*destroy)(AvaA2a*);
    int (*load)(AvaA2a*, const char*, const char*, char*, int);
    void (*play)(AvaA2a*, int);
    void (*write)(AvaA2a*, const float*, const float*, int);
    int (*read)(AvaA2a*, float*, float*, int);
    void (*set_role)(AvaA2a*, int);
    void (*set_param)(AvaA2a*, int, float);
    void (*metrics)(AvaA2a*, float*, float*, float*, int*);
    int (*set_style)(AvaA2a*, const float*);
    int (*embed_text)(AvaA2a*, const char*, float*);
    void (*reset)(AvaA2a*);
} api;
constexpr int kEmb = 768;
AvaA2a* H(void* h) { return static_cast<AvaA2a*>(h); }
}

bool A2aStream::open(const std::string& library, const std::string& home, std::string& error) {
    close();
    lib_ = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib_) { error = "could not open the MRT3 library"; return false; }
    bool all = true;
    auto sym = [&](const char* name) { void* p = dlsym(lib_, name); if (!p) all = false; return p; };
#define AVA_SYM(field, name) api.field = reinterpret_cast<decltype(api.field)>(sym(name))
    AVA_SYM(create, "ava_a2a_create"); AVA_SYM(destroy, "ava_a2a_destroy"); AVA_SYM(load, "ava_a2a_load");
    AVA_SYM(play, "ava_a2a_play"); AVA_SYM(write, "ava_a2a_write"); AVA_SYM(read, "ava_a2a_read");
    AVA_SYM(set_role, "ava_a2a_set_role"); AVA_SYM(set_param, "ava_a2a_set_param"); AVA_SYM(metrics, "ava_a2a_metrics");
    AVA_SYM(set_style, "ava_a2a_set_style"); AVA_SYM(embed_text, "ava_a2a_embed_text"); AVA_SYM(reset, "ava_a2a_reset");
#undef AVA_SYM
    if (!all) { error = "the MRT3 library is an older one: build it again"; return false; }
    h_ = api.create();
    char why[512] = "";
    const std::string res = home + "/resources", mdl = home + "/models/mrt3_base";
    if (api.load(H(h_), res.c_str(), mdl.c_str(), why, sizeof why) != 0) {
        error = why[0] ? why : "could not load mrt3_base";
        api.destroy(H(h_)); h_ = nullptr;
        return false;
    }
    frameMs = ahead = 0; dropped = 0; failed = false;
    exiting_ = false; wantReset_ = false;
    worker_ = std::thread(&A2aStream::run, this);
    return true;
}

void A2aStream::close() {
    stop();
    { std::lock_guard<std::mutex> lk(mx_); exiting_ = true; }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    if (h_) { api.destroy(H(h_)); h_ = nullptr; }
    // the library stays open: its threads and Metal state do not survive a dlclose
}

void A2aStream::start() {
    if (!h_) return;
    int rs = 0; api.metrics(H(h_), nullptr, nullptr, nullptr, &rs);
    resyncs0_ = rs; gaps_ = 0; dropped = 0;
    primed_ = false;
    api.play(H(h_), 1);
    playing_ = true;
}
void A2aStream::stop() {
    playing_ = false;
    if (h_) api.play(H(h_), 0);
    ahead = 0;
}
void A2aStream::reset() {
    { std::lock_guard<std::mutex> lk(mx_); wantReset_ = true; }
    cv_.notify_all();
}
void A2aStream::setStyle(const std::string& json) {
    { std::lock_guard<std::mutex> lk(mx_); pending_ = json; }
    cv_.notify_all();
}
void A2aStream::setParam(int id, float v) {
    if (!h_) return;
    if (id == 0) { role_ = (int)v; std::lock_guard<std::mutex> lk(mx_); if (pending_.empty()) pending_ = "{}"; cv_.notify_all(); }
    else if (id == 3) api.set_param(H(h_), AVA_A2A_TEMPERATURE, std::min(2.0f, std::max(0.5f, v)));
    else if (id == 1) api.set_param(H(h_), AVA_A2A_LIVE_STYLE, std::min(1.0f, std::max(0.0f, v)));
    else if (id == 2) api.set_param(H(h_), AVA_A2A_OFFSET_FRAMES, std::min(5.0f, std::max(0.0f, v / 40.0f)));
}

// the newest blend only: a moving fader publishes many
void A2aStream::run() {
    bool drums = true;
    for (;;) {
        std::string style; bool rst = false;
        {
            std::unique_lock<std::mutex> lk(mx_);
            cv_.wait(lk, [&] { return exiting_ || wantReset_ || !pending_.empty(); });
            if (exiting_) return;
            style.swap(pending_);
            rst = wantReset_; wantReset_ = false;
        }
        if (rst) { primed_ = false; api.reset(H(h_)); }
        if (style.empty()) continue;
        const auto j = nlohmann::json::parse(style, nullptr, false);
        if (j.is_object() && j.contains("slots") && j["slots"].is_array()) {
            if (j.contains("drums") && j["drums"].is_boolean()) drums = j["drums"].get<bool>();
            std::vector<float> blend(kEmb, 0.0f);
            float total = 0;
            for (const auto& row : j["slots"]) {
                if (!row.is_object() || !row.contains("weight") || !row["weight"].is_number()) continue;
                const float w = row["weight"].get<float>();
                if (!(w > 0)) continue;
                std::vector<float> v;
                if (row.contains("embedding") && row["embedding"].is_array() && row["embedding"].size() == kEmb) {
                    v.resize(kEmb);
                    for (int i = 0; i < kEmb; i++) v[i] = row["embedding"][i].is_number() ? row["embedding"][i].get<float>() : 0.0f;
                } else if (row.contains("text") && row["text"].is_string()) {
                    auto embed = [&](const std::string& t) -> const std::vector<float>* {
                        auto it = texts_.find(t);
                        if (it != texts_.end()) return it->second.empty() ? nullptr : &it->second;
                        std::vector<float> e(kEmb);
                        if (texts_.size() > 256) texts_.clear();
                        if (api.embed_text(H(h_), t.c_str(), e.data()) != 0) e.clear();
                        auto& kept = texts_[t] = std::move(e);
                        return kept.empty() ? nullptr : &kept;
                    };
                    auto unit = [](std::vector<float>& x) { double s = 0; for (float f : x) s += (double)f * f; if (s < 1e-12) return false; const float k = (float)(1.0 / std::sqrt(s)); for (float& f : x) f *= k; return true; };
                    const std::vector<float>* a = embed(row["text"].get<std::string>());
                    if (!a) continue;
                    v = *a;
                    if (!unit(v)) continue;
                    if (row.contains("text2") && row["text2"].is_string() && !row["text2"].get<std::string>().empty()) {
                        const float mix = row.contains("mix") && row["mix"].is_number() ? std::min(1.0f, std::max(0.0f, row["mix"].get<float>())) : 0.5f;
                        if (const std::vector<float>* b = embed(row["text2"].get<std::string>())) {
                            std::vector<float> u = *b;
                            if (unit(u)) for (int i = 0; i < kEmb; i++) v[i] = (1 - mix) * v[i] + mix * u[i];
                        }
                    }
                } else continue;
                double s = 0; for (float f : v) s += (double)f * f;
                if (!std::isfinite(s) || s < 1e-12) continue;
                const float k = w / (float)std::sqrt(s);
                for (int i = 0; i < kEmb; i++) blend[i] += k * v[i];
                total += w;
            }
            // all faders down holds the last blend, as on the other engines
            if (total >= 1e-4f) api.set_style(H(h_), blend.data());
        }
        const int r = role_.load();
        api.set_role(H(h_), r == -2 ? (drums ? AVA_A2A_ROLE_ALL : AVA_A2A_ROLE_BASS_OTHER) : r);
    }
}

bool A2aStream::read(float* L, float* R, int n) {
    if (n <= 0 || !h_ || !playing_.load(std::memory_order_relaxed)) {
        if (n > 0) { std::fill_n(L, n, 0.0f); std::fill_n(R, n, 0.0f); }
        return false;
    }
    api.write(H(h_), L, R, n);                 // what it listens to (silence with FOLLOW off): also its clock
    const bool ok = api.read(H(h_), L, R, n) != 0;
    float fm = 0, in = 0, out = 0; int rs = 0;
    api.metrics(H(h_), &fm, &in, &out, &rs);
    if (ok) primed_.store(true, std::memory_order_relaxed);
    else if (primed_.exchange(false, std::memory_order_relaxed)) gaps_++;   // it ran dry while being heard
    frameMs.store(fm, std::memory_order_relaxed);
    ahead.store(out * 0.001f, std::memory_order_relaxed);
    dropped.store(gaps_ + std::max(0, rs - resyncs0_), std::memory_order_relaxed);
    return ok;
}
#endif
