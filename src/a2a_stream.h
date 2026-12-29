// MRT3 inside the app: Google's audio-to-audio processor (the engine of their
// own "MRT3 - Hello A2A" app) behind libava_a2a.dylib (magenta/ava_a2a.h).
// The model runs in this process on its own thread; the audio callback only
// moves sound in and out of its rings. Styles are made on a third thread.
#pragma once

#include "mrt3_stream.h"

#include <condition_variable>
#include <map>
#include <vector>

class A2aStream : public Mrt3Backend {
public:
    ~A2aStream() override { close(); }
    bool open(const std::string& library, const std::string& magentaHome, std::string& error) override;
    void close() override;
    void start() override;
    void stop() override;
    void reset() override;
    void setStyle(const std::string& json) override;
    void setParam(int id, float v) override;
    bool native() const override { return true; }
    bool read(float* L, float* R, int n) override;

private:
    void run();
    void* lib_ = nullptr;
    void* h_ = nullptr;
    std::thread worker_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::string pending_;
    bool wantReset_ = false, exiting_ = false;
    std::atomic<int> role_{-2};
    std::atomic<bool> playing_{false}, primed_{false};
    std::map<std::string, std::vector<float>> texts_;   // descriptions already turned into styles
    int resyncs0_ = 0, gaps_ = 0;
};
