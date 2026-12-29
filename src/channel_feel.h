// AVA OS — one instrument, one channel of the bed. Audio thread, except the atomics the window sets.
// A recorded instrument is a sound of its own, so its channel moves with exactly that sound. The AI writes one mix:
// there the channel follows the part of the spectrum its instrument lives in, by how much of it is in the blend.
// What comes out goes into the engine in place of that zone's own source, before levels, filters and limits.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
struct ChannelFeel {
    static constexpr int N = 5, kMax = 4096, kRing = 16384;
    std::atomic<bool> on{false};
    std::atomic<int> zone[N], src[N];                    // the channel of each instrument · 0 nobody, 1 recorded, 2 the AI's
    std::atomic<float> amount[N], lo[N], hi[N], root[N]; // how much of it · its part of the spectrum · the note it hums when it has none of its own
    std::atomic<float> level{1.0f};
    std::atomic<float> tune[N];                          // per channel: where the tuner has it (0 = not tuned: root and notes as they are)
    std::atomic<float> hz[N];                            // per channel: what it hums now (0 = nobody)
    ChannelFeel() { for (int k = 0; k < N; k++) { zone[k] = k; src[k] = 0; amount[k] = 0; lo[k] = 60; hi[k] = 8000; root[k] = 41.2f; hz[k] = 0; tune[k] = 0; } }
    static float fold(float f) { if (!(f > 1)) return 41.2f; while (f >= 64) f *= 0.5f; while (f < 32) f *= 2; return f; }      // the same note, where the body feels it
    void note(int k, float midi) {
        if (k < 0 || k >= N) return;
        want_[k] = fold(440.0f * std::pow(2.0f, (midi - 69) / 12));
        // the same melody around wherever the channel is tuned: how far this note is from the ones before it, at most half an octave
        const float w = std::log2(want_[k]); if (!mid_[k]) mid_[k] = w; float d = w - mid_[k]; d -= std::round(d); step_[k] = d; mid_[k] += 0.15f * d;
    }
    // someone playing live (a cable, another computer): felt at once, beside the instruments, low sounds at the feet and high ones at the head
    void guest(const float* l, const float* r, int n) { if (n <= kMax) { for (int i = 0; i < n; i++) gx_[i] = 0.5f * (l[i] + r[i]); guest_ = true; } }
    void recorded(int k, const float* l, const float* r, int n) { if (k >= 0 && k < N && n <= kMax && src[k].load() == 1) { for (int i = 0; i < n; i++) x_[k][i] = 0.5f * (l[i] + r[i]); got_[k] = true; } }
    void mix(const float* l, const float* r, int n) {
        if (n > kMax) return;
        for (int k = 0; k < N; k++) if (src[k].load() == 2) {
            const float a = 1 - std::exp(-6.2831853f * lo[k].load() / 48000), b = 1 - std::exp(-6.2831853f * hi[k].load() / 48000);
            for (int i = 0; i < n; i++) { const float x = 0.5f * (l[i] + r[i]); p_[k][0] += (x - p_[k][0]) * a; p_[k][1] += (x - p_[k][1]) * b; x_[k][i] = p_[k][1] - p_[k][0]; } got_[k] = true; }
    }
    // the five channels, held back by `late` samples: the engine's zones and the music arrive together
    bool finish(const float** out, int n, int late) {
        if (n > kMax) return false;
        for (auto& z : z_) std::memset(z, 0, sizeof(float) * n);
        const float up = 1 - std::exp(-1 / (0.006f * 48000)), dn = 1 - std::exp(-1 / (0.22f * 48000)), lv = std::sqrt(std::min(1.0f, std::max(0.0f, level.load())));
        for (int k = 0; k < N; k++) {
            const int s = src[k].load(), z = std::min(N - 1, std::max(0, zone[k].load())); if (z != at_[k] && gate_[k] < 0.001f) at_[k] = z;
            if (s != was_[k]) { was_[k] = s; want_[k] = mid_[k] = step_[k] = 0; } const float tn = tune[at_[k]].load(), f = tn > 0 ? std::min(80.0f, std::max(10.0f, tn * std::exp2(step_[k]))) : want_[k] > 0 ? want_[k] : fold(root[k].load()), am = s ? std::min(1.0f, std::pow(std::min(1.0f, amount[k].load() * 2), 0.6f)) : 0, open = z == at_[k] ? am : 0;
            if (f_[k] < 1) f_[k] = f;
            for (int i = 0; i < n; i++) {
                const float a = std::fabs(got_[k] ? x_[k][i] : 0.0f); e_[k] += (a - e_[k]) * (a > e_[k] ? up : dn);
                top_[k] = std::max(e_[k], top_[k] * (1 - 1 / (14.0f * 48000))); gate_[k] += (open - gate_[k]) * 0.0007f; f_[k] += (f - f_[k]) * 0.0008f;
                const float v = e_[k] / std::max(top_[k], 0.004f); sm_[k] += (v * std::sqrt(v) - sm_[k]) * 0.006f;      // against its own loudest: a quiet kalimba is felt as clearly as the sea
                ph_[k] += f_[k] / 48000; if (ph_[k] >= 1) ph_[k] -= 1;
                z_[at_[k]][i] += 0.8f * lv * gate_[k] * sm_[k] * std::sin(6.2831853f * ph_[k]);
            }
            got_[k] = false;
        }
        for (int z = 0; z < N; z++) { float h = 0; for (int k = 0; k < N; k++) if (at_[k] == z && src[k].load()) h = f_[k]; hz[z].store(h); }
        late = std::min(kRing - kMax - 1, std::max(0, late));
        for (int z = 0; z < N; z++) { for (int i = 0; i < n; i++) { ring_[z][(w_ + i) & (kRing - 1)] = z_[z][i]; z_[z][i] = ring_[z][(w_ + i - late) & (kRing - 1)]; } out[z] = z_[z]; }
        // the live player is not held back: what they play is heard at once, so it is felt at once
        if (guest_ || gLive_ > 0) {
            static const float gl[N] = {1000, 320, 130, 60, 20}, gh[N] = {8000, 1200, 420, 170, 75}, home[N] = {55, 55, 41.2f, 36.7f, 36.7f};
            if (guest_) gLive_ = 3 * 48000; else { gLive_ -= n; std::memset(gx_, 0, sizeof(float) * n); }
            for (int z = 0; z < N; z++) {
                const float a = 1 - std::exp(-6.2831853f * gl[z] / 48000), b = 1 - std::exp(-6.2831853f * gh[z] / 48000), tn = tune[z].load(), f = tn > 0 ? tn : home[z]; if (gf_[z] < 1) gf_[z] = f;
                for (int i = 0; i < n; i++) {
                    const float x = gx_[i]; gp_[z][0] += (x - gp_[z][0]) * a; gp_[z][1] += (x - gp_[z][1]) * b; const float y = std::fabs(gp_[z][1] - gp_[z][0]);
                    ge_[z] += (y - ge_[z]) * (y > ge_[z] ? up : dn); gt_[z] = std::max(ge_[z], gt_[z] * (1 - 1 / (14.0f * 48000)));
                    const float v = ge_[z] / std::max(gt_[z], 0.012f); gs_[z] += (v * std::sqrt(v) - gs_[z]) * 0.006f; gf_[z] += (f - gf_[z]) * 0.0008f;
                    gh_[z] += gf_[z] / 48000; if (gh_[z] >= 1) gh_[z] -= 1;
                    z_[z][i] += 0.65f * gs_[z] * std::sin(6.2831853f * gh_[z]);
                }
            }
            guest_ = false;
        }
        w_ += n; return true;
    }
private:
    float x_[N][kMax] = {{0}}, z_[N][kMax] = {{0}}, ring_[N][kRing] = {{0}}, p_[N][2] = {{0}}, e_[N] = {0}, top_[N] = {0}, sm_[N] = {0}, gate_[N] = {0}, f_[N] = {0}, want_[N] = {0}, ph_[N] = {0}, mid_[N] = {0}, step_[N] = {0};
    float gx_[kMax] = {0}, gp_[N][2] = {{0}}, ge_[N] = {0}, gt_[N] = {0}, gs_[N] = {0}, gf_[N] = {0}, gh_[N] = {0}; bool guest_ = false; int gLive_ = 0;
    int at_[N] = {0, 1, 2, 3, 4}, was_[N] = {0}; bool got_[N] = {false}; unsigned w_ = kRing;
};
