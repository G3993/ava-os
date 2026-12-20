// Apple Silicon. The audio callback supplies the clock, even with the mic off.
// Only the worker touches the Python socket. Open and close with playback quiescent.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

class Mrt3Stream {
public:
    ~Mrt3Stream() { close(); }
    bool open(const std::string& python, const std::string& script, std::string& error);
    void close();
    void start();
    void stop();
    void reset();
    void setStyle(const std::string& json);

    // Audio thread only. Replaces n dry 48 kHz frames with generated audio.
    // Returns false and writes silence during prefill or a gap.
    bool read(float* L, float* R, int n);
    std::atomic<float> frameMs{0}, ahead{0};
    std::atomic<int> dropped{0};
    std::atomic<bool> failed{false};

private:
    static constexpr int frames = 1920, capacity = 16;
    struct Block {
        uint64_t epoch;
        float lr[frames * 2];
    };
    // One producer and one consumer per queue. No third thread moves either cursor.
    struct Queue {
        Block blocks[capacity];
        std::atomic<uint64_t> head{0}, tail{0};
        Block& at(uint64_t i) { return blocks[i % capacity]; }
    } input_, output_;

    // Low bit = playing. A transport change invalidates queued and in-flight blocks.
    // High word counts explicit context resets, as distinct from a pause.
    std::atomic<uint64_t> epoch_{0};
    uint64_t audioEpoch_ = 0;
    int filled_ = 0, used_ = 0;
    bool primed_ = false;
    float fade_ = 0;

    void run();
    std::thread worker_;
    int fd_ = -1, child_ = -1;
    std::atomic<bool> exiting_{false};
    std::mutex styleLock_;
    std::string pendingStyle_;
};
