#include "magenta_src.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <mutex>

void MagentaSrc::spaceMatrix(float m[9]) const {
    // turn about the vertical axis, then tip about the horizontal one
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    m[0] = cy;       m[1] = 0;   m[2] = sy;
    m[3] = sp * sy;  m[4] = cp;  m[5] = -sp * cy;
    m[6] = -cp * sy; m[7] = sp;  m[8] = cp * cy;
}
void MagentaSrc::spin(int axis, float ang, const float* p, float* q) {
    static const float ax[3][3] = {{0, 1, 0}, {1, 0, 0}, {0.57735f, 0.57735f, 0.57735f}};
    const float* k = ax[axis < 0 || axis > 2 ? 0 : axis];
    const float c = std::cos(ang), s = std::sin(ang), d = k[0] * p[0] + k[1] * p[1] + k[2] * p[2];
    const float cr[3] = {k[1] * p[2] - k[2] * p[1], k[2] * p[0] - k[0] * p[2], k[0] * p[1] - k[1] * p[0]};
    for (int i = 0; i < 3; i++) q[i] = p[i] * c + cr[i] * s + k[i] * d * (1 - c);
}
void MagentaSrc::placed(int i, float out[3]) const {
    float m[9]; spaceMatrix(m);
    float p[3]; spin(slots[i].rotAxis, slots[i].rot, slots[i].pos, p);
    for (int r = 0; r < 3; r++) out[r] = m[r * 3] * p[0] + m[r * 3 + 1] * p[1] + m[r * 3 + 2] * p[2] + lean[r];
    const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (len > 1.3f) for (int r = 0; r < 3; r++) out[r] *= 1.3f / len;
}

#if defined(__APPLE__) && defined(__arm64__)
#include <dlfcn.h>
#include <nlohmann/json.hpp>
#include "live_jam.h"
#include "mrt3_stream.h"
#include "a2a_stream.h"
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <mach-o/dyld.h>

// the bridge's C surface (magenta/ava_magenta.h), resolved by name
namespace {
struct Api {
    void* (*create)();
    void (*destroy)(void*);
    int (*load)(void*, const char*, const char*, const char*);
    void (*start)(void*);
    void (*stop)(void*);
    int (*read)(void*, float*, float*, int);
    void (*set_prompts)(void*, const char* const*, const float*, int);
    void (*set_weights)(void*, const float*, int);
    void (*set_embedding)(void*, int, const float*);
    int (*prefill)(void*, const float*, int);
    void (*note)(void*, int, int);
    void (*all_notes_off)(void*);
    void (*set_param)(void*, int, float);
    void (*reset)(void*);
    void (*metrics)(void*, float*, int*, int*);
    void (*bank)(void*, float);
    float (*buffered)(void*);
    int (*embed_audio)(void*, const float*, int, float*);   // absent in an older library: songs cannot be learned
} api;
enum { P_TEMP = 0, P_TOPK = 1, P_STYLE = 2, P_NOTES = 3, P_DB = 4, P_GATE = 5, P_DRUMLESS = 6 };

bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
std::string magentaHome() {
    if (const char* e = getenv("MAGENTA_HOME")) return e;
    const char* h = getenv("HOME");
    return std::string(h ? h : ".") + "/Documents/Magenta/magenta-rt-v3";
}
std::string modelPath() { return magentaHome() + "/models/mrt2_base/mrt2_base.mlxfn"; }
std::string encoderPath() { return magentaHome() + "/resources/spectrostream/spectrostream_encoder.mlxfn"; }
std::string bundledLib() {
    char buf[2048]; uint32_t sz = sizeof buf;
    if (_NSGetExecutablePath(buf, &sz) != 0) return "";
    std::string p = buf;
    size_t s = p.rfind('/');
    return s == std::string::npos ? "" : p.substr(0, s) + "/../Frameworks/libava_magenta.dylib";
}
bool readFloats(const std::string& path, std::vector<float>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    out.resize((size_t)(sz / 4));
    size_t got = fread(out.data(), 4, out.size(), f);
    fclose(f);
    return got == out.size() && !out.empty();
}
}  // namespace

MagentaSrc::~MagentaSrc() { power(false); }

void MagentaSrc::loadAxes() {
    std::vector<float> a;
    axesOk_ = readFloats(dir_ + "/axes.f32", a) && (int)a.size() == 3 * kEmb;
    if (axesOk_) for (int k = 0; k < 3; k++) axis_[k].assign(a.begin() + k * kEmb, a.begin() + (k + 1) * kEmb);
    articOk_ = readFloats(dir_ + "/artic.f32", a) && (int)a.size() == kArtic * kEmb;
    if (articOk_) for (int k = 0; k < kArtic; k++) artic_[k].assign(a.begin() + k * kEmb, a.begin() + (k + 1) * kEmb);
}
// the style of one sound: a recording's, or a description's ready-made one
bool MagentaSrc::styleOf(const char* text, const std::string& preset, std::vector<float>& out) {
    std::string f;
    if (!preset.empty()) f = dir_ + "/" + preset + ".emb";
    else if (text && text[0]) {
        unsigned long long hsh = 1469598103934665603ULL;
        for (const char* c = text; *c; c++) { hsh ^= (unsigned char)*c; hsh *= 1099511628211ULL; }
        char name[40]; snprintf(name, sizeof name, "/txt_%016llx.emb", hsh);
        f = dir_ + name;
    }
    if (f.empty() || !readFloats(f, out) || (int)out.size() != kEmb) return false;
    double n = 0; for (float v : out) n += (double)v * v;
    const float inv = n > 0 ? (float)(1.0 / std::sqrt(n)) : 1.0f;
    for (float& v : out) v *= inv;
    return true;
}
// the plain style of slot i. A built instrument is two sounds melted together.
void MagentaSrc::loadBase(int i) {
    hasBase_[i] = false;
    Slot& s = slots[i];
    if (!styleOf(s.text, s.preset, base_[i])) return;
    std::vector<float> b;
    if (s.text2[0] && styleOf(s.text2, "", b)) {
        const float m = std::min(1.0f, std::max(0.0f, s.mix));
        double n = 0;
        for (int j = 0; j < kEmb; j++) { base_[i][j] = (1 - m) * base_[i][j] + m * b[j]; n += (double)base_[i][j] * base_[i][j]; }
        const float inv = n > 0 ? (float)(1.0 / std::sqrt(n)) : 1.0f;
        for (float& v : base_[i]) v *= inv;
    }
    hasBase_[i] = true;
    crossT_[i] = blendSec * 1.4f;      // its sound may have changed: cross over slowly, then follow moves quickly again
}
void MagentaSrc::setInfluence(const std::string& id) {
    inflId = id;
    inflOk_ = !id.empty() && styleOf("", id, inflEmb_);
    for (float& t : crossT_) t = blendSec * 1.4f;      // a new song to lean towards: cross over slowly
}
// Hold the model to a key. It has no switch that forbids notes: what it has is notes it is told are being
// played, which it harmonises with. So the key's own notes are held underneath, quietly, for as long as the key is set.
void MagentaSrc::pushKey() {
    if (state_.load() != Ready || !h_) { keySent_ = -2; return; }
    if (key == keySent_ && mode == modeSent_ && keyVoicing == voiceSent_) return;
    for (int n = 0; n < 128; n++) if (keyNote_[n]) { keyNote_[n] = false; if (!noteOn_[n]) api.note(h_, n, 0); }
    keySent_ = key; modeSent_ = mode; voiceSent_ = keyVoicing;
    if (key < 0) return;
    const int mask = modeMask(mode), t = 48 + (key % 12);
    auto hold = [&](int n) { if (n >= 0 && n < 128 && !keyNote_[n]) { keyNote_[n] = true; api.note(h_, n, 1); } };
    const int third = (mask >> 4) & 1 ? 4 : 3, fifth = (mask >> 7) & 1 ? 7 : 6;
    if (keyVoicing == 0) { hold(t - 12); hold(t); hold(t + fifth); }
    else if (keyVoicing == 1) { hold(t - 12); hold(t); hold(t + third); hold(t + fifth); hold(t + 12); }
    else { hold(t - 12); for (int i = 0; i < 12; i++) if ((mask >> i) & 1) hold(t + 12 + i); }
}
void MagentaSrc::rebase(int i) { if (i >= 0 && i < kSlots) loadBase(i); }
void MagentaSrc::remove(int i) {
    if (i < 0 || i >= kSlots) return;
    Slot& s = slots[i];
    if (s.w <= 0.002f || !playing_.load()) {        // nothing of it is heard: it can go at once
        if (!s.preset.empty()) slotRecording(i, "");
        s = Slot();
        commitPrompts();
        return;
    }
    s.target = 0; s.leaving = true;
}
// hand the model each instrument's style as it sits in the space now. A style
// only takes effect when the blend is worked out again, so the weights are sent
// again after it. A style that changed (another instrument in the slot, another
// mood, a knob, a shape) is not switched: what the model is given moves from the
// old one to the new one over blendSec, so the music crosses over.
void MagentaSrc::pushSpace(bool force, float dt) {
    const float kLean = std::min(1.5f, std::max(0.1f, reach));      // how far the edge of the space pulls (measured: the instrument is still itself there)
    bool any = false;
    float e[kEmb];
    const float kSlow = 1.0f - std::exp(-3.0f * dt / std::max(0.2f, blendSec));     // a new sound: 95% of the way in blendSec
    const float kFast = 1.0f - std::exp(-3.0f * dt / std::min(6.0f, std::max(0.05f, followSec)));                          // the same sound moved in its space: follows the hand
    for (int i = 0; i < kSlots; i++) {
        if (!hasBase_[i]) { sentOk_[i] = false; moving_[i] = false; continue; }
        if (crossT_[i] > 0) crossT_[i] -= dt;
        const float k = crossT_[i] > 0 ? kSlow : kFast;
        float p[3] = {0, 0, 0};
        if (axesOk_) placed(i, p);
        const int art = articOk_ && slots[i].artic >= 0 && slots[i].artic < kArtic ? slots[i].artic : -1;
        const float* b = base_[i].data();
        if (axesOk_) { const float* X = axis_[0].data(), *Y = axis_[1].data(), *Z = axis_[2].data();
            for (int j = 0; j < kEmb; j++) e[j] = b[j] + kLean * (p[0] * X[j] + p[1] * Y[j] + p[2] * Z[j]); }
        else std::memcpy(e, b, sizeof e);
        if (art >= 0) { const float* A = artic_[art].data(); for (int j = 0; j < kEmb; j++) e[j] += 0.55f * A[j]; }   // how it is played
        if (inflOk_ && infl > 0.005f) {      // lean towards the song Spotify played (keeping the instrument's own strength)
            double n2 = 0; for (int j = 0; j < kEmb; j++) n2 += (double)e[j] * e[j];
            const float kk = std::min(1.0f, infl) * 0.85f, len = (float)std::sqrt(n2);
            for (int j = 0; j < kEmb; j++) e[j] = (1.0f - kk) * e[j] + kk * len * inflEmb_[j];
        }
        // nothing of it sounds yet (or nothing plays at all): it can simply be the new sound
        const bool snap = !sentOk_[i] || (int)sent_[i].size() != kEmb || lastW_[i] < 0.02f || !playing_.load();
        if (snap) {
            bool same = sentOk_[i] && (int)sent_[i].size() == kEmb && std::memcmp(sent_[i].data(), e, sizeof e) == 0;
            sent_[i].assign(e, e + kEmb); sentOk_[i] = true; moving_[i] = false;
            if (same && !force) continue;
        } else {
            double d2 = 0;
            float* c = sent_[i].data();
            for (int j = 0; j < kEmb; j++) { const float d = e[j] - c[j]; d2 += (double)d * d; }
            if (d2 < 1e-7) { if (moving_[i]) { std::memcpy(c, e, sizeof e); moving_[i] = false; } else if (!force) continue; }
            else { for (int j = 0; j < kEmb; j++) c[j] += (e[j] - c[j]) * k; moving_[i] = true; }
        }
        if (h_) api.set_embedding(h_, i, sent_[i].data());
        any = true;
    }
    if (h_ && any && !force && haveNw_) api.set_weights(h_, nw_, kSlots);
}

void MagentaSrc::setDirs(const std::string& d) {
    dir_ = d;
    // AVA_MRT3=1 (or the older AVA_MRT3_PYTHON) picks MRT3. It runs natively when
    // libava_a2a.dylib is there; AVA_MRT3_BACKEND=python keeps the Python worker.
    const char* py = getenv("AVA_MRT3_PYTHON");
    const char* on = getenv("AVA_MRT3");
    mrt3_ = (py && py[0]) || (on && on[0] && on[0] != '0');
    python_ = py && py[0] ? py : "/usr/bin/python3";      // Cue's rules need nothing but the standard library
    if (mrt3_) {
        std::string b = bundledLib();
        const size_t cut = b.rfind('/');
        b = cut == std::string::npos ? "" : b.substr(0, cut) + "/libava_a2a.dylib";
        a2aLib_ = !b.empty() && exists(b) ? b : d + "/libava_a2a.dylib";
        const char* be = getenv("AVA_MRT3_BACKEND");
        native_ = exists(a2aLib_) && !(be && !strcmp(be, "python"));
    }
    if (mrt3()) {
        dir_ += "/mrt3"; // separate generated assets and instrument session
        mkdir(dir_.c_str(), 0755);
    }
}

std::string MagentaSrc::workerPath(const char* name) const {
    char buf[4096]; uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return {};
    std::string path(buf);
    return path.substr(0, path.rfind('/')) + "/../Resources/" + name;
}

bool MagentaSrc::installed(std::string* why) {
    if (mrt3()) {
        // magenta-rt 3.x treats MAGENTA_HOME as the parent of magenta-rt-v3.
        const char* home = getenv("MAGENTA_HOME");
        const std::string root = (home ? std::string(home) + "/magenta-rt-v3" : magentaHome())
                               + "/models/mrt3_base/mrt3_base";
        if (native_) {
            const std::string res = (home ? std::string(home) + "/magenta-rt-v3" : magentaHome()) + "/resources";
            if (!exists(root + ".mlxfn") || !exists(root + "_state.safetensors")) {
                if (why) *why = "Download mrt3_base with mrt models download mrt3_base";
            } else if (!exists(res + "/spectrostream/spectrostream_encoder_step.mlxfn") || !exists(res + "/musiccoca")) {
                if (why) *why = "The Magenta resources are missing: run mrt models init";
            } else return true;
            return false;
        }
        if (python_[0] != '/' || access(python_.c_str(), X_OK) != 0) {
            if (why) *why = "Set AVA_MRT3_PYTHON to the full path of your Magenta Python";
        } else if (!exists(workerPath("mrt3_worker.py"))) {
            if (why) *why = "Missing bundled MRT3 worker";
        } else if (!exists(root + ".mlxfn") || !exists(root + "_state.safetensors")) {
            if (why) *why = "Download mrt3_base with mrt models download mrt3_base";
        } else return true;
        return false;
    }
    std::string lib = exists(bundledLib()) ? bundledLib() : dir_ + "/libava_magenta.dylib";
    if (!exists(lib)) { if (why) *why = "the music model's library is not installed (libava_magenta.dylib)"; return false; }
    if (!exists(modelPath())) { if (why) *why = "the model is not downloaded: run `mrt models init` and `mrt models download mrt2_base`"; return false; }
    return true;
}

bool MagentaSrc::openLib() {
    if (lib_) return true;
    std::string lib = exists(bundledLib()) ? bundledLib() : dir_ + "/libava_magenta.dylib";
    lib_ = dlopen(lib.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib_) { msg_ = std::string("could not open the music model's library: ") + dlerror(); return false; }
    bool ok = true;
    auto sym = [&](const char* n) { void* p = dlsym(lib_, n); if (!p) ok = false; return p; };
    api.create = (void* (*)())sym("ava_mrt_create");
    api.destroy = (void (*)(void*))sym("ava_mrt_destroy");
    api.load = (int (*)(void*, const char*, const char*, const char*))sym("ava_mrt_load");
    api.start = (void (*)(void*))sym("ava_mrt_start");
    api.stop = (void (*)(void*))sym("ava_mrt_stop");
    api.read = (int (*)(void*, float*, float*, int))sym("ava_mrt_read");
    api.set_prompts = (void (*)(void*, const char* const*, const float*, int))sym("ava_mrt_set_prompts");
    api.set_weights = (void (*)(void*, const float*, int))sym("ava_mrt_set_weights");
    api.set_embedding = (void (*)(void*, int, const float*))sym("ava_mrt_set_embedding");
    api.prefill = (int (*)(void*, const float*, int))sym("ava_mrt_prefill");
    api.note = (void (*)(void*, int, int))sym("ava_mrt_note");
    api.all_notes_off = (void (*)(void*))sym("ava_mrt_all_notes_off");
    api.set_param = (void (*)(void*, int, float))sym("ava_mrt_set_param");
    api.reset = (void (*)(void*))sym("ava_mrt_reset");
    api.metrics = (void (*)(void*, float*, int*, int*))sym("ava_mrt_metrics");
    api.bank = (void (*)(void*, float))sym("ava_mrt_bank");
    api.buffered = (float (*)(void*))sym("ava_mrt_buffered");
    api.embed_audio = (int (*)(void*, const float*, int, float*))dlsym(lib_, "ava_mrt_embed_audio");
    if (!ok) { msg_ = "the music model's library is the wrong version"; dlclose(lib_); lib_ = nullptr; }
    return ok;
}

void MagentaSrc::scanPresets() {
    presets.clear();
    DIR* d = opendir(dir_.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.size() < 5 || n.substr(n.size() - 4) != ".emb") continue;
        if (n.rfind("txt_", 0) == 0) continue;          // a description's ready-made style, not a recording
        Preset p;
        p.id = n.substr(0, n.size() - 4);
        p.name = p.id;
        bool up = true;                               // whale_song -> Whale Song
        for (char& c : p.name) { if (c == '_') { c = ' '; up = true; } else if (up) { c = (char)toupper(c); up = false; } }
        p.spotify = p.id.rfind("sp_", 0) == 0;       // learned by listening to Spotify
        if (FILE* f = fopen((dir_ + "/" + p.id + ".name").c_str(), "r")) {   // its real name, as Spotify gave it
            char buf[200] = {0};
            if (fgets(buf, sizeof buf, f)) { std::string t = buf; while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back(); if (!t.empty()) p.name = t; }
            fclose(f);
        }
        p.hasPassage = hasPassage(p.id);
        presets.push_back(p);
    }
    closedir(d);
    std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) { return a.name > b.name; });
}

std::string MagentaSrc::status() {
    char b[200];
    switch (state_.load()) {
        case Loading: return "loading the model (about 15 seconds)";
        case Failed: return msg_;
        case Ready:
            if (listening_.load()) return "listening to the recording";
            if (enc == 1) return "reading the sources";
            if (!playing_.load()) return "ready";
            snprintf(b, sizeof b, "playing  ·  %.0f of 40 ms per frame%s", frameMs, dropped ? "  ·  the model fell behind" : "");
            return b;
        default: return installed() ? "off" : "not installed";
    }
}

void MagentaSrc::power(bool on) {
    if (on) {
        if (state_.load() == Loading || state_.load() == Ready) return;
        if (worker_.joinable()) worker_.join();
        if (mrt3()) {
            if (stream_) { stream_->close(); delete stream_; stream_ = nullptr; }
            if (!installed(&msg_)) { state_.store(Failed); return; }
            loadAxes();
            baseStale_ = wantCommit_ = true;
            lastStyle_.clear();
            const char* home = getenv("MAGENTA_HOME");
            const std::string a = native_ ? a2aLib_ : python_;
            const std::string b = native_ ? (home ? std::string(home) + "/magenta-rt-v3" : magentaHome()) : workerPath("mrt3_worker.py");
            if (native_) stream_ = new A2aStream; else stream_ = new Mrt3Stream;
            state_.store(Loading);
            worker_ = std::thread([this, a, b] {
                bool ok = stream_->open(a, b, msg_);
                if (ok) for (int i = 0; i < 3; i++) stream_->setParam(i, mrt3P_[i]);
                state_.store(ok ? Ready : Failed);
            });
            return;
        }
        if (!openLib()) { state_.store(Failed); return; }
        if (!axesOk_) loadAxes();
        state_.store(Loading);
        worker_ = std::thread([this] {
            void* h = api.create();
            const std::string res = magentaHome() + "/resources", mdl = modelPath(), enc = encoderPath();
            int rc = api.load(h, res.c_str(), mdl.c_str(), exists(enc) ? enc.c_str() : nullptr);
            if (rc < 0 && rc != -3) {
                msg_ = rc == -1 ? "could not read the model's resources" : "could not load the model";
                api.destroy(h);
                state_.store(Failed);
                return;
            }
            h_ = h;
            for (int i = 0; i < kSlots; i++) if (!slots[i].preset.empty()) {
                std::vector<float> e;
                if (readFloats(dir_ + "/" + slots[i].preset + ".emb", e) && (int)e.size() == kEmb) api.set_embedding(h, i, e.data());
                else slots[i].preset.clear();
            }
            lastChaos_ = lastFs_ = lastFn_ = -1; lastDb_ = 99; lastDrums_ = lastGate_ = -1;
            std::memset(keyNote_, 0, sizeof keyNote_); keySent_ = -2;
            for (float& w : lastW_) w = -1;
            haveNw_ = false;
            for (int i = 0; i < kSlots; i++) { sentOk_[i] = false; moving_[i] = false; }
            textsSent_ = false;
            agcMs_ = 0; agcGain_ = 1.0f;
            wantCommit_ = true;
            state_.store(Ready);
        });
        return;
    }
    playing_.store(false);
    while (inRead_.load()) usleep(500);
    if (worker_.joinable()) worker_.join();
    if (stream_) { stream_->close(); delete stream_; stream_ = nullptr; }
    if (h_) { api.stop(h_); api.destroy(h_); h_ = nullptr; }
    held_.store(0);
    std::memset(noteOn_, 0, sizeof noteOn_);
    state_.store(Off);
}

void MagentaSrc::play() {
    if (state_.load() != Ready || playing_.load()) return;
    // while the model listens to a recording it starts itself when it is done:
    // asking it to start now would only hold this (the UI) thread until then
    if (stream_) {
        if (baseStale_) { for (int i = 0; i < kSlots; ++i) loadBase(i); baseStale_ = false; }
        pushMrt3(0);
        stream_->start();
    }
    else if (!listening_.load()) api.start(h_);
    refreshT_ = 0;
    playing_.store(true);
}
void MagentaSrc::pause() {
    if (!playing_.load()) return;
    playing_.store(false);
    while (inRead_.load()) usleep(500);
    if (stream_) stream_->stop();
    if (h_ && !listening_.load()) api.stop(h_);
}
void MagentaSrc::restart() {
    if (state_.load() != Ready) return;
    if (stream_) stream_->reset(); else if (h_) api.reset(h_);
}

void MagentaSrc::slotRecording(int i, const std::string& id) {
    if (i < 0 || i >= kSlots) return;
    slots[i].preset = id;
    slots[i].label.clear();
    for (const auto& p : presets) if (p.id == id) slots[i].label = p.name;
    if (state_.load() == Ready && h_) {
        std::vector<float> e;
        if (!id.empty() && readFloats(dir_ + "/" + id + ".emb", e) && (int)e.size() == kEmb) api.set_embedding(h_, i, e.data());
        else { api.set_embedding(h_, i, nullptr); slots[i].preset.clear(); }
    }
    wantCommit_ = true; baseStale_ = true;
}
void MagentaSrc::commitPrompts() { wantCommit_ = true; baseStale_ = true; }

void MagentaSrc::setTargets(const float* w, int n) {
    for (int i = 0; i < kSlots; i++) slots[i].target = i < n ? std::min(1.0f, std::max(0.0f, w[i])) : 0.0f;
}

void MagentaSrc::continueFrom(const std::string& id) {
    if (state_.load() != Ready || listening_.load() || !h_) return;
    if (worker_.joinable()) worker_.join();
    listening_.store(true);
    worker_ = std::thread([this, id] {
        std::vector<float> x;
        { std::lock_guard<std::mutex> lk(learnMx_); for (auto& pg : passages_) if (pg.first == id) x = pg.second; }
        if (!x.empty() || readFloats(dir_ + "/" + id + ".prefill.f32", x)) {
            int frames = (int)std::min<size_t>(x.size() / 2, 28 * 48000);
            if (!api.prefill(h_, x.data(), frames)) msg_ = "could not listen to the recording";
        }
        listening_.store(false);
    });
}

bool MagentaSrc::hasPassage(const std::string& id) {
    { std::lock_guard<std::mutex> lk(learnMx_); for (auto& pg : passages_) if (pg.first == id) return true; }
    return exists(dir_ + "/" + id + ".prefill.f32");
}
bool MagentaSrc::canLearn() const { return !mrt3() && (!lib_ || api.embed_audio != nullptr); }   // not opened yet: find out on load
std::string MagentaSrc::takeLearned() {
    std::string id; int slot = -1;
    { std::lock_guard<std::mutex> lk(learnMx_); id.swap(learnedId_); slot = learnedSlot_; learnedSlot_ = -1; }
    if (id.empty()) return id;
    scanPresets();
    if (slot >= 0) slotRecording(slot, id);
    return id;
}
bool MagentaSrc::takeJammed() { return jammed_.exchange(false); }

bool MagentaSrc::learn(const std::string& name, std::vector<float> x, int slot, bool jam, const char* prefix) {
    const std::string pre = prefix && prefix[0] ? prefix : "sp_";
    if (state_.load() != Ready || listening_.load() || !h_) return false;
    if (!api.embed_audio) { learnMsg = "the music model's library is too old to learn songs"; return false; }
    const size_t frames = x.size() / 2, clip = 480000;      // the style is read ten seconds at a time
    if (frames < clip) { learnMsg = "not enough of the song was heard"; return false; }
    if (worker_.joinable()) worker_.join();
    listening_.store(true);
    worker_ = std::thread([this, name, slot, jam, frames, pre, x = std::move(x)] {
        const size_t clip = 480000;
        std::vector<float> emb((size_t)kEmb, 0.0f), e((size_t)kEmb), mono(160000);
        int got = 0;
        // the newest sound counts: whole clips, taken back from the end
        for (size_t end = frames; end >= clip && got < 3; end -= clip) {
            const size_t c0 = end - clip;
            for (size_t i = 0; i < 160000; i++) {            // 48 kHz stereo -> 16 kHz mono
                float a = 0;
                for (size_t j = 0; j < 3; j++) { const size_t q = (c0 + i * 3 + j) * 2; a += x[q] + x[q + 1]; }
                mono[i] = a / 6.0f;
            }
            if (!api.embed_audio(h_, mono.data(), 160000, e.data())) break;
            for (int k = 0; k < kEmb; k++) emb[(size_t)k] += e[(size_t)k];
            got++;
        }
        double n = 0; for (float v : emb) n += (double)v * v;
        if (!got || n <= 0) { learnMsg = "could not read the song's style"; listening_.store(false); return; }
        for (float& v : emb) v = (float)(v / std::sqrt(n));
        // sp_<name>: letters and digits kept, the rest folded to one underscore
        std::string id = pre;
        for (unsigned char c : name) { if (isalnum(c)) id += (char)tolower(c); else if (id.back() != '_') id += '_'; if (id.size() > 80) break; }
        while (id.size() > pre.size() && id.back() == '_') id.pop_back();
        if (id.size() <= pre.size()) id += "song";
        bool wrote = false;
        if (FILE* f = fopen((dir_ + "/" + id + ".emb").c_str(), "wb")) { wrote = fwrite(emb.data(), sizeof(float), (size_t)kEmb, f) == (size_t)kEmb; fclose(f); }
        if (FILE* f = fopen((dir_ + "/" + id + ".name").c_str(), "w")) { fprintf(f, "%s\n", name.c_str()); fclose(f); }
        if (!wrote) { learnMsg = "could not save the song's style"; listening_.store(false); return; }
        const size_t keep = std::min(frames, (size_t)24 * 48000);
        std::vector<float> tail(x.end() - (long)(keep * 2), x.end());
        {
            std::lock_guard<std::mutex> lk(learnMx_);
            bool had = false;
            for (auto& pg : passages_) if (pg.first == id) { pg.second = tail; had = true; }
            if (!had) passages_.emplace_back(id, tail);
            if (passages_.size() > 24) passages_.erase(passages_.begin());   // about 9 MB a song
            learnedId_ = id; learnedSlot_ = slot;
        }
        learnMsg.clear();
        if (jam) {
            if (slot >= 0) api.set_embedding(h_, slot, emb.data());       // its style first, so what follows holds to it
            if (api.prefill(h_, tail.data(), (int)keep)) { playing_.store(true); jammed_.store(true); }   // the model is running from the passage: let it be heard
            else learnMsg = "could not carry on from the song";
        }
        listening_.store(false);
    });
    return true;
}

void MagentaSrc::continueFromFile(const std::string& path) {
    if (state_.load() != Ready || listening_.load() || !h_) return;
    if (worker_.joinable()) worker_.join();
    listening_.store(true);
    worker_ = std::thread([this, path] {
        // macOS's own converter reads anything the system can play and hands
        // back 48 kHz stereo float, which is what the model listens to
        const std::string tmp = dir_ + "/continue_tmp.wav";
        auto quote = [](const std::string& t) { std::string q = "'"; for (char c : t) { if (c == '\'') q += "'\\''"; else q += c; } return q + "'"; };
        std::string src = path;
        if (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) {
            // a live stream: take what arrives in the next 20 seconds (a station
            // sends its last half minute or so at once) and listen to that
            src = dir_ + "/stream_tmp.mp3";
            ::remove(src.c_str());
            // the music keeps playing meanwhile: use the wait to bank what will cover the listening
            if (playing_.load()) api.bank(h_, 20.0f);
            const std::string get = "/usr/bin/curl -s -L -A 'AVA OS' --max-time 20 -o " + quote(src) + " " + quote(path) + " >/dev/null 2>&1";
            system(get.c_str());            // curl ends on the time limit: that is the expected way out
        }
        const std::string q = quote(src);
        const std::string cmd = "/usr/bin/afconvert -f WAVE -d LEF32@48000 -c 2 " + q + " '" + tmp + "' >/dev/null 2>&1";
        bool ok = false;
        if (system(cmd.c_str()) == 0) {
            if (FILE* f = fopen(tmp.c_str(), "rb")) {
                unsigned char hd[12];
                long dataLen = -1;
                if (fread(hd, 1, 12, f) == 12 && memcmp(hd, "RIFF", 4) == 0)
                    for (unsigned char ck[8]; fread(ck, 1, 8, f) == 8;) {
                        const long len = (long)(ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((unsigned)ck[7] << 24));
                        if (memcmp(ck, "data", 4) == 0) { dataLen = len; break; }
                        fseek(f, len + (len & 1), SEEK_CUR);
                    }
                if (dataLen > 0) {
                    const long start = ftell(f);
                    fseek(f, 0, SEEK_END);
                    const long total = std::min(dataLen, ftell(f) - start) / 8;   // frames
                    const long win = 24L * 48000, sec = 48000;
                    // the loudest 24 seconds, looked for a second at a time
                    long best = 0;
                    if (total > win) {
                        std::vector<double> e((size_t)(total / sec), 0.0);
                        std::vector<float> buf((size_t)sec * 2);
                        fseek(f, start, SEEK_SET);
                        for (size_t k = 0; k < e.size(); k++) {
                            if (fread(buf.data(), 8, (size_t)sec, f) != (size_t)sec) break;
                            for (float v : buf) e[k] += (double)v * v;
                        }
                        double run = 0, top = -1;
                        for (size_t k = 0; k < e.size(); k++) {
                            run += e[k];
                            if (k >= 24) run -= e[k - 24];
                            if (k >= 23 && run > top) { top = run; best = (long)(k - 23) * sec; }
                        }
                    }
                    const long frames = std::min(win, total);
                    std::vector<float> x((size_t)frames * 2);
                    fseek(f, start + best * 8, SEEK_SET);
                    if (frames > 48000 && fread(x.data(), 8, (size_t)frames, f) == (size_t)frames)
                        ok = api.prefill(h_, x.data(), (int)frames) != 0;
                }
                fclose(f);
            }
            ::remove(tmp.c_str());
        }
        fileMsg = ok ? "" : (src != path ? "could not reach that stream" : "could not read that file as audio");
        listening_.store(false);
    });
}

void MagentaSrc::note(int n, bool on) {
    if (n < 0 || n > 127 || state_.load() != Ready || (!h_ && !stream_)) return;
    if (noteOn_[n] == on) return;
    noteOn_[n] = on;
    held_.fetch_add(on ? 1 : -1);
    if (h_ && (on || !keyNote_[n])) api.note(h_, n, on ? 1 : 0);      // a note that also holds the key stays down
}
void MagentaSrc::allNotesOff() {
    std::memset(noteOn_, 0, sizeof noteOn_);
    held_.store(0);
    if (state_.load() == Ready && h_) api.all_notes_off(h_);
    std::memset(keyNote_, 0, sizeof keyNote_); keySent_ = -2;      // the key's notes go down again on the next tick
}

void MagentaSrc::pushParams() {
    if (chaos != lastChaos_) { api.set_param(h_, P_TEMP, chaos); lastChaos_ = chaos; }
    if (followStyle != lastFs_) { api.set_param(h_, P_STYLE, followStyle); lastFs_ = followStyle; }
    pushKey();
    if (followNotes != lastFn_) { api.set_param(h_, P_NOTES, followNotes); lastFn_ = followNotes; }
    if (levelDb != lastDb_) { api.set_param(h_, P_DB, levelDb); lastDb_ = levelDb; }
    if ((int)drums != lastDrums_) { api.set_param(h_, P_DRUMLESS, drums ? 0.0f : 1.0f); lastDrums_ = drums; }
    if ((int)gate != lastGate_) { api.set_param(h_, P_GATE, gate ? 1.0f : 0.0f); lastGate_ = gate; }
}

void MagentaSrc::pushWeights() {
    float w[kSlots], sum = 0;
    bool changed = false;
    for (int i = 0; i < kSlots; i++) {
        const bool usable = !slots[i].preset.empty() || slots[i].text[0];
        w[i] = usable ? slots[i].w * playG_[i] : 0.0f;
        sum += w[i];
        if (std::fabs(w[i] - lastW_[i]) > 0.002f) changed = true;
    }
    if (!changed || sum < 1e-4f) return;       // every fader down: hold the last blend
    for (int i = 0; i < kSlots; i++) lastW_[i] = w[i];
    float nw[kSlots];
    for (int i = 0; i < kSlots; i++) nw[i] = w[i] / sum;
    for (int i = 0; i < kSlots; i++) nw_[i] = nw[i];
    haveNw_ = true;
    if (wantCommit_) {
        // a recording, or a description whose style is already on disk (txt_<hash>.emb,
        // made ahead of time), goes in ready-made and placed in the sound space:
        // nothing has to be encoded while the music plays, so adding it does not
        // make the audio stumble. A description typed by hand is encoded by the
        // model and plays plain (it has no place in the space).
        const char* t[kSlots];
        for (int i = 0; i < kSlots; i++) {
            t[i] = "";
            loadBase(i);
            if (hasBase_[i]) { textEmb_[i] = slots[i].preset.empty(); continue; }
            if (textEmb_[i]) api.set_embedding(h_, i, nullptr);
            textEmb_[i] = false;
            if (slots[i].preset.empty()) t[i] = slots[i].text;
        }
        pushSpace(true, 0.0f);
        // the model only has to read descriptions again when one that it encodes itself
        // (typed by hand) changed. Ready-made styles need nothing but the new blend.
        bool read = !textsSent_;
        for (int i = 0; i < kSlots; i++) if (lastText_[i] != t[i]) { read = true; lastText_[i] = t[i]; }
        if (read) { api.set_prompts(h_, t, nw, kSlots); textsSent_ = true; }
        else api.set_weights(h_, nw, kSlots);
        wantCommit_ = false;
    } else api.set_weights(h_, nw, kSlots);
}

void MagentaSrc::mrt3Param(int id, float v) {
    if (id < 0 || id > 2) return;
    mrt3P_[id] = v;
    if (stream_ && state_.load() == Ready) stream_->setParam(id, v);
}

// Build a control snapshot on the UI thread. No JSON or Python on the mixer.
void MagentaSrc::pushMrt3(float dt) {
    pushSpace(wantCommit_, dt);
    nlohmann::json active = nlohmann::json::array();
    for (int i = 0; i < kSlots; ++i) {
        auto& s = slots[i];
        lastW_[i] = s.w * playG_[i];
        if (lastW_[i] <= 0 || (!s.text[0] && !hasBase_[i])) continue;
        nlohmann::json row = {{"weight", std::min(1.f, lastW_[i])}};
        if (hasBase_[i] && sentOk_[i]) row["embedding"] = sent_[i];
        else {
            row["text"] = s.text;
            if (s.text2[0]) { row["text2"] = s.text2; row["mix"] = s.mix; }
        }
        active.push_back(std::move(row));
    }
    wantCommit_ = false;
    if (active.empty()) {
        if (!lastStyle_.empty()) return; // like MRT2, hold the last blend
        active.push_back({{"text", "soft instrumental music"}, {"weight", 1}});
    }
    std::string style = nlohmann::json({{"slots", active}, {"drums", drums}}).dump(
        -1, ' ', false, nlohmann::json::error_handler_t::replace);
    if (style != lastStyle_) { stream_->setStyle(style); lastStyle_ = style; }
}

void MagentaSrc::tick(float dt) {
    // faders glide to where a scene (or a hand) put them
    const float step = dt / std::max(0.05f, glideSec);
    for (auto& s : slots) {
        if (s.w < s.target) s.w = std::min(s.target, s.w + step);
        else if (s.w > s.target) s.w = std::max(s.target, s.w - step);
    }
    // an instrument that was asked to leave has faded out: its slot is free again
    for (int i = 0; i < kSlots; i++) {
        Slot& s = slots[i];
        if (!s.leaving || s.w > 0.001f) continue;
        if (!s.preset.empty()) slotRecording(i, "");
        s = Slot();
        wantCommit_ = true; baseStale_ = true;
    }
    // when each instrument sounds: always, while something is held, or in slow waves
    wavT_ += dt;
    for (int i = 0; i < kSlots; i++) {
        float tg = 1.0f, rate = 4.0f;
        if (slots[i].play == 1) { tg = touch ? 1.0f : 0.0f; rate = touch ? 2.5f : 0.9f; }
        else if (slots[i].play == 2) tg = 0.5f - 0.5f * std::cos(6.2831853f * (wavT_ / std::max(4.0f, wavesSec) + i * 0.21f));
        playG_[i] += (tg - playG_[i]) * std::min(1.0f, dt * rate);
    }
    if (baseStale_) { baseStale_ = false; for (int i = 0; i < kSlots; i++) loadBase(i); }   // so the panel knows what can be shaped before the model is loaded
    if (state_.load() != Ready) return;
    if (stream_) {
        if (stream_->failed.load()) {
            pause();
            msg_ = native_ ? "MRT3 stopped. Press Play to retry." : "MRT3 stopped. Check the Python environment and press Play to retry.";
            state_.store(Failed);
            return;
        }
        ahead = stream_->ahead.load();
        dropped = stream_->dropped.load();
        frameMs = stream_->frameMs.load();
        pushT_ += dt;
        if (pushT_ >= 0.1f || wantCommit_) { pushMrt3(pushT_); pushT_ = 0; }
        return;
    }
    if (!h_) return;
    // gaps: the times the sound ran out while it was being heard, since play was
    // pressed (the library counts them; filling up at the start is not one)
    int raw = 0;
    api.metrics(h_, &frameMs, &raw, &enc);
    ahead = api.buffered(h_);
    if (!playing_.load()) dropBase_ = -1;
    else if (dropBase_ < 0) dropBase_ = raw;
    dropped = dropBase_ < 0 ? 0 : raw - dropBase_;
    if (listening_.load()) return;
    pushParams();
    pushT_ += dt;
    if (wantCommit_) { for (float& w : lastW_) w = -1; }
    if (playing_.load() && turn != 0.0f) {          // the space turning by itself
        yaw += turn * dt * 0.017453293f;
        if (yaw > 3.14159265f) yaw -= 6.2831853f; else if (yaw < -3.14159265f) yaw += 6.2831853f;
    }
    if (pushT_ > 0.08f || wantCommit_) {
        const float pdt = pushT_; pushT_ = 0;
        pushWeights();
        // every two seconds everything is handed over again, moved or not: a style the
        // model lost (a start, a reset, a listen) can then never stay lost
        refreshT_ += pdt;
        const bool again = playing_.load() && refreshT_ > 2.0f;
        if (again) refreshT_ = 0;
        pushSpace(again, pdt);
        if (again && haveNw_) api.set_weights(h_, nw_, kSlots);
    }
}

bool MagentaSrc::readCb(void* self, float* L, float* R, int n) {
    auto* m = (MagentaSrc*)self;
    if (!m->playing_.load(std::memory_order_relaxed)) return false;
    m->inRead_.store(true);
    bool ok = false;
    if (m->playing_.load() && (m->stream_ || m->h_)) {
        if (m->stream_) {
            if (m->mic && m->guide.load()) m->mic->dryStereo(L, R, n);
            else { std::fill_n(L, n, 0.f); std::fill_n(R, n, 0.f); }
            m->stream_->read(L, R, n);
        } else api.read(m->h_, L, R, n);
        float pk = 0;
        for (int i = 0; i < n; i++) { float a = std::fabs(L[i]) + std::fabs(R[i]); if (a > pk) pk = a; }
        if (n > 0) {
            // what the model wrote, as it came
            double sq = 0;
            for (int i = 0; i < n; i++) { const float x = 0.5f * (L[i] + R[i]); sq += (double)x * x; }
            const float blk = (float)(sq / n), T = (float)n / 48000.0f;
            m->agcMs_ += (blk - m->agcMs_) * (blk > m->agcMs_ ? std::min(1.0f, T / 0.25f) : std::min(1.0f, T / 3.0f));
            const float rms = std::sqrt(std::max(m->agcMs_, 1e-14f));
            m->rawDb.store(20.0f * std::log10(rms), std::memory_order_relaxed);
            // the leveller: the model's quiet styles come out 20 to 50 dB under full scale
            // (measured), which is silence on a speaker. Bring the running level to about
            // -18 dB, by 40 dB at the most. Under -66 dB there is nothing there to bring up
            // (only the model's noise), so the gain stays where it was.
            float g0 = m->agcGain_, g1 = g0;
            if (m->autoLevel) {
                if (rms > 0.0005f) {
                    const float want = std::min(100.0f, std::max(1.0f, 0.125f / rms));
                    g1 = g0 + (want - g0) * std::min(1.0f, T / (want < g0 ? 0.4f : 1.6f));
                }
                if (pk * 0.5f * g0 > 0.9f) g0 = 0.9f / (pk * 0.5f);      // a sudden loud moment: step down now
                if (pk * 0.5f * g1 > 0.9f) g1 = 0.9f / (pk * 0.5f);
            } else g0 = g1 = 1.0f;
            const float j0 = m->journeyNow_;
            const float j1 = j0 + (std::min(1.0f, std::max(0.0f, m->journeyLevel.load(std::memory_order_relaxed))) - j0) * std::min(1.0f, T / 0.5f);
            float opk = 0;
            for (int i = 0; i < n; i++) {
                const float u = (float)i / (float)n, g = (g0 + (g1 - g0) * u) * (j0 + (j1 - j0) * u);
                float l = L[i] * g, r = R[i] * g;
                // the last 3 dB are rounded off instead of cut
                const float al = std::fabs(l), ar = std::fabs(r);
                if (al > 0.7f) l = std::copysign(0.7f + 0.3f * std::tanh((al - 0.7f) / 0.3f), l);
                if (ar > 0.7f) r = std::copysign(0.7f + 0.3f * std::tanh((ar - 0.7f) / 0.3f), r);
                L[i] = l; R[i] = r;
                const float a2 = std::fabs(l) + std::fabs(r); if (a2 > opk) opk = a2;
            }
            {   // take the music apart: nine bands, their strikes, the stereo width
                static const float kHz[kBands - 1] = {60, 120, 250, 500, 1000, 2000, 4000, 8000};
                static float kA[kBands - 1] = {0};
                if (kA[0] == 0) for (int k = 0; k < kBands - 1; k++) kA[k] = 1.0f - std::exp(-6.2831853f * kHz[k] / 48000.0f);
                double e[kBands] = {0}, es = 0, em = 0;
                for (int i = 0; i < n; i++) {
                    const float x = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]);
                    float prev = 0;
                    for (int k = 0; k < kBands - 1; k++) { m->bLp_[k] += (x - m->bLp_[k]) * kA[k]; const float b = m->bLp_[k] - prev; prev = m->bLp_[k]; e[k] += (double)b * b; }
                    const float hi = x - prev; e[kBands - 1] += (double)hi * hi;
                    es += (double)sd * sd; em += (double)x * x;
                }
                for (int k = 0; k < kBands; k++) {
                    const float db = 10.0f * std::log10((float)(e[k] / n) + 1e-12f);
                    const float lv = std::min(1.0f, std::max(0.0f, (db + 62.0f) / 44.0f));
                    m->bEnv_[k] += (lv - m->bEnv_[k]) * std::min(1.0f, T / (lv > m->bEnv_[k] ? 0.015f : 0.22f));
                    m->bSlow_[k] += (m->bEnv_[k] - m->bSlow_[k]) * std::min(1.0f, T / 0.18f);
                    m->band[k].store(m->bEnv_[k], std::memory_order_relaxed);
                    m->bandHit[k].store(std::min(1.0f, std::max(0.0f, (m->bEnv_[k] - m->bSlow_[k]) * 6.0f)), std::memory_order_relaxed);
                }
                const float wd = (float)std::sqrt(es / (em + es + 1e-12));
                m->sideEnv_ += (wd - m->sideEnv_) * std::min(1.0f, T / 0.3f);
                m->side.store(std::min(1.0f, m->sideEnv_ * 2.0f), std::memory_order_relaxed);
            }
            m->agcGain_ = g1; m->journeyNow_ = j1;
            m->gainDb.store(20.0f * std::log10(std::max(g1, 1e-6f)), std::memory_order_relaxed);
            pk = opk;
        }
        float prev = m->peak.load(std::memory_order_relaxed) * 0.94f;
        m->peak.store(std::max(prev, pk * 0.5f), std::memory_order_relaxed);
        ok = true;
    }
    m->inRead_.store(false);
    return ok;
}

void MagentaSrc::save() {
    if (noSave) return;
    FILE* f = fopen((dir_ + "/session.txt").c_str(), "w");
    if (!f) return;
    fprintf(f, "tracks 2\nchaos %g\nstyle %g\nnotes %g\nlevel %g\ndrums %d\ngate %d\nglide %g\n", chaos, followStyle, followNotes, levelDb, (int)drums, (int)gate, glideSec);
    for (int i = 0; i < kSlots; i++)
        fprintf(f, "slot %d %.3f %c %s\n", i, slots[i].target, slots[i].preset.empty() ? 'T' : 'R',
                slots[i].preset.empty() ? slots[i].text : slots[i].preset.c_str());
    for (int i = 0; i < kSlots; i++) fprintf(f, "pos %d %.3f %.3f %.3f\n", i, slots[i].pos[0], slots[i].pos[1], slots[i].pos[2]);
    for (int i = 0; i < kSlots; i++) fprintf(f, "shape %d %d %.3f %d\n", i, slots[i].artic, slots[i].rot, slots[i].rotAxis);
    fprintf(f, "space %.3f %.3f %.2f\nblend %g\nshdeg %g\ninfl %g %s\nkey %d %d\ngrid %g %g %g %g\nfeel %d %g %g\n", yaw, pitch, turn, blendSec, shDeg, infl, inflId.c_str(), key, mode, reach, followSec, viewTilt, viewDepth, (int)feel, feelTurn, feelDepth);
    for (int i = 0; i < kSlots; i++) if (slots[i].play || slots[i].text2[0] || slots[i].name[0])
        fprintf(f, "made %d %d %.3f |%s|%s\n", i, slots[i].play, slots[i].mix, slots[i].name, slots[i].text2);
    fclose(f);
}

void MagentaSrc::load() {
    scanPresets();
    // a first run: four sounds to build with, and two tracks left open
    static const char* kText[kSlots] = {"lush synthesizer pad, full and rich", "felt piano, sparse", "deep sub bass drone", "tight acoustic drum kit", "", ""};
    static const float kLevel[kSlots] = {0.6f, 0.3f, 0, 0, 0, 0};
    for (int i = 0; i < kSlots; i++) { snprintf(slots[i].text, sizeof slots[i].text, "%s", kText[i]); slots[i].preset.clear(); slots[i].w = slots[i].target = kLevel[i]; }
    auto has = [&](const char* id) { for (auto& p : presets) if (p.id == id) return true; return false; };
    bool v2 = false;                // tracks saved before the arrangement view are left behind
    if (FILE* f = fopen((dir_ + "/session.txt").c_str(), "r")) {
        char line[400];
        while (fgets(line, sizeof line, f)) {
            float v; int i, d; char kind; int off = 0;
            if (sscanf(line, "tracks %d", &d) == 1) v2 = d >= 2;
            else if (sscanf(line, "chaos %f", &v) == 1) chaos = v;
            else if (sscanf(line, "style %f", &v) == 1) followStyle = v;
            else if (sscanf(line, "notes %f", &v) == 1) followNotes = v;
            else if (sscanf(line, "level %f", &v) == 1) levelDb = v;
            else if (sscanf(line, "drums %d", &d) == 1) drums = d != 0;
            else if (sscanf(line, "gate %d", &d) == 1) gate = d != 0;
            else if (sscanf(line, "glide %f", &v) == 1) glideSec = v;
            else if (float a, b2, c2; sscanf(line, "pos %d %f %f %f", &i, &a, &b2, &c2) == 4 && i >= 0 && i < kSlots) { slots[i].pos[0] = a; slots[i].pos[1] = b2; slots[i].pos[2] = c2; }
            else if (float a, b2, c2; sscanf(line, "space %f %f %f", &a, &b2, &c2) == 3) { yaw = a; pitch = b2; turn = c2; }
            else if (sscanf(line, "blend %f", &v) == 1) blendSec = std::min(30.0f, std::max(1.0f, v));
            else if (char ib[200] = {0}; sscanf(line, "infl %f %199s", &v, ib) >= 1 && std::strncmp(line, "infl ", 5) == 0) { infl = std::min(1.0f, std::max(0.0f, v)); setInfluence(ib); }
            else if (int kk, mm; sscanf(line, "key %d %d", &kk, &mm) == 2) { key = kk < -1 || kk > 11 ? -1 : kk; mode = mm < 0 || mm >= kModes ? 0 : mm; }
            else if (float g1, g2, g3, g4; sscanf(line, "grid %f %f %f %f", &g1, &g2, &g3, &g4) == 4) { reach = g1; followSec = g2; viewTilt = std::min(1.3f, std::max(0.15f, g3)); viewDepth = std::min(12.0f, std::max(2.2f, g4)); }
            else if (float f1, f2; sscanf(line, "feel %d %f %f", &d, &f1, &f2) == 3) { feel = d != 0; feelTurn = std::min(3.1415927f, std::max(-3.1415927f, f1)); feelDepth = std::min(1.0f, std::max(0.0f, f2)); }
            else if (sscanf(line, "shdeg %f", &v) == 1) shDeg = std::min(8.0f, std::max(0.0f, v));
            else if (float mx; sscanf(line, "made %d %d %f |%n", &i, &d, &mx, &off) >= 3 && off > 0 && i >= 0 && i < kSlots) {
                std::string rest = line + off;
                while (!rest.empty() && (rest.back() == '\n' || rest.back() == '\r')) rest.pop_back();
                const size_t bar = rest.find('|');
                slots[i].play = std::min(kPlay - 1, std::max(0, d)); slots[i].mix = std::min(1.0f, std::max(0.0f, mx));
                snprintf(slots[i].name, sizeof slots[i].name, "%s", rest.substr(0, bar).c_str());
                snprintf(slots[i].text2, sizeof slots[i].text2, "%s", bar == std::string::npos ? "" : rest.substr(bar + 1).c_str());
                off = 0;
            }
            else if (float rt; sscanf(line, "shape %d %d %f %d", &i, &d, &rt, &off) == 4 && i >= 0 && i < kSlots) { slots[i].artic = d; slots[i].rot = rt; slots[i].rotAxis = off; off = 0; }
            else if (v2 && sscanf(line, "slot %d %f %c %n", &i, &v, &kind, &off) >= 3 && i >= 0 && i < kSlots) {
                std::string rest = off > 0 ? line + off : "";
                while (!rest.empty() && (rest.back() == '\n' || rest.back() == '\r')) rest.pop_back();
                slots[i].w = slots[i].target = std::min(1.0f, std::max(0.0f, v));
                if (kind == 'R' && has(rest.c_str())) { slots[i].preset = rest; slots[i].text[0] = 0; }
                else if (kind == 'T') { slots[i].preset.clear(); snprintf(slots[i].text, sizeof slots[i].text, "%s", rest.c_str()); }
            }
        }
        fclose(f);
    }
    for (auto& s : slots) { s.label.clear(); for (auto& p : presets) if (p.id == s.preset) s.label = p.name; }
    loadAxes(); baseStale_ = true;
}

#else  // not Apple Silicon: the panel explains, nothing runs

MagentaSrc::~MagentaSrc() {}
void MagentaSrc::mrt3Param(int, float) {}
void MagentaSrc::setDirs(const std::string& d) { dir_ = d; }
bool MagentaSrc::installed(std::string* why) { if (why) *why = "Create needs an Apple Silicon Mac"; return false; }
bool MagentaSrc::openLib() { return false; }
void MagentaSrc::scanPresets() {}
void MagentaSrc::setInfluence(const std::string&) {}
void MagentaSrc::pushKey() {}
std::string MagentaSrc::status() { return "Create needs an Apple Silicon Mac"; }
void MagentaSrc::power(bool) {}
void MagentaSrc::play() {}
void MagentaSrc::pause() {}
void MagentaSrc::restart() {}
void MagentaSrc::slotRecording(int, const std::string&) {}
void MagentaSrc::commitPrompts() {}
void MagentaSrc::setTargets(const float*, int) {}
void MagentaSrc::continueFrom(const std::string&) {}
void MagentaSrc::continueFromFile(const std::string&) {}
bool MagentaSrc::hasPassage(const std::string&) { return false; }
bool MagentaSrc::canLearn() const { return false; }
std::string MagentaSrc::takeLearned() { return ""; }
bool MagentaSrc::takeJammed() { return false; }
bool MagentaSrc::learn(const std::string&, std::vector<float>, int, bool, const char*) { return false; }
void MagentaSrc::note(int, bool) {}
void MagentaSrc::allNotesOff() {}
void MagentaSrc::pushParams() {}
void MagentaSrc::pushWeights() {}
void MagentaSrc::loadAxes() {}
void MagentaSrc::loadBase(int) {}
void MagentaSrc::pushSpace(bool, float) {}
bool MagentaSrc::styleOf(const char*, const std::string&, std::vector<float>&) { return false; }
void MagentaSrc::rebase(int) {}
void MagentaSrc::remove(int i) { if (i >= 0 && i < kSlots) slots[i] = Slot(); }
void MagentaSrc::tick(float) {}
bool MagentaSrc::readCb(void*, float*, float*, int) { return false; }
void MagentaSrc::save() {}
void MagentaSrc::load() {}

#endif
