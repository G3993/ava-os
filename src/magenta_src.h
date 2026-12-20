// AVA OS — Magenta: Google's Magenta RealTime 2 running inside the app as a
// music source. The model writes an endless piece from six sources blended
// together: recordings it has listened to (Whale Song, Fire Cleanse…) and
// text descriptions. Its stereo replaces the tapped music, so the live engine
// turns it into the bed's five zones like any other track.
//
// The model itself lives in libava_magenta.dylib (magenta/ in this repo, built
// inside the Magenta RealTime tree) and is loaded at run time: without the
// library or the weights the panel says what is missing and nothing else in
// the app changes. Apple Silicon only.
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class LiveJam;
class Mrt3Backend;

class MagentaSrc {
public:
    static constexpr int kSlots = 6;
    static constexpr int kEmb = 768;
    enum State { Off = 0, Loading = 1, Ready = 2, Failed = 3 };

    struct Slot {
        char text[160] = {0};      // a description, when the slot is not a recording
        std::string preset;        // id of the recording it holds ("" = text)
        std::string label;         // the recording's name
        float w = 0.0f;            // where the fader is now (glides to target)
        float target = 0.0f;
        // where the sound sits in the sound space, each -1 .. 1 (0 0 0 = the plain instrument):
        // x dark to bright · y still to moving · z close and organic to vast and electronic
        float pos[3] = {0.0f, 0.0f, 0.0f};
        int artic = -1;            // how it is played: -1 as it comes · 0 bow · 1 pluck · 2 strike · 3 swell · 4 glide
        float rot = 0.0f;          // its lean turned by this much (radians) ...
        int rotAxis = 0;           // ... about: 0 the upright axis · 1 the level axis · 2 the diagonal
        // an instrument you built: its sound is two sounds melted together
        // (text / the recording is the first, text2 the second, mix how far towards the second)
        char text2[160] = {0};
        float mix = 0.5f;
        char name[28] = {0};       // what you called it ("" = named after its sound)
        // when it sounds: 0 always · 1 while a pad or a key is held · 2 in slow waves by itself
        int play = 0;
        bool leaving = false;      // fading out: the slot empties itself when it has gone quiet
    };
    static constexpr int kPlay = 3;
    bool touch = false;            // a pad or a key is held right now (set every frame by the app)
    float wavesSec = 28.0f;        // one wave of a "waves" instrument, in and out
    float playGain(int i) const { return i >= 0 && i < kSlots ? playG_[i] : 0.0f; }
    void remove(int i);            // fade the instrument out, then empty its slot
    void rebase(int i);            // its sounds or its mix changed: glide to the new sound
    static constexpr int kArtic = 5;
    float lean[3] = {0.0f, 0.0f, 0.0f};   // added to every instrument: the journey's curve pushes intensity with it
    static void spin(int axis, float ang, const float* in, float* out);
    Slot slots[kSlots];

    // feel
    float chaos = 1.1f;            // sampling temperature
    float followStyle = 3.0f;      // how hard it holds to the sources
    float followNotes = 4.0f;      // how hard it holds to the notes being played
    float levelDb = 0.0f;
    // a slow leveller on what the model writes: its quiet pieces come out 20-40 dB
    // under full scale, which is silence on a small speaker. Lifts toward about
    // -12 dB over a few seconds, by 16 dB at the most, and never turns anything down.
    bool autoLevel = true;
    float agcMs_ = 0.0f, agcGain_ = 1.0f;
    // the music taken apart, for the picture of it: nine bands from the lowest to the highest (each 0 .. 1),
    // how hard each is striking right now (0 .. 1), and how wide the stereo is (0 .. 1)
    static constexpr int kBands = 9;
    std::atomic<float> band[kBands] = {}, bandHit[kBands] = {}, side{0.0f};
    // Spotify steers the piece: every instrument leans towards the style of a learned song by this much (0 = not at all)
    float infl = 0.0f;
    std::string inflId;            // the learned song it leans towards ("" = none yet)
    void setInfluence(const std::string& presetId);
    // the key the music is held to, so an instrument in that key can play along:
    // key -1 = free, else the tonic (0 = C .. 11 = B); mode = which scale on that tonic
    int key = -1, mode = 0;
    static constexpr int kModes = 7;
    static const char* modeName(int m) { static const char* n[kModes] = {"major", "minor", "dorian", "mixolydian", "lydian", "phrygian", "harmonic minor"}; return n[m < 0 || m >= kModes ? 0 : m]; }
    static int modeMask(int m) {          // bit i set = i semitones above the tonic is in the scale
        static const int k[kModes] = {0xAB5, 0x5AD, 0x6AD, 0x6B5, 0xAD5, 0x5AB, 0x9AD};
        return k[m < 0 || m >= kModes ? 0 : m];
    }
    int keyVoicing = 1;            // which notes hold the key: 0 tonic and fifth · 1 the tonic chord · 2 the whole scale
    // the sound grid: how far its edge pulls the sound, and how quickly the sound follows a move (seconds)
    float reach = 0.6f, followSec = 0.5f;
    float viewTilt = 0.60f, viewDepth = 4.2f;      // how the grid is looked at (the panel only)
    // feel the form: the body lies through the picture of the music (head at the top, feet at the bottom) and
    // every zone is as strong as the form reaches towards it. feelTurn = which side of the form the body lies on
    // (radians), feelDepth = how much of it is felt (0 = every zone alike).
    bool feel = false; float feelTurn = 0.0f, feelDepth = 0.7f;
    float shDeg = 6.0f;            // the picture's finest detail: the highest degree of spherical harmonic in the sum
    std::atomic<float> rawDb{-120.0f}, gainDb{0.0f};   // what the model wrote, and what the leveller adds (for the panel and the log)
    // how loud the journey is right now, 0..1 (the composer's JOURNEY curve): the
    // levelled music is scaled by it, so a low point is quiet and a peak is full
    std::atomic<float> journeyLevel{1.0f};
    float journeyNow_ = 1.0f;
    bool drums = true;
    bool gate = false;             // silent unless a note is held
    float glideSec = 6.0f;         // how long a scene takes to arrive
    // a changed instrument, mood or shape is not switched: the old sound melts into
    // the new one over this long, so the music crosses over without a jump
    float blendSec = 8.0f;

    // the sound space: every instrument is the plain instrument (the centre) plus
    // three directions it can lean in, like the first-order parts of a sound field
    // in ambisonics (W + X Y Z). Turning the space turns every instrument's lean
    // together, the way a sound field is rotated: who leans where changes, how far
    // apart they are does not.
    float yaw = 0.0f, pitch = 0.0f;   // radians
    float turn = 0.0f;                // degrees a second it turns by itself while playing
    bool hasSpace() const { return axesOk_; }
    bool articulations() const { return articOk_; }
    bool shapes(int i) const { return axesOk_ && i >= 0 && i < kSlots && hasBase_[i]; }
    void spaceMatrix(float m[9]) const;                       // the turn, row-major
    void placed(int i, float out[3]) const;                   // slot i after the turn: what is heard

    ~MagentaSrc();
    bool mrt3() const { return mrt3_; }
    bool mrt3Native() const { return native_; }      // Google's own engine in this process, not the Python worker
    // 0 role (-2 follows the drums switch, -1 the model decides, 0..6) · 1 mirror 0..1 · 2 offset ms
    void mrt3Param(int id, float v);
    const std::string& python() const { return python_; }
    std::string workerPath(const char* name) const;
    const LiveJam* mic = nullptr;
    std::atomic<bool> guide{false};
    // where things live; `why` says what is missing
    bool installed(std::string* why = nullptr);
    void setDirs(const std::string& appSupportMagenta);   // presets + the library

    int state() const { return state_.load(); }
    std::string status();          // one line for the panel
    void power(bool on);           // on: loads the model on a worker (seconds)
    bool playing() const { return playing_.load(); }
    void play();
    void pause();
    void restart();                // back to the start of the context, no click

    // sources
    struct Preset { std::string id, name; bool hasPassage = false; bool spotify = false; };
    std::vector<Preset> presets;   // recordings found on disk
    void scanPresets();
    void slotRecording(int slot, const std::string& presetId);   // "" = back to text
    void commitPrompts();          // texts or recordings changed
    void setTargets(const float* w, int n);   // a scene: faders glide there
    // let the model listen to a recording's strongest passage and continue from it
    void continueFrom(const std::string& presetId);
    // the same from any audio file of your own (WAV, AIFF, MP3, M4A, FLAC): its
    // loudest 24 seconds are played into the model
    void continueFromFile(const std::string& path);
    bool listening() const { return listening_.load(); }

    // Learn a song from sound that was just heard (48 kHz interleaved stereo,
    // 10 to 40 seconds of it): its style becomes a recording called `name`, kept
    // for good and blendable like a journey's song. The sound itself is only
    // held while the app is open (to carry on from), never written to disk.
    // slot >= 0 puts it on that instrument. With `jam` the model also listens to
    // the passage, carries on from it and starts playing by itself.
    // False when the model is not ready, is busy, or cannot do this.
    bool canLearn() const;
    // prefix: "sp_" a song from Spotify, "mic_" a phrase played into the mic
    bool learn(const std::string& name, std::vector<float> stereo48k, int slot, bool jam, const char* prefix = "sp_");
    std::string takeLearned();     // UI thread: the id of a song that has just been learned ("" = none), once
    bool takeJammed();             // UI thread: a jam has just started playing, once
    std::string learnMsg;          // why the last learn did not work ("" = it did)
    bool hasPassage(const std::string& id);

    // playing
    void note(int n, bool on);
    void allNotesOff();
    int heldNotes() const { return held_.load(); }

    void tick(float dt);           // UI thread, every frame: glides, pushes changes
    void save();
    void load();
    bool noSave = false;           // a test run: leave the saved session alone

    // audio thread (OutputUnit::genRead)
    static bool readCb(void* self, float* L, float* R, int n);
    std::atomic<float> peak{0.0f};
    std::string fileMsg;           // why the last "continue from a file" did not work ("" = it did)
    float frameMs = 0; int dropped = 0, enc = 0;   // refreshed by tick()
    float ahead = 0;               // seconds of sound held ahead of what is heard

private:
    bool openLib();
    std::string python_, lastStyle_, a2aLib_;
    bool mrt3_ = false, native_ = false;
    float mrt3P_[3] = {-2.0f, 0.0f, 60.0f};
    Mrt3Backend* stream_ = nullptr;
    void pushMrt3(float dt);
    void pushParams();
    void pushWeights();
    void loadAxes();
    void loadBase(int i);
    void pushSpace(bool force, float dt);
    bool styleOf(const char* text, const std::string& preset, std::vector<float>& out);
    std::vector<float> axis_[3], base_[kSlots], sent_[kSlots];
    bool sentOk_[kSlots] = {false}, moving_[kSlots] = {false};
    float crossT_[kSlots] = {0};
    int keySent_ = -2, modeSent_ = -1, voiceSent_ = -1; bool keyNote_[128] = {false};
    void pushKey();
    std::vector<float> inflEmb_; bool inflOk_ = false;
    float bLp_[kBands] = {0}, bEnv_[kBands] = {0}, bSlow_[kBands] = {0}, sideEnv_ = 0;       // seconds left of a slow crossover to a new sound
    float playG_[kSlots] = {1, 1, 1, 1, 1, 1}, wavT_ = 0.0f;
    bool axesOk_ = false, hasBase_[kSlots] = {false}, haveNw_ = false, baseStale_ = true;
    float lastP_[kSlots][3] = {{0}}, nw_[kSlots] = {0};
    std::vector<float> artic_[kArtic];
    bool articOk_ = false;
    int lastArt_[kSlots] = {-1, -1, -1, -1, -1, -1};
    std::string dir_;
    void* lib_ = nullptr;
    void* h_ = nullptr;            // AvaMrt*
    std::atomic<int> state_{Off};
    std::atomic<bool> playing_{false}, listening_{false}, inRead_{false};
    std::atomic<int> held_{0};
    bool noteOn_[128] = {false};
    std::mutex learnMx_;
    std::vector<std::pair<std::string, std::vector<float>>> passages_;   // songs heard this session: id, their last 24 s
    std::string learnedId_; int learnedSlot_ = -1;
    std::atomic<bool> jammed_{false};
    std::string msg_;
    std::thread worker_;
    float refreshT_ = 0;
    std::string lastText_[kSlots]; bool textsSent_ = false;
    float pushT_ = 0, lastChaos_ = -1, lastFs_ = -1, lastFn_ = -1, lastDb_ = 99;
    int lastDrums_ = -1, lastGate_ = -1;
    float lastW_[kSlots] = {-1, -1, -1, -1, -1, -1};
    bool wantCommit_ = false;
    bool textEmb_[kSlots] = {false};   // the slot was given a ready-made style for its description
    int dropBase_ = -1;            // the library's gap count when play was pressed
};
