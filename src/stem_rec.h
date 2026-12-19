// AVA OS — stem recorder: writes what the bed is playing as a full set the
// Play tab loads back, one file per channel in the ADAM SETS naming
// (docs/AVA-STEM-SPEC.md):
//   <name>_ch1+2_hp.wav (stereo music) · _ch3_HEAD · _ch4_HEART · _ch5_BELLY
//   · _ch6_ROOT · _ch7_FEET (mono), 48 kHz 32-bit float.
// The audio thread pushes blocks into a ring and never blocks; a writer thread
// drains the ring to disk as it goes, so a long take costs no memory.
// The zones are taken where a stem set's zones enter the mixer (before the
// per-zone trim and the master), so a recorded set plays back as it was felt.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

class StemRecorder {
public:
    static constexpr int kCh = 7;                       // music L R + five zones
    static constexpr int kFiles = 6;
    static constexpr long kRing = 48000 * 4;            // frames the writer may fall behind
    static constexpr long kMaxFrames = 60L * 60 * 48000;   // an hour, then it stops taking more

    ~StemRecorder() { stop(); }
    bool on() const { return on_.load(std::memory_order_relaxed); }
    double seconds() const { return frames_.load(std::memory_order_relaxed) / 48000.0; }
    long lost() const { return lost_.load(std::memory_order_relaxed); }   // frames dropped because the disk fell behind

    bool start(const std::string& folder, const std::string& name) {
        if (on_.load()) return false;
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        static const char* kSuffix[kFiles] = {"_ch1+2_hp", "_ch3_HEAD", "_ch4_HEART", "_ch5_BELLY", "_ch6_ROOT", "_ch7_FEET"};
        for (int k = 0; k < kFiles; k++) {
            path_[k] = folder + "/" + name + kSuffix[k] + ".wav";
            f_[k] = fopen(path_[k].c_str(), "wb");
            if (!f_[k]) { for (int j = 0; j < k; j++) { fclose(f_[j]); f_[j] = nullptr; std::filesystem::remove(path_[j], ec); } return false; }
            header(f_[k], k == 0 ? 2 : 1, 0);
        }
        folder_ = folder;
        ring_.assign((size_t)kRing * kCh, 0.0f);
        w_.store(0); r_.store(0); frames_.store(0); lost_.store(0);
        run_.store(true);
        writer_ = std::thread([this] { drain(); });
        on_.store(true);
        return true;
    }

    // audio thread: one block of the music and the five zones
    void push(const float* L, const float* R, const float* const* z, int n) {
        if (!on_.load(std::memory_order_relaxed)) return;
        const long w = w_.load(std::memory_order_relaxed), r = r_.load(std::memory_order_acquire);
        if (frames_.load(std::memory_order_relaxed) + n > kMaxFrames) return;
        if (kRing - (w - r) < n) { lost_.fetch_add(n, std::memory_order_relaxed); return; }
        for (int i = 0; i < n; i++) {
            float* p = &ring_[(size_t)((w + i) % kRing) * kCh];
            p[0] = L[i]; p[1] = R[i];
            for (int k = 0; k < 5; k++) p[2 + k] = z[k][i];
        }
        w_.store(w + n, std::memory_order_release);
        frames_.fetch_add(n, std::memory_order_relaxed);
    }

    // finishes the files; returns the folder, or "" when the take was under a second (nothing kept)
    std::string stop() {
        if (!on_.load()) return "";
        on_.store(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));   // a block already being pushed lands first
        run_.store(false);
        if (writer_.joinable()) writer_.join();
        const long n = frames_.load();
        std::error_code ec;
        for (int k = 0; k < kFiles; k++) {
            if (!f_[k]) continue;
            fseek(f_[k], 0, SEEK_SET);
            header(f_[k], k == 0 ? 2 : 1, n);
            fclose(f_[k]); f_[k] = nullptr;
            if (n < 48000) std::filesystem::remove(path_[k], ec);
        }
        if (n < 48000) { std::filesystem::remove(folder_, ec); return ""; }
        return folder_;
    }

private:
    static void header(FILE* f, int ch, long frames) {
        const unsigned bytes = (unsigned)(frames * ch * 4), riff = 36 + bytes, rate = 48000, brate = 48000u * ch * 4, fmtLen = 16;
        const unsigned short fmt = 3, c = (unsigned short)ch, align = (unsigned short)(ch * 4), bits = 32;   // 3 = IEEE float
        fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
        fwrite(&fmt, 2, 1, f); fwrite(&c, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&brate, 4, 1, f);
        fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
    }
    void drain() {
        std::vector<float> st, mono[5];
        for (;;) {
            const long r = r_.load(std::memory_order_relaxed), w = w_.load(std::memory_order_acquire);
            const long n = w - r;
            if (n <= 0) {
                if (!run_.load()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            st.resize((size_t)n * 2);
            for (auto& m : mono) m.resize((size_t)n);
            for (long i = 0; i < n; i++) {
                const float* p = &ring_[(size_t)((r + i) % kRing) * kCh];
                st[(size_t)i * 2] = p[0]; st[(size_t)i * 2 + 1] = p[1];
                for (int k = 0; k < 5; k++) mono[k][(size_t)i] = p[2 + k];
            }
            fwrite(st.data(), 4, (size_t)n * 2, f_[0]);
            for (int k = 0; k < 5; k++) fwrite(mono[k].data(), 4, (size_t)n, f_[1 + k]);
            r_.store(r + n, std::memory_order_release);
        }
    }
    std::vector<float> ring_;
    std::atomic<long> w_{0}, r_{0}, frames_{0}, lost_{0};
    std::atomic<bool> on_{false}, run_{false};
    std::thread writer_;
    FILE* f_[kFiles] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    std::string path_[kFiles], folder_;
};
