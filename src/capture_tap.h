// System-audio capture via CoreAudio process tap (macOS 14.4+).
// Taps the global stereo mix of everything playing (excluding this app,
// to avoid feeding our own output back in) into a lock-free ring.
#pragma once
#include <algorithm>
#include <atomic>
#include <string>
#include <vector>
#include "ringbuf.h"

class SystemTap {
public:
    bool start(StereoRing* ring);
    void stop();
    // true = AVA becomes the speaker: the source apps are silenced and AVA
    // re-plays the music itself (needed for the sync look-ahead on the
    // interface). false = just listen; the music is never touched.
    bool muteSources = false;
    // Follow one app alone (a bundle id, helpers included: "com.spotify.client").
    // Empty = everything playing on the Mac. Set while the tap is stopped.
    std::string onlyBundle;
    // that app has no sound open yet: nothing to tap until it plays
    std::atomic<bool> waiting{false};
    // the Mac's list of sounding apps changed: worth asking targetChanged()
    std::atomic<bool> procsChanged{false};
    // the app's audio processes are no longer the ones tapped (it opened,
    // quit, or restarted its sound). Off the main thread, like start().
    bool targetChanged();
    bool running() const { return running_.load(); }
    std::string lastError;
    std::atomic<float> inputPeak{0};
    double tapSampleRate = 48000.0;
    StereoRing* ring() { return ring_; }
    // The last 40 seconds heard, kept beside the live ring for anything that
    // wants to look back (learning a song, carrying on from it). Interleaved
    // stereo at tapSampleRate. histN counts every frame ever written.
    std::vector<float> hist;
    std::atomic<unsigned long long> histN{0};
    void histPush(const float* lr, int frames) {
        const size_t cap = hist.size() / 2;
        if (!cap) return;
        unsigned long long n = histN.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; i++, n++) { const size_t k = (size_t)(n % cap) * 2; hist[k] = lr[i * 2]; hist[k + 1] = lr[i * 2 + 1]; }
        histN.store(n, std::memory_order_release);
    }
    // the most recent `seconds` of it (less if less has been heard), oldest first
    std::vector<float> lastHeard(double seconds) const {
        std::vector<float> out;
        const size_t cap = hist.size() / 2;
        const unsigned long long n = histN.load(std::memory_order_acquire);
        size_t want = (size_t)(seconds * tapSampleRate);
        if (!cap || !n) return out;
        want = std::min(want, std::min(cap - 4096, (size_t)std::min<unsigned long long>(n, cap)));   // clear of what is being written
        out.resize(want * 2);
        for (size_t i = 0; i < want; i++) { const size_t k = (size_t)((n - want + i) % cap) * 2; out[i * 2] = hist[k]; out[i * 2 + 1] = hist[k + 1]; }
        return out;
    }

private:
    std::atomic<bool> running_{false};
    unsigned tapID_ = 0, aggID_ = 0;
    void* procID_ = nullptr;
    StereoRing* ring_ = nullptr;
    std::vector<unsigned> tapped_;   // the process objects the tap was built from
    friend struct TapTrampoline;
};
