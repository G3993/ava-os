// Apple Silicon. The audio callback supplies the clock, even with the mic off.
// Only the worker touches the Python socket. Open and close with playback quiescent.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

// What Create needs of an MRT3 engine. Two of them: the Python worker below,
// and the native one (a2a_stream.h) built on Google's own audio-to-audio processor.
class Mrt3Backend {
public:
    virtual ~Mrt3Backend() {}
    // Blocking (the model loads). a, b: python + script, or library + Magenta home.
    virtual bool open(const std::string& a, const std::string& b, std::string& error) = 0;
    virtual void close() = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void reset() = 0;
    virtual void setStyle(const std::string& json) = 0;
    // 0 role (-2 as Create's drums switch says, -1 the model decides, 0..6) ·
    // 1 how much it takes its style from what it hears, 0..1 · 2 offset in ms
    virtual void setParam(int, float) {}
    virtual bool native() const { return false; }

    // Audio thread only. Replaces n dry 48 kHz frames with generated audio.
    // Returns false and writes silence during prefill or a gap.
    virtual bool read(float* L, float* R, int n) = 0;
    std::atomic<float> frameMs{0}, ahead{0};
    std::atomic<int> dropped{0};
    std::atomic<bool> failed{false};
};

class Mrt3Stream : public Mrt3Backend {
public:
    ~Mrt3Stream() override { close(); }
    bool open(const std::string& python, const std::string& script, std::string& error) override;
    void close() override;
    void start() override;
    void stop() override;
    void reset() override;
    void setStyle(const std::string& json) override;
    bool read(float* L, float* R, int n) override;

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
