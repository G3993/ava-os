// Output stage: enumerate CoreAudio output devices (your interface),
// run an AUHAL unit on the chosen device, pull tapped stereo from the ring,
// run the engine, and lay out channels:
//   ch1 L · ch2 R (passthrough of what you're playing)
//   ch3 HEAD · ch4 HEART · ch5 BELLY · ch6 ROOT · ch7 FEET
// Devices with fewer channels get a truncated map (stereo-only devices can
// optionally monitor the vibration bus mixed into L/R).
#pragma once
#include <cstdio>
#include <atomic>
#include <string>
#include <vector>
#include "ringbuf.h"
#include "engine.h"
#include "stem_player.h"
#include "bed_input.h"
#include "dsp.h"
#include "mic_fx.h"
#include "stem_rec.h"
#include "live_jam.h"
#include "jam_net.h"

struct OutDevice {
    unsigned id;
    std::string name;
    int channels;
    double sampleRate;
    // inputs only: how likely this is a mic someone plugged in to talk into —
    // 4 USB, 3 other hardware / Bluetooth, 2 built-in, 1 iPhone (Continuity) /
    // unknown, 0 virtual / aggregate
    int micRank = 0;
};

std::vector<OutDevice> listOutputDevices();
// the OS's current default output (what the user's music is playing through);
// 0 if unknown. On macOS the tap mutes the source apps, so a fresh install
// must play through this device or the music simply disappears.
unsigned defaultOutputDevice();

// hardware output volume scalars on a device (the knob between us and the
// DACs): average across settable elements, or -1 if the device exposes none
float deviceHwVolume(unsigned deviceID);
// push every settable output volume scalar to 1.0 and unmute all elements;
// returns true if the device exposed anything settable
bool maxDeviceHwVolume(unsigned deviceID);
// ask the device to run at `hz` (the engine and the system tap are 48 kHz;
// a 44.1k interface starves the tap ring → grainy sound). True if it now runs at hz.
bool setDeviceRate(unsigned deviceID, double hz);

class OutputUnit {
public:
    bool start(unsigned deviceID, Engine* engine, StereoRing* ring);
    void stop();
    bool running() const { return running_.load(); }
    std::string lastError;
    int activeChannels = 0;
    // per-device-channel output peak, post master/trim — what actually leaves
    // the interface toward each amp. Written on the audio thread with a slow
    // per-block decay; the health monitor reads them.
    static constexpr int kMaxCh = 16;
    std::atomic<float> chanPeak[kMaxCh];
    // channel finder: ping(c) plays a 0.9 s 55 Hz burst on device channel c
    // alone (bypasses zone routing) so an unknown amp/transducer can be
    // located by feel. <0 = idle. Cleared by the audio thread when done.
    std::atomic<int> pingChan{-1};
    // remote tones (the phone app): a steady sine on a device channel for a
    // while. Calling again on a sounding channel extends it without a click.
    std::atomic<int> toneLeft[kMaxCh] = {};
    std::atomic<float> toneHz[kMaxCh] = {};
    float tonePh_[kMaxCh] = {0}, toneEnv_[kMaxCh] = {0};
    void tone(int c, float seconds, float hz) {
        if (c < 0 || c >= kMaxCh) return;
        toneHz[c].store(hz < 10.0f ? 10.0f : hz > 400.0f ? 400.0f : hz);
        toneLeft[c].store((int)((seconds < 0.05f ? 0.05f : seconds > 60.0f ? 60.0f : seconds) * 48000.0f));
    }
    void stopTones() { for (int c = 0; c < kMaxCh; c++) if (toneLeft[c].load() > 1440) toneLeft[c].store(1440); }
    void ping(int c) { pingLeft_.store(43200); pingChan.store(c); fprintf(stderr, "[ping] device channel %d of %d\n", c + 1, activeChannels); }
    // optional second stereo ring (live input from the interface); summed
    // with the tap before the engine. Set by the app, may be null.
    StereoRing* inRing = nullptr;
    // optional: another computer's sound over a cable, mixed like the live input
    JamNet* net = nullptr;
    // optional: the same person through James's own app (Audio Link), which plays into the room by itself: taken from
    // that app alone, for the bed. linkInTap = the main capture hears that app too (so it is only needed over a piece)
    StereoRing* linkRing = nullptr; std::atomic<bool> linkOn{false}, linkInTap{true}; std::atomic<float> linkVol{1.0f}, linkPeak{0};
    // optional stem player: while it is active its stems replace the engine's
    // vibration and the tapped music (the engine still analyses the music)
    StemPlayer* player = nullptr;
    // optional: OmniSynth, played on the octagon. Heard at once beside whatever else plays, felt on the zone of each note
    struct OrbitSynth* orbits = nullptr;
    struct OmniSynth* omni = nullptr;
    // optional live bed input (a DAW over a multichannel device): while it
    // runs, its channels 1-2 are the music and 3-7 the zones it owns
    BedInput* bed = nullptr;
    // optional generated source (Magenta): while genRead returns true its
    // stereo is the music in place of the tap, and the live engine makes every
    // zone from it. Called on the audio thread; must never block.
    bool (*genRead)(void* ctx, float* L, float* R, int n) = nullptr;
    void* genCtx = nullptr;
    std::atomic<bool> songUnder{false};   // a song plays: the generated music joins it instead of taking its place
    std::atomic<bool> genLive{false};   // last block came from the generated source
    // optional, with a generated source (Create): loops of what it played are added to the room,
    // and it can be sent to a cue pair (headphones) instead of the room. The mic is kept there too.
    LiveJam* jam = nullptr;
    std::atomic<int> cueChanL{-1};      // the cue pair's first device channel (-1 = none)
    const float* cueL_ = nullptr;       // this block's cue signal (audio thread)
    const float* cueR_ = nullptr;
    // optional recorder: while it is on, the music and the five zones of every
    // authored / generated block are written out as a stem set
    StemRecorder* rec = nullptr;
    // the generated music's body mix: how much each zone gets (eased on the audio thread)
    struct ChannelFeel* chan = nullptr;      // one instrument a channel (channel_feel.h)
    std::atomic<float> genZone[NZONES]{{1.f}, {1.f}, {1.f}, {1.f}, {1.f}};
    float genZoneNow_[NZONES] = {1, 1, 1, 1, 1};
    // when authored zones (stems / DAW) and engine zones share the bed, the
    // authored ones are held back by the engine's look-ahead so all align
    dsp::DelayLine bedDelay_[NZONES];
    // live input goes to the ENGINE only by default (felt, not heard); on =
    // also heard on the stereo pair / music channels (the MIC button)
    std::atomic<bool> inToSpeakers{false};
    // effects on the live input (heard and felt) + body echo on the zones
    MicFx micFx;
    // MIC level ×0..2, on its own (the music has params.musicGain): what is
    // heard and what the engine turns into vibration
    std::atomic<float> micLevel{1.0f};
    float micG_ = 1.0f;   // audio thread: last block's gain (ramped)
    // the live input as heard (inToSpeakers): straight to the stereo pair /
    // music channels, never through the sync look-ahead — talking into a mic
    // has to come back instantly. Set per block by renderOutputBlock.
    const float* monL_ = nullptr;
    const float* monR_ = nullptr;
    // true when the capture path silences the source apps (macOS process
    // tap): on a plain stereo device we must then play the music ourselves.
    // WASAPI loopback (Windows) leaves the source audible, so false there.
    bool tapMutesSource = false;
    std::atomic<int> pingLeft_{0}; // samples remaining (audio thread owned)
    float pingPhase_ = 0;
    float circPhase_ = 0;   // circle bed: orbit angle
    float circBal_ = 0.5f;   // circle, SPATIAL: where the stereo image leans (0 right .. 1 left), smoothed
    // thermal guard state per device channel (zone channels only): running
    // mean-square (~45 s) and the gain currently applied. chanHeat = fraction
    // of the RMS budget (1.0 = at the limit) for the health monitor.
    std::atomic<float> chanHeat[kMaxCh];
    std::atomic<float> chanThermGain[kMaxCh];
    float heatMs_[kMaxCh] = {0};
    float thermG_[kMaxCh] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    // output peak limiter, every device channel, last thing before the DAC:
    // instant attack to a 0.98 ceiling, 150 ms release. chanLimRed = gain
    // reduction currently applied (0 = none, 0.5 = -6 dB) for the health monitor.
    std::atomic<float> chanLimRed[kMaxCh] = {};
    float clubHp_ = 0, clubLp1_ = 0, clubLp2_ = 0, clubFast_ = 0, clubSlow_ = 0, clubMax_ = 0, thPh_ = 0, thVel_ = 0;   // club: kick detector + thump voice
    int clubRefr_ = 0, thT_ = -1; float thEnv_ = 0, thFrom_ = 0, clubFol_ = 0;
    // club beat lock: once the kicks keep a steady tempo, pulses are started ahead of each beat so their peak lands on it
    long long clubClk_ = 0, clubBeat_ = 0, clubLastHit_ = 0; float clubP_ = 0, thAtk_ = 0.02f, clubVel_ = 0.8f; int clubConf_ = 0; bool clubFired_ = false;
    std::atomic<float> clubBpm{0};         // the tempo locked to (0 = not locked)
    const float* keyL_ = nullptr; const float* keyR_ = nullptr;   // what the engine hears (tap + live input), for the detectors in the mixer
    std::atomic<int> clubHits{0};          // kicks caught so far
    std::atomic<float> clubNow{0};         // the thump's level right now, for the screen
    float punFast_ = 0, punSlow_ = 0, punG_ = 1;   // punch: the bed's own level, now against its last couple of seconds
    std::atomic<float> punchNow{1};
    float momFast_ = 0, momSlow_ = 0, momM_ = 0;   // momentum: the music's energy lately against its longer run
    float momQuiet_ = 9.0f, momWarm_ = 0.0f;   // seconds of silence so far; seconds left of settling after the music comes back
    std::atomic<float> momentumNow{0};            // -1 easing .. +1 building (UI)
    float limG_[kMaxCh] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};

private:
    std::atomic<bool> running_{false};
    void* unit_ = nullptr; // AudioUnit
    Engine* engine_ = nullptr;
    StereoRing* ring_ = nullptr;
    friend struct OutTrampoline;
public:
    Engine* engine() { return engine_; }
    StereoRing* ring() { return ring_; }
};

// the whole per-block render, shared by both backends (audio_mix.cpp): pop the
// tap (kept `tapTarget` frames deep), add the live input, let a live DAW feed
// or a stem set take over the zones it brings, run the engine, lay out the
// device channels into dst. ch = device channels.
void renderOutputBlock(OutputUnit* self, Engine* eng, float* dst, int n, int ch, int tapTarget);
// shared mixer (audio_mix.cpp) used by every platform backend
// vibR: per-zone right-side signal for send 2 (STEREO mode) or null entries
void mixOutputBlock(OutputUnit* self, Engine* eng, const float* L, const float* R,
                    float* const* vib, const float* const* vibR, float* dst, int n, int ch);
