// A video file as a visual: decoded by the system (AVFoundation) into a GL
// texture, played silently between an in point and an out point, looping or once.
#pragma once
#include <string>
#include <vector>
#include "glplat.h"

class VideoSrc {
public:
    ~VideoSrc() { close(); }
    bool open(const std::string& path);      // false: err says why
    void close();
    bool isOpen() const { return impl_ != nullptr; }
    void update();                           // once a frame, GL context current: newest picture into the texture, keeps to the trim
    GLuint texture() const { return tex_; }  // rows top first (the way the file has them); 0 until the first picture arrives
    int w = 0, h = 0;
    double duration = 0;                     // seconds
    double inSec = 0, outSec = 0;            // the part that plays (outSec 0 = to the end)
    bool loop = true;
    double pos() const;                      // where it is now, seconds
    void seek(double sec);                   // show this moment (exact)
    void setPaused(bool p);
    bool paused() const { return paused_; }
    std::string err;
private:
    void* impl_ = nullptr;
    GLuint tex_ = 0;
    bool paused_ = false, ended_ = false;
};

// a still from a video, tw x th RGB, rows bottom first (GL order); false when it cannot be read
bool videoStill(const std::string& path, double sec, int tw, int th, std::vector<unsigned char>& rgb, double* duration);
