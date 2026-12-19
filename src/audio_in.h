// Live input: pull channels from an input device (the interface's inputs,
// or the Mac's / PC's mic) and feed them to the engine alongside the
// system-audio tap. Capture is per platform (macOS AUHAL in audio_in.mm,
// miniaudio/WASAPI in audio_win.cpp); the per-block channel pick, gain,
// clip/loop guard and metering are shared (audio_in_common.cpp).
#pragma once
#include <atomic>
#include <string>
#include <vector>
#include "ringbuf.h"
#include "audio_out.h"
#include "bed_input.h"

// every CoreAudio device with input channels (name, channel count, rate)
std::vector<OutDevice> listInputDevices();
// the OS's current default input (the Mac's mic unless the user chose
// otherwise); 0 if unknown
unsigned defaultInputDevice();
// macOS microphone privacy: 0 = not asked yet, 1 = denied/restricted, 2 = allowed.
// Every audio input (an interface too) runs through this permission; when
// it is denied CoreAudio hands back silence without an error.
int micAuthStatus();
void micRequestAccess();

class InputUnit {
public:
    bool start(unsigned deviceID, StereoRing* ring);
    void stop();
    bool running() const { return running_.load(); }
    std::string lastError;
    int deviceChannels = 0;
    // which interface inputs go to L and R (0-based; same channel = mono)
    std::atomic<int> chanL{0}, chanR{0};
    std::atomic<float> gateThresh{0.05f};   // 0 = gate off;   // below ~500 Hz, a level this high always opens the gate (-26 dB)
    std::atomic<float> humHz{0.0f};       // mains hum removal: 60 or 50 notches that note and its first overtones out of the line; 0 = off
    std::atomic<float> humDbg[8];         // how much of the line sits at 50, 60, 100, 120, 180, 240 Hz, and at 75 and 90 for comparison (rms)
    std::atomic<float> chRmsDbg[16];      // every input of the device (rms over the same second), to find which one the music is on
    std::atomic<float> totalDbg{0};       // the whole line (rms), over the same second
    std::atomic<float> gateOpen{0};   // the noise gate, 0 shut .. 1 open
    std::atomic<float> rawPeakDbg{0}, lowPeakDbg{0}, floorDbg{0}, openAtDbg{0};   // the interface's own level, whole band and below ~500 Hz
    std::atomic<float> gain{1.0f};
    std::atomic<float> peak{0.0f};   // post-gain, post-guard: what the engine sees
    std::atomic<long>  cbCount{0};   // diagnostics: input callbacks seen, last AudioUnitRender status
    std::atomic<int>   lastErr{0};
    double hwRate = 0;               // the device's own input sample rate
    // input guard (audio thread): a source that sits at full scale for more
    // than ~250 ms is either clipping the interface or feeding back through
    // us (interface out → mixer → interface in). Each time that happens the
    // guard pulls the input down 6 dB (floor -36 dB); once the input has
    // been quiet for a while it eases back up 1 dB at a time. autoTrim is
    // the factor currently applied (1 = none); clipHold > 0 while the raw
    // input has hit full scale in the last ~1.5 s (UI "CLIP" flag).
    // The guard listens to the interface itself (before GAIN): only a signal
    // that is already at full scale coming out of the interface — a preamp
    // set too hot, or feedback — trips it. clipHold is that flag.
    std::atomic<float> autoTrim{1.0f};
    std::atomic<float> clipHold{0.0f};
    float trim_ = 1.0f, trimTarget_ = 1.0f, hotSec_ = 0, coolSec_ = 0;
    double chSq_[16] = {}; int followSec_ = 0;
    double gz1_[8] = {}, gz2_[8] = {}, gzSq_ = 0; int gzN_ = 0;   // one-second tone detectors on the raw line
    float nHz_ = -1.0f, nb0_[4] = {}, nb1_[4] = {}, nb2_[4] = {}, na1_[4] = {}, na2_[4] = {}, nz_[2][4][2] = {};   // hum notches
    float gateG_ = 0.0f, gateHold_ = 0.0f, gateLp1_ = 0.0f, gateLp2_ = 0.0f, gateSlow_ = 0.0f, gateFloor_ = 0.0125f, gateWarm_ = 0.0f, gateCap_ = -1.0f, dbgRaw_ = 0.0f, dbgLow_ = 0.0f;   // noise gate: an idle line (hiss, hum) is silence
    // limiter after GAIN and the guard: instant attack, 100 ms release, so
    // turning GAIN up can never clip — peaks are held at limitCeil (linear).
    // limitRed = reduction in dB right now (UI); hotPeak = loudest post-GAIN
    // peak of the last few seconds, for the FIT button.
    std::atomic<float> limitCeil{0.89f};
    std::atomic<float> limitRed{0.0f};
    std::atomic<float> hotPeak{0.0f};
    float limG_ = 1.0f, hotPk_ = 0;
    StereoRing* ring() { return ring_; }
    // audio thread, both platforms: interleaved float frames of `ch`
    // channels → L/R pick, gain, guard, peak, into the ring
    void processBlock(const float* interleaved, int ch, int nFrames);
    void* unit_ = nullptr;
    std::vector<float> scratch_;
    // capture runs at the device's own rate (AUHAL input cannot convert);
    // blocks are brought to 48 kHz here (see resampleTo48k in audio_in.mm)
    double rsPos_ = 0;
    std::vector<float> rsPrev_, rsOut_;
private:
    std::atomic<bool> running_{false};
    StereoRing* ring_ = nullptr;
};
