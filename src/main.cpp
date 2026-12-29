// AVA OS — live system-audio vibroacoustic engine
// UI closely mirrors the AVA octagon control surface:
// left octagon visualization, right glass panel with preset tabs,
// master waveform, and five zone slider columns.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>
#include <map>
#include <array>
#include <regex>
#include <algorithm>
#include <thread>
#include <mutex>
#include <chrono>
#if defined(__APPLE__) && defined(__arm64__)
#include <future>
#include <nlohmann/json.hpp>
#endif
#include <csignal>
#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "engine.h"
#include "capture_tap.h"
#include "audio_out.h"
#include "omni_synth.h"
#include "orbit_synth.h"
#include "air_out.h"
#include "stem_player.h"
#include "magenta_src.h"
#include "file_dialog.h"
#include "audio_in.h"
#include "spotify.h"
#ifdef __APPLE__
#include <CoreAudio/CoreAudio.h>
#endif
#include "shaderhost.h"
#include "sound_canvas.h"
#include <deque>
#include <map>
#include "video_src.h"
#include "icon_mark.h"
#ifdef __APPLE__
#include "midi_in.h"
#include "midi_out.h"
#endif

// ─────────────────────────────────────────────────────────────────────────
// Self-test (no UI): prove the engine synthesizes and the tap gets signal
// ─────────────────────────────────────────────────────────────────────────
static int runSelfTest();
static int runAppTapTest(const char* bundle, float secs);

#ifndef TEMPLE_SELFTEST_ONLY
#include "imgui.h"
#include "imgui_internal.h"
#include "floaters_anim.h"
#include "figures_path.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

// ── app state ──
static Engine gEngine;
static SystemTap gTap;
static OutputUnit gOut;
static StereoRing gRing;
static StemPlayer gPlayer;      // authored multichannel sets (stems) played straight to the bed
static BedInput gBed;           // live set from a DAW over a multichannel device
static std::string gBedMsg;
static MagentaSrc gMagenta;     // Magenta RealTime 2 or 3 (Artifact > Create)
static LiveJam gJam;            // Create, playing along: the mic kept for its pitch and phrases, loops, the cue pair
static StemRecorder gRec;       // Create > record: the music and the five zones, as a set for Play
static std::string gPlayerMsg;  // last load result for the Play tab
static StereoRing gInRing;   // live input from the interface (guitar, mic…)
static InputUnit gIn;
static JamNet gJamNet;           // the other computer's sound over the USB-C cable
static bool gInOn = true;   // on by default: input 1 (the guitar jack) feeds the engine
static std::vector<OutDevice> gDevices;
static int gSelDevice = -1;
static int gActiveTab = 0;
static int gMode = 0;        // right card: 0 Audio · 1 Visual · 2 Artifact · 3 OmniSynth, 4 Orbits (pages of Artifact)
static bool gMini = false;   // floating always-on-top octagon
static int gArtifactTab = 3; // Artifact opens on Create (3); 0 Tune · 1 Sounds · 2 Play (stem sets + live DAW)
static float gZoneSlider[NZONES] = {0.65f, 0.6f, 0.8f, 0.75f, 0.75f};
static float gEdgeFade = 0.0f; // vignette on the shader/projector output
static float gMasterVol = 1.0f;
static bool gPlaying = false;
static ShaderHost gShaders;
static std::vector<GLFWwindow*> gExtWins;   // projector outputs, one window per screen
static float gShaderReact = 0.7f;           // universal audio activity for every shader (0 = still, 2 = wild)
static int   gOctStyle = 0;                 // the body on the left: 0 filled glass · 1 outlines · 2 hidden
static bool  gHidePreviews = false;         // Display: no shader preview card
static double gShaderT0 = 0;
// single "Balance" control drives grounding/uplift (all presets are complementary)
static std::atomic<float> gBalance{0.5f};
static ImFont* gFontSmall = nullptr;
static ImFont* gFontBig = nullptr;      // 26: the question on Create, the BPM

// inset a convex polygon by a fixed pixel margin (equal padding on every edge)
static void insetConvexPoly(const ImVec2* p, int n, float g, ImVec2* out) {
    ImVec2 c(0, 0);
    for (int i = 0; i < n; i++) { c.x += p[i].x; c.y += p[i].y; }
    c.x /= n; c.y /= n;
    struct L { float a, b, d; };
    static thread_local std::vector<L> ls;
    ls.resize(n);
    for (int i = 0; i < n; i++) {
        ImVec2 A = p[i], B = p[(i + 1) % n];
        float dx = B.x - A.x, dy = B.y - A.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-4f) len = 1e-4f;
        float nx = dy / len, ny = -dx / len;                 // edge normal
        if ((c.x - A.x) * nx + (c.y - A.y) * ny < 0) { nx = -nx; ny = -ny; } // inward
        ls[i] = {nx, ny, nx * (A.x + nx * g) + ny * (A.y + ny * g)};
    }
    for (int i = 0; i < n; i++) {
        const L& l1 = ls[(i + n - 1) % n];
        const L& l2 = ls[i];
        float det = l1.a * l2.b - l2.a * l1.b;
        if (std::fabs(det) < 1e-6f) { out[i] = p[i]; continue; }
        out[i].x = (l1.d * l2.b - l2.d * l1.b) / det;
        out[i].y = (l1.a * l2.d - l2.a * l1.d) / det;
    }
}

static const char* kZoneNames[NZONES] = {"HEAD", "HEART", "BELLY", "BUTT", "FEET"};
// the strip: five invitations, each one a preset; every other preset lives
// behind the chevron at the strip's right end
static const char* kTabNames[5] = {"Settle", "Heal", "Breathe", "Energize", "Create"};
static const int kTabPreset[5] = {7, 8, 9, 3, 4}; // Calm, Heal, Breathe, Energize, Peak
static_assert(sizeof(kPresetCaption) / sizeof(kPresetCaption[0]) == kNumPresets, "one caption per preset");
static int gActivePreset = 7;                     // index into kPresets (the strip or the menu)
static const char* kKeyNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

static ImU32 W(float a) { return IM_COL32(255, 255, 255, (int)(a * 255)); }
// SWEEP filter moved from MIDI (audio-rate CCs): saved lazily by the UI loop
static bool gSweepDirty = false;

static void applyPresetTuning(int t);   // defined after the tunings table
static void applyPreset(int p) {
    const Preset& pr = kPresets[p];
    gActivePreset = p;
    gEngine.params.intensity.store(pr.intensity);
    gEngine.params.grounding.store(pr.grounding);
    gEngine.params.uplift.store(pr.uplift);
    gEngine.params.brainwave.store((int)pr.brainwave);
    gEngine.params.bodyFlow.store(pr.bodyFlow);
    gEngine.params.waveWarmth.store(pr.warmth);
    gEngine.params.subDepth.store(pr.subDepth);
    gBalance.store(pr.uplift);
    float auto5[NZONES] = {0.5f + pr.uplift * 0.5f, 0.5f + pr.uplift * 0.3f, 0.8f,
                           0.5f + pr.grounding * 0.5f, 0.5f + pr.grounding * 0.5f};
    if (pr.heartLevel >= 0) auto5[HEART] = pr.heartLevel;
    if (pr.bellyLevel >= 0) auto5[BELLY] = pr.bellyLevel;
    for (int z = 0; z < NZONES; z++) {
        gZoneSlider[z] = auto5[z];
        gEngine.params.zoneLevel[z].store(auto5[z]);
    }
    gEngine.params.pacerHz.store(pr.pacerHz);
    gEngine.params.pacerDepth.store(pr.pacerDepth);
    applyPresetTuning(pr.tuning);
}

#ifdef __APPLE__
extern "C" bool macWindowIsFullscreen(GLFWwindow*);
extern "C" void macWindowExitFullscreen(GLFWwindow*);

#include <mach-o/dyld.h>
#include <libgen.h>
#include <sys/stat.h>
// bundled Resources/shaders when present, else the dev checkout
static std::string shaderLibraryDir() {
    char exe[2048];
    uint32_t sz = sizeof(exe);
    if (_NSGetExecutablePath(exe, &sz) == 0) {
        std::string dir = dirname(exe);
        std::string bundled = dir + "/../Resources/shaders";
        struct stat st{};
        if (stat((bundled + "/manifest.json").c_str(), &st) == 0) return bundled;
    }
    return "/Users/lu/ShaderClaw3/shaders";
}
#else
// Windows: GLFW covers fullscreen state; the Cocoa green-button case is moot
static bool macWindowIsFullscreen(GLFWwindow*) { return false; }
static void macWindowExitFullscreen(GLFWwindow*) {}

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
// shaders/ folder shipped next to the exe
static std::string shaderLibraryDir() {
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string dir(exe);
    size_t slash = dir.find_last_of("\\/");
    if (slash != std::string::npos) dir = dir.substr(0, slash);
    return dir + "\\shaders";
}
#endif

// selftest tone helpers (path + async playback), per platform
static std::string selftestTonePath() {
#ifdef _WIN32
    char buf[MAX_PATH] = {0};
    GetTempPathA(MAX_PATH, buf);
    return std::string(buf) + "ava_selftest_tone.wav";
#else
    return "/tmp/ava_selftest_tone.wav";
#endif
}
static void playToneAsync(const std::string& path) {
#ifdef _WIN32
    PlaySoundA(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC);
#else
    system(("afplay " + path + " > /dev/null 2>&1 &").c_str());
#endif
}

// The system-audio tap is started off the main thread. coreaudiod answers
// tap requests slowly at times, and not at all when a previous tap holder
// was force-killed; the window must keep drawing either way and just say so.
static std::atomic<int> gTapState{0};   // 0 idle · 1 starting · 2 finished
static std::string gTapErr;             // copy of the tap's error, read once state == 2
static double gTapStartT = 0;
// LISTEN off = AVA doesn't capture the Mac's audio at all: no tap, no orange
// dot, the bed doesn't follow whatever Ableton is playing. Pads, MIDI, VFX and
// the effects still play on their own (on silence). Remembered (listen.txt).
static std::atomic<bool> gListenOn{true};
static int gRouteEditCh = 0;   // Settings > CHANNELS row whose routing popup is open
static void startTapAsync() {
    if (!gListenOn.load()) return;
    if (gTapState.load() == 1 || gTap.running()) return;
    gTapState.store(1);
    gTapStartT = glfwGetTime();
    std::thread([] {
        gTap.start(&gRing);
        gTapErr = gTap.lastError;
        if (!gListenOn.load() && gTap.running()) { gTap.stop(); gTap.inputPeak.store(0); }
        gTapState.store(2);
    }).detach();
}
// Ctrl-C / kill: leave through the normal shutdown so the tap and its
// aggregate device are destroyed — killing a tap holder outright is what
// wedges coreaudiod for every later launch
static std::atomic<bool> gQuit{false};
static void onQuitSignal(int) { gQuit.store(true); }


// live input device: 0 = automatic — the engine's own interface when it has
// inputs, else the Mac's default input (the built-in mic), so there is
// always a signal to see; any other value = that input device's id
static unsigned gInDevId = 0;
static std::string gInDevName;
static unsigned resolveInputDevice(std::string* nameOut) {
    auto ins = listInputDevices();
    auto nameOf = [&](unsigned id) -> std::string {
        for (auto& d : ins) if (d.id == id) return d.name;
        return "";
    };
    if (gInDevId) {
        std::string n = nameOf(gInDevId);
        if (!n.empty()) { if (nameOut) *nameOut = n; return gInDevId; }
        gInDevId = 0;   // it went away: back to automatic
    }
    if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) {
        std::string n = nameOf(gDevices[gSelDevice].id);
        if (!n.empty()) { if (nameOut) *nameOut = n; return gDevices[gSelDevice].id; }
#ifndef __APPLE__
        // Windows lists an interface as separate render / capture endpoints
        // ("Speakers (Fireface)", "Analog 1+2 (Fireface)"): match on the
        // "(Device)" tail so the interface's own inputs are still automatic
        const std::string& on = gDevices[gSelDevice].name;
        size_t par = on.rfind('(');
        if (par != std::string::npos && par + 3 < on.size()) {
            std::string tag = on.substr(par);
            for (auto& d : ins) if (d.name.find(tag) != std::string::npos) { if (nameOut) *nameOut = d.name; return d.id; }
        }
#endif
    }
    // the bed over Wi-Fi has no inputs of its own, and the laptop's microphone
    // would hear the bed and feed it back into itself: no automatic input there
    if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size() && gDevices[gSelDevice].id == air::kDeviceId) return 0;
    unsigned def = defaultInputDevice();
    if (def) { if (nameOut) *nameOut = nameOf(def); return def; }
    if (!ins.empty()) { if (nameOut) *nameOut = ins[0].name; return ins[0].id; }
    return 0;
}
// the output device and the two interface inputs picked by hand, remembered
// across launches (io.txt): "out <device name>" and "in <left> <right>"
static std::string appSupportFile(const char* name);
static std::string gSavedOutName;
static void saveIO() {
    if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) gSavedOutName = gDevices[gSelDevice].name;
    if (FILE* f = fopen(appSupportFile("io.txt").c_str(), "w")) {
        fprintf(f, "in %d %d\nout %s\n", gIn.chanL.load() + 1, gIn.chanR.load() + 1, gSavedOutName.c_str());
        fclose(f);
    }
}
static void loadIO() {
    FILE* f = fopen(appSupportFile("io.txt").c_str(), "r");
    if (!f) return;
    char line[300];
    while (fgets(line, sizeof(line), f)) {
        int l = 1, r = 1;
        if (sscanf(line, "in %d %d", &l, &r) == 2) { gIn.chanL.store(std::min(std::max(l, 1), 16) - 1); gIn.chanR.store(std::min(std::max(r, 1), 16) - 1); }
        else if (!strncmp(line, "out ", 4)) { gSavedOutName = line + 4; while (!gSavedOutName.empty() && (gSavedOutName.back() == '\n' || gSavedOutName.back() == '\r')) gSavedOutName.pop_back(); }
    }
    fclose(f);
    if (gSavedOutName.empty()) return;
    for (int i = 0; i < (int)gDevices.size(); i++)
        if (gDevices[i].name == gSavedOutName) { gSelDevice = i; fprintf(stderr, "[output] remembered: %s\n", gSavedOutName.c_str()); break; }
}
// James (the other Mac): on/off, volume, buffer and whether it is heard, remembered in james.txt
static bool gJamesOn = true;
static void saveJames() {
    if (getenv("AVA_PULL") || getenv("AVA_SHOT")) return;
    if (FILE* f = fopen(appSupportFile("james.txt").c_str(), "w")) { fprintf(f, "%d %.3f %.1f %d\n", (int)gJamesOn, gJamNet.volume.load(), gJamNet.bufferMs.load(), (int)gJamNet.hear.load()); fclose(f); }
}
static void setJames(bool on) {
    gJamesOn = on;
#ifdef __APPLE__
    if (on) { gJamNet.start(); gOut.net = &gJamNet; } else gJamNet.stop();      // stopped, it runs dry and fades by itself
#endif
}
// James's Audio Link app, when it is open on this Mac: its sound alone, for the bed (it plays into the room by itself)
#ifdef __APPLE__
static SystemTap gLinkTap; static StereoRing gLinkRing; static std::atomic<bool> gLinkRun{false}; static std::thread gLinkTh;
static void linkStart() {
    if (gLinkRun.exchange(true)) return;
    gLinkRing.init(48000); gLinkTap.onlyBundle = "com.etherea.AudioLink"; gOut.linkRing = &gLinkRing;
    gLinkTh = std::thread([] {
        int k = 0; bool said = false;
        while (gLinkRun.load()) {
            if (k++ % 10 == 0) {
                const bool want = gJamesOn && gOut.running();
                if (gLinkTap.running() && (!want || gLinkTap.targetChanged())) { gOut.linkOn.store(false); std::this_thread::sleep_for(std::chrono::milliseconds(60)); gLinkTap.stop(); said = false; }
                if (want && !gLinkTap.running()) { if (gLinkTap.start(&gLinkRing)) { gOut.linkOn.store(true); if (!said) fprintf(stderr, "[james] listening to Audio Link\n"); said = true; } else if (!gLinkTap.waiting.load() && !said) { said = true; fprintf(stderr, "[james] Audio Link: %s\n", gLinkTap.lastError.c_str()); } }
                gOut.linkInTap.store(gTap.running() && gTap.onlyBundle.empty());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        gOut.linkOn.store(false); gLinkTap.stop();
    });
}
static void linkStop() { gLinkRun.store(false); if (gLinkTh.joinable()) gLinkTh.join(); }
#endif
static void loadJames() {
    if (FILE* f = fopen(appSupportFile("james.txt").c_str(), "r")) { int on = 1, h = 1; float v = 1, b = 20; if (fscanf(f, "%d %f %f %d", &on, &v, &b, &h) == 4) { gJamesOn = on != 0; gJamNet.volume.store(std::min(2.0f, std::max(0.0f, v))); gJamNet.bufferMs.store(std::min(150.0f, std::max(5.0f, b))); gJamNet.hear.store(h != 0); } fclose(f); }
    if (!getenv("AVA_JAM_IF") && (getenv("AVA_PULL") || getenv("AVA_SHOT"))) return;      // a test run leaves the cable to the real app
    setJames(gJamesOn);
#ifdef __APPLE__
    gOut.linkVol.store(gJamNet.volume.load()); linkStart();
#endif
}
static void setInput(bool on) {
    gInOn = on;
    gIn.stop();
    gOut.inRing = nullptr;
    gInDevName.clear();
    if (!on) return;
    unsigned dev = resolveInputDevice(&gInDevName);
    if (!dev) { gIn.lastError = "no input device"; fprintf(stderr, "[input] no input device\n"); return; }
    gInRing.init(48000);
    int auth = micAuthStatus();
    fprintf(stderr, "[input] microphone permission: %s\n", auth == 2 ? "allowed" : auth == 0 ? "not asked yet" : "DENIED");
    if (auth == 0) micRequestAccess();
    if (gIn.start(dev, &gInRing)) {
        gOut.inRing = &gInRing;
        fprintf(stderr, "[input] live input on %s: %d inputs, using %d/%d\n",
                gInDevName.c_str(), gIn.deviceChannels, gIn.chanL.load() + 1, gIn.chanR.load() + 1);
    } else fprintf(stderr, "[input] %s (%s)\n", gIn.lastError.c_str(), gInDevName.c_str());
}
// MIC: talk into a mic and hear it (and feel it on the bed). Picks the mic
// someone most likely just plugged in — USB first, then other hardware /
// Bluetooth, the built-in mic last, never a virtual device — and remembers
// what the live input was doing so turning the mic off puts it back.
static bool gMicOn = false;
static unsigned gMicDevId = 0;          // 0 = pick automatically
static unsigned gMicPrevDevId = 0;
static bool gMicPrevInOn = true;
// the mic picked by hand, remembered by name across launches (mic.txt; empty = automatic)
static std::string gMicName;
static std::string appSupportFile(const char* name);
static void saveMicChoice() {
    if (FILE* f = fopen(appSupportFile("mic.txt").c_str(), "w")) { fprintf(f, "%s\n", gMicName.c_str()); fclose(f); }
}
static void loadMicChoice() {
    FILE* f = fopen(appSupportFile("mic.txt").c_str(), "r");
    if (!f) return;
    char buf[256] = {0};
    if (fgets(buf, sizeof(buf), f)) { gMicName = buf; while (!gMicName.empty() && (gMicName.back() == '\n' || gMicName.back() == '\r')) gMicName.pop_back(); }
    fclose(f);
}
static unsigned pickMic() {
    auto ins = listInputDevices();
    const OutDevice* best = nullptr;
    for (auto& d : ins) if (!best || d.micRank > best->micRank) best = &d;
    if (best && best->micRank > 0) return best->id;
    return defaultInputDevice();
}
static void startAudio();
static std::atomic<int> gRemoteMicWant{-1};   // the remote asks for the mic (1) or the line (0); the window's own thread does the switch
static void setMic(bool on, bool monitor = true) {
    if (on == gMicOn) return;
    if (on) {
        gMicPrevDevId = gInDevId; gMicPrevInOn = gInOn;
        unsigned dev = gMicDevId;
        if (dev) { bool found = false; for (auto& d : listInputDevices()) if (d.id == dev) found = true; if (!found) dev = 0; }
        if (!dev && !gMicName.empty())   // the remembered mic, if it's plugged in
            for (auto& d : listInputDevices()) if (d.name == gMicName) { dev = d.id; break; }
        gInDevId = dev ? dev : pickMic();
        setInput(true);
        gOut.inToSpeakers.store(monitor);
        if (!gOut.running()) startAudio();
    } else {
        gMagenta.guide.store(false);
        gOut.inToSpeakers.store(false);
        gInDevId = gMicPrevDevId;
        setInput(gMicPrevInOn);
    }
    gMicOn = on;
}
// Listen (default) vs take over. Take over is the temple setup: the music
// goes out through AVA's own music channels on the interface, in step with
// the bed. Everyone else just listens: nothing about their sound changes.
static bool gTakeOver = false;
static void setTakeOver(bool on) {
    gTakeOver = on;
    gEngine.params.takeOver.store(on ? 1 : 0);
    gTap.muteSources = on;
    if (gTap.running() && gTapState.load() != 1) { gTap.stop(); startTapAsync(); }
}
static std::string appSupportFile(const char* name);
static void setListen(bool on) {
    gListenOn.store(on);
    if (FILE* f = fopen(appSupportFile("listen.txt").c_str(), "w")) { fprintf(f, "%d\n", on ? 1 : 0); fclose(f); }
    if (on) { startTapAsync(); return; }
    if (gTapState.load() == 1) return; // never touch a tap still being created (it stops itself below)
    if (!gTap.running()) return;
    gTapState.store(1);           // busy while coreaudiod tears the tap down
    gTapStartT = glfwGetTime();
    std::thread([] {
        gTap.stop();
        gTap.inputPeak.store(0);
        gTapState.store(0);
    }).detach();
}
// ONLY SPOTIFY: the bed follows Spotify alone, so a call, a notification or a
// video in another app never reaches it. Remembered (spotify.txt).
static bool gSpotifyOnly = false;
static void setSpotifyOnly(bool on) {
    if (gTapState.load() == 1) return;   // the tap is being built or torn down: its settings are in use
    gSpotifyOnly = on;
    if (FILE* f = fopen(appSupportFile("spotify.txt").c_str(), "w")) { fprintf(f, "%d\n", on ? 1 : 0); fclose(f); }
    if (gTap.running()) { gTap.stop(); gTap.inputPeak.store(0); }
    gTap.onlyBundle = on ? "com.spotify.client" : "";
    gTap.waiting.store(false);
    startTapAsync();
}
static void loadSpotifyOnly() {
    if (FILE* f = fopen(appSupportFile("spotify.txt").c_str(), "r")) {
        int v = 0;
        if (fscanf(f, "%d", &v) == 1) gSpotifyOnly = v != 0;
        fclose(f);
    }
    gTap.onlyBundle = gSpotifyOnly ? "com.spotify.client" : "";
}
// Spotify opens its sound when it first plays, and drops it when it quits:
// each time, the one-app tap is rebuilt around the processes it has now.
static void followSpotifyTap() {
#ifdef __APPLE__
    if (!gSpotifyOnly || !gListenOn.load() || gTapState.load() == 1) return;
    if (!gTap.procsChanged.exchange(false)) return;
    gTapState.store(1);
    gTapStartT = glfwGetTime();
    std::thread([] {
        if (gTap.targetChanged()) {
            gTap.stop();
            gTap.inputPeak.store(0);
            if (gListenOn.load()) gTap.start(&gRing);
            gTapErr = gTap.lastError;
        }
        gTapState.store(2);
    }).detach();
#endif
}
// ── output routing: which device channel carries what (routing.txt) ──
// The circle bed keeps its own wiring (routing_circle.txt) so switching beds
// never disturbs the octagon's channel map.
static bool gCircleBed = false;
static const char* kCircNames[8] = {"INNER 1", "INNER 2", "INNER 3", "INNER 4", "OUTER 1", "OUTER 2", "OUTER 3", "OUTER 4"};
static void saveRouting() {
    if (gCircleBed) {
        auto& P = gEngine.params;
        if (FILE* f = fopen(appSupportFile("routing_circle.txt").c_str(), "w")) {
            fprintf(f, "%d %d %d", P.musicChanL.load(), P.surrChanL.load(), P.monoMask.load());
            for (int k = 0; k < 8; k++) fprintf(f, " %d %.3f", P.circChan[k].load(), P.circTrim[k].load());
            fprintf(f, " %.3f %.3f\n", P.circOrbitHz.load(), P.circOrbitDepth.load());
            fclose(f);
        }
        return;
    }
    if (FILE* f = fopen(appSupportFile("routing.txt").c_str(), "w")) {
        fprintf(f, "%d %d", gEngine.params.musicChanL.load(), gEngine.params.surrChanL.load());
        for (int z = 0; z < NZONES; z++) fprintf(f, " %d %d", gEngine.params.zoneChan[z].load(), gEngine.params.zoneChan2[z].load());
        fprintf(f, " %d", gEngine.params.monoMask.load());
        fprintf(f, "\n"); fclose(f);
    }
}
static void loadRouting() {
    if (gCircleBed) {
        auto& P = gEngine.params;
        // defaults: music on 1-2, the bed's four channels on 3-6 (outer left,
        // inner left, inner right, outer right), two transducers on each
        P.musicChanL.store(0); P.surrChanL.store(-1); P.monoMask.store(0);
        for (int z = 0; z < NZONES; z++) { P.zoneChan[z].store(-1); P.zoneChan2[z].store(-1); }
        for (int k = 0; k < 8; k++) {
            const bool outer = k >= 4, halfB = (k & 3) == 1 || (k & 3) == 2;
            P.circChan[k].store(2 + (halfB ? (outer ? 3 : 2) : (outer ? 0 : 1))); P.circTrim[k].store(1.0f);
        }
        if (FILE* f = fopen(appSupportFile("routing_circle.txt").c_str(), "r")) {
            int m, sr, mono, c[8]; float t[8], oh = 0.1f, od = 0.0f;
            bool ok = fscanf(f, "%d %d %d", &m, &sr, &mono) == 3;
            for (int k = 0; ok && k < 8; k++) ok = fscanf(f, "%d %f", &c[k], &t[k]) == 2;
            if (ok && fscanf(f, "%f %f", &oh, &od) != 2) { oh = 0.1f; od = 0.0f; }
            fclose(f);
            if (ok) {
                P.musicChanL.store(m); P.surrChanL.store(sr); P.monoMask.store(mono);
                for (int k = 0; k < 8; k++) { P.circChan[k].store(c[k]); P.circTrim[k].store(t[k]); }
                P.circOrbitHz.store(oh); P.circOrbitDepth.store(od);
            }
        }
        return;
    }
    {   // octagon defaults first, so coming back from the circle without a saved file is still wired
        static const int dz[NZONES] = {8, 6, 4, 5, 3}, dz2[NZONES] = {9, -1, -1, -1, -1};
        auto& P = gEngine.params;
        if (P.zoneChan[0].load() < 0 && P.zoneChan[1].load() < 0 && P.zoneChan[2].load() < 0 && P.zoneChan[3].load() < 0 && P.zoneChan[4].load() < 0)
            for (int z = 0; z < NZONES; z++) { P.zoneChan[z].store(dz[z]); P.zoneChan2[z].store(dz2[z]); }
    }
    FILE* f = fopen(appSupportFile("routing.txt").c_str(), "r");
    if (!f) return;
    int m, sr, zc[NZONES], z2[NZONES];
    bool ok = fscanf(f, "%d %d", &m, &sr) == 2;
    for (int z = 0; ok && z < NZONES; z++) ok = fscanf(f, "%d %d", &zc[z], &z2[z]) == 2;
    int mono = 0;
    if (ok && fscanf(f, "%d", &mono) != 1) mono = 0;   // older files: no mono field
    fclose(f);
    if (!ok) return;
    gEngine.params.monoMask.store(mono);
    gEngine.params.musicChanL.store(m); gEngine.params.surrChanL.store(sr);
    for (int z = 0; z < NZONES; z++) { gEngine.params.zoneChan[z].store(zc[z]); gEngine.params.zoneChan2[z].store(z2[z]); }
}
// give device channel c one job (pairs take c and c+1); whatever used those
// channels before lets go of them
static void routeChannel(int c, int role, int nch) {
    auto& P = gEngine.params;
    auto freeCh = [&](int x) {
        int m = P.musicChanL.load(), sr = P.surrChanL.load();
        if (m >= 0 && (x == m || x == m + 1)) P.musicChanL.store(-1);
        if (sr >= 0 && (x == sr || x == sr + 1)) P.surrChanL.store(-1);
        if (x >= 0 && x < 32) P.monoMask.store(P.monoMask.load() & ~(1 << x));
        if (gCircleBed) for (int j = 0; j < 8; j++) if (P.circChan[j].load() == x) P.circChan[j].store(-1);
        for (int z = 0; z < NZONES; z++) {
            if (P.zoneChan[z].load() == x) { P.zoneChan[z].store(P.zoneChan2[z].load()); P.zoneChan2[z].store(-1); }
            if (P.zoneChan2[z].load() == x) P.zoneChan2[z].store(-1);
        }
    };
    if (role == -2 || role == -3) {             // -2 music/speakers pair, -3 surround pair
        int L = std::min(c, std::max(0, nch - 2));
        freeCh(L); freeCh(L + 1);
        (role == -2 ? P.musicChanL : P.surrChanL).store(L);
    } else if (role >= 0 && role < NZONES) {    // a ring: moves here (its 2nd send stays)
        freeCh(c);
        P.zoneChan[role].store(c);
    } else if (role == -4) {                    // mono speaker on this one channel
        freeCh(c);
        if (c >= 0 && c < 32) P.monoMask.store(P.monoMask.load() | (1 << c));
    } else freeCh(c);                           // -1 nothing
    saveRouting();
}
// a transducer amp on a plain stereo output (headphone jack), remembered (stereo_bed.txt)
static void setTransducerOnStereo(bool on) {
    gEngine.params.transducerOnStereo.store(on ? 1 : 0);
    if (FILE* f = fopen(appSupportFile("stereo_bed.txt").c_str(), "w")) { fprintf(f, "%d\n", on ? 1 : 0); fclose(f); }
}
static void loadTransducerOnStereo() {
    if (FILE* f = fopen(appSupportFile("stereo_bed.txt").c_str(), "r")) {
        int v = 0;
        if (fscanf(f, "%d", &v) == 1) gEngine.params.transducerOnStereo.store(v != 0);
        fclose(f);
    }
}
// which bed AVA is driving, remembered (bed.txt): 0 octagon · 1 circle
static void setBed(bool circle) {
    if (circle == gCircleBed) return;
    saveRouting();                       // the bed we are leaving keeps its wiring
    gCircleBed = circle;
    gEngine.params.bedType.store(circle ? 1 : 0);
    if (!circle) for (int z = 0; z < NZONES; z++) { gEngine.params.zoneChan[z].store(-1); gEngine.params.zoneChan2[z].store(-1); }
    loadRouting();
    if (FILE* f = fopen(appSupportFile("bed.txt").c_str(), "w")) { fprintf(f, "%d\n", circle ? 1 : 0); fclose(f); }
}
static void loadBed() {
    if (FILE* f = fopen(appSupportFile("bed.txt").c_str(), "r")) {
        int v = 0;
        if (fscanf(f, "%d", &v) == 1) { gCircleBed = v == 1; gEngine.params.bedType.store(gCircleBed ? 1 : 0); }
        fclose(f);
    }
}
// circle: put transducer k on device channel c (k < 0 = clear the channel)
static bool gChanShowAll = false;   // Settings > CHANNELS on the circle: every device channel, or only the bed's
static void routeCircle(int c, int k) {
    auto& P = gEngine.params;
    int m = P.musicChanL.load(), sr = P.surrChanL.load();
    if (m >= 0 && (c == m || c == m + 1)) P.musicChanL.store(-1);
    if (sr >= 0 && (c == sr || c == sr + 1)) P.surrChanL.store(-1);
    if (c >= 0 && c < 32) P.monoMask.store(P.monoMask.load() & ~(1 << c));
    // transducers may share a channel (a pair on one amp channel): "Nothing"
    // clears the channel, a transducer simply joins it
    if (k < 0) { for (int j = 0; j < 8; j++) if (P.circChan[j].load() == c) P.circChan[j].store(-1); }
    else if (k < 8) P.circChan[k].store(c);
    saveRouting();
}
// The circle bed's wiring, by how many amp channels drive its eight transducers.
//   4: the bed's map, seen as AVA OS draws it (quarters top, right, bottom, left):
//        Ch1 outer top + left · Ch2 inner top + left · Ch3 inner right + bottom · Ch4 outer right + bottom
//   2: inner four · outer four          8: one each
//  -4: the same map on a Vantec 7.1 sound card (the Pi's): Ch1-2 on the green
//      jack (device 1-2), Ch3-4 on the black jack (device 5-6), music on 7-8.
// The music (speakers, headphones) keeps channels 1-2 when the device has
// room for both; on a device with only the bed's channels it gives them up.
static void applyCircleWiring(int mode, int devCh) {
    auto& P = gEngine.params;
    const bool vantec = mode == -4;
    if (vantec) mode = 4;
    int base = 2;
    if (vantec) { base = 0; P.musicChanL.store(devCh >= 8 || devCh == 0 ? 6 : -1); }
    else if (devCh > 0 && devCh < 2 + mode && devCh >= mode) { base = 0; P.musicChanL.store(-1); }
    else if (P.musicChanL.load() != 0) P.musicChanL.store(0);
    for (int k = 0; k < 8; k++) {
        const bool outer = k >= 4, halfB = (k & 3) == 1 || (k & 3) == 2;      // right, bottom
        int c = mode == 8 ? k : mode == 2 ? (outer ? 1 : 0) : (halfB ? (outer ? 3 : 2) : (outer ? 0 : 1));
        if (vantec && c >= 2) c += 2;                                         // Ch3-4 sit on device 5-6
        P.circChan[k].store(base + c);
    }
    if (vantec) { P.surrChanL.store(-1); P.monoMask.store(0); saveRouting(); return; }
    int sr = P.surrChanL.load();
    if (sr >= base - 1 && sr < base + mode) P.surrChanL.store(-1);
    P.monoMask.store(P.monoMask.load() & ~(((1 << mode) - 1) << base));
    saveRouting();
}
static int circleWiringMode() {            // how many different channels the transducers are on
    int seen[8], n = 0;
    for (int k = 0; k < 8; k++) {
        int c = gEngine.params.circChan[k].load(); if (c < 0) continue;
        bool dup = false; for (int j = 0; j < n; j++) dup |= seen[j] == c;
        if (!dup) seen[n++] = c;
    }
    return n;
}
// Keep the circle's wiring on channels the chosen device really has. A sound
// card with only the bed's channels (4 outputs for a 4 channel bed) carries the
// transducers on its channels 1-4 and no music; a larger interface gets the
// music back on 1-2 with the bed after it.
static void fitCircleWiring(int devCh) {
    if (!gCircleBed || devCh <= 0) return;
    auto& P = gEngine.params;
    const int mode = circleWiringMode();
    if (mode != 2 && mode != 4 && mode != 8) return;
    int lo = 99, hi = -1;
    for (int k = 0; k < 8; k++) { int c = P.circChan[k].load(); if (c < 0) continue; lo = std::min(lo, c); hi = std::max(hi, c); }
    if (hi < 0 || hi - lo != mode - 1) return;                 // a custom or Vantec map: leave it alone
    if (hi >= devCh && devCh >= mode) {
        applyCircleWiring(mode, devCh);
        fprintf(stderr, "[circle] %d channel bed moved onto this device's channels 1-%d, music off\n", mode, mode);
    } else if (lo == 0 && P.musicChanL.load() < 0 && devCh >= 2 + mode) {
        applyCircleWiring(mode, devCh);
        fprintf(stderr, "[circle] %d channel bed back on channels 3-%d, music on 1-2\n", mode, 2 + mode);
    }
}
static void loadListen() {
    if (FILE* f = fopen(appSupportFile("listen.txt").c_str(), "r")) {
        int v = 1;
        if (fscanf(f, "%d", &v) == 1) gListenOn.store(v != 0);
        fclose(f);
    }
}
// ── CoreAudio never on the UI thread ──
// Listing devices and reading a device's hardware volume can block for
// seconds while macOS re-enumerates audio (plugging the interface in is
// exactly when that happens), and the window would go "not responding".
// A scanner thread refreshes a snapshot every 2 s; the UI only reads it.
static std::mutex gDevMx;
static std::vector<OutDevice> gDevScan;
static std::atomic<int> gDevScanGen{0};
static std::atomic<float> gHwVolScan{-1.0f};
static std::atomic<unsigned> gHwVolWantId{0};
static std::vector<OutDevice> devicesSnapshot() { std::lock_guard<std::mutex> lk(gDevMx); return gDevScan; }
static void startDeviceScanner() {
    std::thread([] {
        for (;;) {
            auto d = listOutputDevices();
            unsigned id = gHwVolWantId.load();
            float hv = id ? deviceHwVolume(id) : -1.0f;
            { std::lock_guard<std::mutex> lk(gDevMx); gDevScan = std::move(d); }
            gHwVolScan.store(hv);
            gDevScanGen.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        }
    }).detach();
}
// starting / stopping the output unit also talks to the HAL: do it on a
// worker, serialised, so a click or a hot-plug never freezes the window
static std::mutex gAudioMx;
static void startAudio();
static void stopAudio();
static std::atomic<int> gAudioBusy{0};
static void restartAudioAsync() {
    std::thread([] {
        std::lock_guard<std::mutex> lk(gAudioMx);
        gAudioBusy.store(1);
        stopAudio();
        startAudio();
        gAudioBusy.store(0);
    }).detach();
}
static void startAudio() {
    if (getenv("AVA_SHOT") && getenv("AVA_MUTE")) return;      // a test of the buttons makes no sound
    // engine + tap are 48 kHz; a 44.1k interface starves the tap → grainy
    if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) setDeviceRate(gDevices[gSelDevice].id, 48000.0);
    if (!gTap.running()) startTapAsync();
    if (!gOut.running() && gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) {
        fitCircleWiring(gDevices[gSelDevice].channels);
        gOut.start(gDevices[gSelDevice].id, &gEngine, &gRing);
    }
    if (gInOn) setInput(true);   // follow the device
    gPlaying = gOut.running();
}
static void stopAudio() {
    gOut.stop();
    gPlaying = false;
}

// ── octagon visualization ──
// Build a closed path with rounded corners: at each vertex, straight edges
// stop short by `r` and a quadratic bezier turns the corner.
static void roundedPolyPath(ImDrawList* dl, const ImVec2* p, int n, float r) {
    // Equal VISUAL radius at every corner: the offset along each edge is
    // corrected by the corner angle (t = r / tan(θ/2)). A fixed offset makes
    // obtuse corners (the inner edge of each ring slice) turn visibly rounder
    // than sharp ones; the correction keeps the whole octagon uniform.
    for (int i = 0; i < n; i++) {
        const ImVec2& cur = p[i];
        const ImVec2& prev = p[(i + n - 1) % n];
        const ImVec2& next = p[(i + 1) % n];
        float lp = std::hypot(prev.x - cur.x, prev.y - cur.y);
        float ln = std::hypot(next.x - cur.x, next.y - cur.y);
        if (lp < 1e-4f) lp = 1e-4f;
        if (ln < 1e-4f) ln = 1e-4f;
        float upx = (prev.x - cur.x) / lp, upy = (prev.y - cur.y) / lp;
        float unx = (next.x - cur.x) / ln, uny = (next.y - cur.y) / ln;
        float cosT = std::max(-0.999f, std::min(0.999f, upx * unx + upy * uny));
        float half = std::acos(cosT) * 0.5f;
        float t = r / std::max(0.20f, std::tan(half));
        float rr = std::min(t, std::min(lp, ln) * 0.35f);
        ImVec2 a(cur.x + upx * rr, cur.y + upy * rr);
        ImVec2 b(cur.x + unx * rr, cur.y + uny * rr);
        dl->PathLineTo(a);
        dl->PathBezierQuadraticCurveTo(cur, b);
    }
}
static void roundedPolyFill(ImDrawList* dl, const ImVec2* p, int n, float r,
                            ImU32 fill, ImU32 stroke, float strokeW) {
    roundedPolyPath(dl, p, n, r);
    dl->PathFillConvex(fill);
    roundedPolyPath(dl, p, n, r);
    dl->PathStroke(stroke, ImDrawFlags_Closed, strokeW);
}

// pad under the mouse, or -1. Uses the octagon's own geometry (corrects for
// the flat edges) so presses near an edge midpoint land in the right ring.
// outK = slice index 0-7, outFrac = radial position within the ring band 0-1.
static int octagonPadAt(ImVec2 c, float R, ImVec2 m, int* outK, float* outFrac) {
    // grounded layout, matching the MIDI pad order: FEET at the center,
    // then ROOT→BELLY→HEART outward, HEAD at the rim
    const int ringZone[4] = {ROOT, BELLY, HEART, HEAD};
    const float bounds[5] = {0.36f, 0.50f, 0.65f, 0.80f, 0.96f};
    *outK = 0;
    *outFrac = 0.5f;
    float dx = m.x - c.x, dy = m.y - c.y;
    float dist = std::hypot(dx, dy);
    if (dist < 1.0f) return FEET;
    float theta = std::atan2(dy, dx);
    // slice k spans [vert k, vert k+1] starting at -pi/2 + pi/8
    float rel = theta - (-dsp::kPi / 2 + dsp::kPi / 8);
    rel -= std::floor(rel / (2 * dsp::kPi)) * 2 * dsp::kPi;
    *outK = std::min(7, (int)(rel / (dsp::kPi / 4)));
    // angular offset from the nearest edge midpoint, in [-pi/8, pi/8]
    float u = (theta - (-dsp::kPi / 2 + dsp::kPi / 4)) / (dsp::kPi / 4);
    float delta = (u - std::round(u)) * (dsp::kPi / 4);
    // fraction of R at which the polygon boundary sits in this direction
    float f = dist * std::cos(delta) / (R * std::cos(dsp::kPi / 8));
    if (f < bounds[0]) return FEET;
    for (int ring = 0; ring < 4; ring++)
        if (f < bounds[ring + 1]) {
            *outFrac = (f - bounds[ring]) / (bounds[ring + 1] - bounds[ring]);
            return ringZone[ring];
        }
    return -1;
}

// level each zone gets back when its ring is right-clicked on again
static float gZoneRestore[NZONES] = {0.65f, 0.6f, 0.8f, 0.75f, 0.75f};
// pad currently held by the mouse (MIDI-style play on the octagon)
static int gPadZone = -1, gPadK = -1;
static bool gPadDrag = false;

// ── MIDI demo mode ──
// BODY CHORD tuning: just-intonation stack on 40 Hz (FEET 1/1 · ROOT 9/8 ·
// BELLY 5/4 · HEART 3/2 · HEAD 2/1) — the all-zone SLAM plays a major triad
// through the body. Live values live in gTuneHz (TUNER panel), indexed by
// Zone (HEAD..FEET); BODY CHORD is the default tuning.
// bottom pad row, GM kick position first: notes 36..40 → FEET..HEAD
static const int kMidiPadZone[5] = {FEET, ROOT, BELLY, HEART, HEAD};
#ifdef __APPLE__
static MidiIn gMidi;
#endif
static int gMidiHeldNote[NZONES] = {-1, -1, -1, -1, -1};
static float gMidiBaseVel[NZONES] = {0};
static float gMidiBaseHz[NZONES] = {0};
static bool gMidiSustain = false;
static bool gMidiSustained[NZONES] = {false};
static float gTestPulse[NZONES] = {0}; // timed pulses (test / slam / wave), s left
static float gWaveT = -1.0f;           // wave scheduler clock, <0 idle
static int gWaveDir = 1;               // 1 = feet→head
static float gWaveVel = 1.0f;
static double gMidiRescanT = 0;
static uint32_t gMidiActPrev = 0;
static double gMidiActFlashT = -10;

// ── TUNER — wavetuner-style body tuner ──
// Five orbs hang from a 20–200 Hz log ruler, one per zone. Drag an orb to
// retune what that zone's pads/slam/wave play (shift = fine), right-click or
// DRONE holds it sounding so you tune by feel, beat readouts show the throb
// rate between neighbours. LEARN binds any CC knob to a zone's Hz or level.
static float gTuneHz[NZONES] = {80.f, 60.f, 50.f, 45.f, 40.f}; // live pad tuning
static bool gTuneDrone[NZONES] = {false};
static int gTuneDrag = -1;           // orb under the mouse button
static bool gTuneAudition = false;   // the drag gated a non-droning zone
static float gTuneDragHz0 = 0, gTuneDragX0 = 0;
static bool gTuneDragShift = false;
static bool gLearnArmed = false;
static int gLearnSel = -1;           // zone awaiting a CC; +NZONES = level target
struct CcMap { int cc, chan, zone, target; }; // target 0 = Hz, 1 = level
static std::vector<CcMap> gCcMaps;
static double gCcFlashT[NZONES][2] = {{-10, -10}, {-10, -10}, {-10, -10}, {-10, -10}, {-10, -10}};
static double gTunerDirtyT = 0;      // >0: unsaved change, save 1 s after last edit
static const float kTuneMin = 10.0f, kTuneMax = 80.0f; // the bed's whole range
// tuner column order (left→right), FEET first like the octagon's center pad
static const int kTuneOrder[NZONES] = {FEET, ROOT, BELLY, HEART, HEAD};

struct TuningDef { const char* name; const char* note; float hz[NZONES]; }; // HEAD..FEET
static const TuningDef kTunings[] = {
    {"BODY CHORD", "just major on 40 Hz: 1/1 · 9/8 · 5/4 · 3/2 · 2/1", {80, 60, 50, 45, 40}},
    {"WELL-TUNED", "7-limit, after La Monte Young: 1/1 · 9/8 · 21/16 · 3/2 · 7/4", {70, 60, 52.5f, 45, 40}},
    {"BEAT 3", "neighbours 3 Hz apart: the whole body throbs at 3 Hz", {52, 49, 46, 43, 40}},
    {"UNISON", "every zone on 40 Hz: one coherent field, no beating", {40, 40, 40, 40, 40}},
    // CALM: just intonation on a 32 Hz root, every ratio consonant, the top
    // held at a fifth so nothing beats faster than the breath
    {"CALM", "just stack on 32 Hz: 1/1 · 5/4 · 3/2 · 15/8 · 2/1 — consonant, no fast beating", {64, 60, 48, 40, 32}},
};
static const int kNumTunings = sizeof(kTunings) / sizeof(kTunings[0]);
static void setZoneHz(int z, float hz);
static void applyPresetTuning(int t) {
    if (t < 0 || t >= kNumTunings) return;
    for (int z = 0; z < NZONES; z++) setZoneHz(z, kTunings[t].hz[z]);
}

static float ccToHz(int v) { return kTuneMin * std::pow(kTuneMax / kTuneMin, v / 127.0f); }
static void outCC(int ch, int cc, float v01);
static int outChanFor(int z);
static int zoneIdx(int z);
// true when something other than the caller is keeping this zone's pad gated
static int gKeyHoldRef(int z);
static bool zoneHeldElsewhere(int z) {
    return gMidiHeldNote[z] >= 0 || gMidiSustained[z] || gPadZone == z || gTuneDrone[z] || gKeyHoldRef(z) > 0;
}
// retune a zone: pad map, slam, wave and any pad currently sounding follow
static void setZoneHz(int z, float hz) {
    hz = std::max(kTuneMin, std::min(std::min(kTuneMax, zoneHzMax(z)), hz));
    gTuneHz[z] = hz;
    outCC(outChanFor(z), 40 + zoneIdx(z), std::log(hz / kTuneMin) / std::log(kTuneMax / kTuneMin));
    bool padNote = gMidiHeldNote[z] >= 36 && gMidiHeldNote[z] <= 40;
    if (gTuneDrone[z] || gTuneDrag == z || padNote || gTestPulse[z] > 0.0f) {
        if (padNote) gMidiBaseHz[z] = hz;
        gEngine.params.padHz[z].store(hz);
    }
}
static void armZoneVoice(int z, int patch = -1);
static void setDrone(int z, bool on) {
    gTuneDrone[z] = on;
    if (on) {
        armZoneVoice(z, PAD_PURE); // drones are clean tuner tones
        gEngine.params.padHz[z].store(gTuneHz[z]);
        gEngine.params.padVel[z].store(0.9f);
        gEngine.params.padGate[z].store(1);
    } else if (!zoneHeldElsewhere(z) && gTuneDrag != z) {
        gEngine.params.padGate[z].store(0);
    }
}
static std::string tunerStatePath() {
#ifdef _WIN32
    return "ava_tuner.txt";
#else
    const char* home = getenv("HOME");
    std::string dir = std::string(home ? home : ".") + "/Library/Application Support/AVA OS";
    mkdir(dir.c_str(), 0755);
    return dir + "/tuner.txt";
#endif
}
static void saveTunerState() {
    FILE* f = fopen(tunerStatePath().c_str(), "w");
    if (!f) return;
    for (int z = 0; z < NZONES; z++) fprintf(f, "hz %d %.3f\n", z, gTuneHz[z]);
    for (auto& m : gCcMaps) fprintf(f, "cc %d %d %d %d\n", m.cc, m.chan, m.zone, m.target);
    fclose(f);
}
static void loadTunerState() {
    FILE* f = fopen(tunerStatePath().c_str(), "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        int z = -1, a = 0, b = 0, c = 0;
        float hz = 0;
        if (sscanf(line, "hz %d %f", &z, &hz) == 2 && z >= 0 && z < NZONES)
            gTuneHz[z] = std::max(kTuneMin, std::min(kTuneMax, hz));
        else if (sscanf(line, "cc %d %d %d %d", &a, &b, &z, &c) == 4 && z >= 0 && z < NZONES)
            gCcMaps.push_back({a, b, z, c ? 1 : 0});
    }
    fclose(f);
}
// ── OCTAGON → MIDI OUT ──
// The octagon is a playable controller for anything that listens to MIDI:
// each ring is an octave (FEET centre = root, ROOT ring = octave 0 … HEAD
// ring = octave 3), each of the 8 slices a scale step, distance from the
// rim = velocity, angle inside the slice = pitch bend, hold time = pressure.
// Zone sliders, engine params, master and tuner orbs go out as CCs.
#ifdef __APPLE__
static MidiOut gMidiOut;
#endif
static bool gOutOn = true;
static bool gOutZoneCh = false;      // per-zone channels (1 = FEET … 5 = HEAD) vs all on 1
static int gOutRoot = 36;            // C2 at the centre pad
static int gOutMinor = 0;            // 0 major · 1 natural minor
static int gOutNote = -1, gOutCh = 0; // note the octagon is holding
static int gOutBend = 8192, gOutPress = -1;
static double gOutHoldT0 = 0;
static uint32_t gOutActPrev = 0;
static double gOutFlashT = -10;
static char gOutLast[64] = "";
static int gOutCcLast[16][128];      // last value per (ch, cc): dedupe, no flooding
static const int kScaleMajor[8] = {0, 2, 4, 5, 7, 9, 11, 12};
static const int kScaleMinor[8] = {0, 2, 3, 5, 7, 8, 10, 12};
static const struct { const char* label; int cc; } kParamCc[] = {
    {"Intensity", 30}, {"Balance", 31}, {"Pulse", 32}, {"Flow", 33}, {"Warmth", 34},
    {"Depth", 35}, {"Breath", 36}, {"Dynamics", 37}, {"Void", 38}};

static int zoneIdx(int z) { // 0 = FEET … 4 = HEAD (the "1..5" numbering)
    for (int i = 0; i < NZONES; i++) if (kTuneOrder[i] == z) return i;
    return 0;
}
static int outChanFor(int z) { return gOutZoneCh ? zoneIdx(z) : 0; }
static int octNote(int z, int k) {
    if (z == FEET) return gOutRoot;
    const int* sc = gOutMinor ? kScaleMinor : kScaleMajor;
    return std::min(127, gOutRoot + 12 * (zoneIdx(z) - 1) + sc[k & 7]);
}
static void outLog(const char* fmt, int a, int b, int c) {
    snprintf(gOutLast, sizeof(gOutLast), fmt, a, b, c);
}
static void outNoteOff() {
    if (gOutNote < 0) return;
#ifdef __APPLE__
    if (gOutOn && gMidiOut.running()) {
        if (gOutBend != 8192) gMidiOut.pitchBend(gOutCh, 8192);
        if (gOutPress > 0) gMidiOut.pressure(gOutCh, 0);
        gMidiOut.noteOff(gOutCh, gOutNote);
        snprintf(gOutLast, sizeof(gOutLast), "note off %d  ch %d", gOutNote, gOutCh + 1);
    }
#endif
    gOutNote = -1;
    gOutBend = 8192;
    gOutPress = -1;
}
static void outNoteOn(int ch, int note, float vel01) {
    gOutNote = note;
    gOutCh = ch;
    gOutBend = 8192;
    gOutPress = -1;
    gOutHoldT0 = glfwGetTime();
#ifdef __APPLE__
    if (gOutOn && gMidiOut.running()) {
        int v = (int)std::lround(1 + 126 * std::max(0.0f, std::min(1.0f, vel01)));
        gMidiOut.noteOn(ch, note, v);
        outLog("note %d  vel %d  ch %d", note, v, ch + 1);
    }
#endif
}
// expression while a pad is held: bend from the angle inside the slice
// (±1 semitone, assuming the receiver's default ±2 range), pressure swells
// with hold time like the engine's own press-and-hold surge
static void outExpress(float sliceFrac, double now) {
    if (gOutNote < 0) return;
    int bend = 8192 + (int)std::lround((sliceFrac - 0.5f) * 2.0f * 4096.0f);
    int press = (int)std::lround(std::min(1.0, (now - gOutHoldT0) / 3.0) * 127.0);
#ifdef __APPLE__
    if (gOutOn && gMidiOut.running()) {
        if (std::abs(bend - gOutBend) >= 24) { gMidiOut.pitchBend(gOutCh, bend); gOutBend = bend; }
        if (press != gOutPress) { gMidiOut.pressure(gOutCh, press); gOutPress = press; }
    }
#else
    (void)bend; (void)press;
#endif
}
static void outCC(int ch, int cc, float v01) {
    int v = (int)std::lround(127.0f * std::max(0.0f, std::min(1.0f, v01)));
    if (gOutCcLast[ch & 15][cc & 127] == v) return;
    gOutCcLast[ch & 15][cc & 127] = v;
#ifdef __APPLE__
    if (gOutOn && gMidiOut.running()) {
        gMidiOut.cc(ch, cc, v);
        outLog("CC %d = %d  ch %d", cc, v, ch + 1);
    }
#endif
}
static void outParamCC(const char* label, float v01) {
    for (auto& pc : kParamCc)
        if (std::strcmp(pc.label, label) == 0) { outCC(0, pc.cc, v01); return; }
}

static void hzToNote(float hz, char* out, size_t n) {
    float m = 69.0f + 12.0f * std::log2(hz / 440.0f);
    int nn = (int)std::lround(m);
    int cents = (int)std::lround((m - nn) * 100.0f);
    snprintf(out, n, "%s%d %+dc", kKeyNames[((nn % 12) + 12) % 12], nn / 12 - 1, cents);
}
// what a frequency feels like on the body, in words
static const char* hzFeel(float hz) {
    if (hz < 16) return "slow throb";
    if (hz < 24) return "deep pulse";
    if (hz < 34) return "rumble";
    if (hz < 46) return "deep hum";
    if (hz < 58) return "hum";
    if (hz < 70) return "warm buzz";
    return "buzz";
}
// the note, said simply: "near A0", "A0, a touch sharp"
static void hzToNoteWords(float hz, char* out, size_t n) {
    float m = 69.0f + 12.0f * std::log2(hz / 440.0f);
    int nn = (int)std::lround(m);
    int cents = (int)std::lround((m - nn) * 100.0f);
    const char* how = cents > 25 ? ", sharp" : cents > 8 ? ", a touch sharp" : cents < -25 ? ", flat" : cents < -8 ? ", a touch flat" : "";
    snprintf(out, n, "%s%s%d%s", std::abs(cents) <= 8 ? "" : "near ", kKeyNames[((nn % 12) + 12) % 12], nn / 12 - 1, how);
}

// ── system health monitor ──
static bool gShowHealth = false;
static bool gShowDeviceNames = false;   // header: output + controller names, behind the green dot
static int gSweepZone = -1;               // TEST ALL sweep: current zone, <0 idle
static double gChanLastLive[OutputUnit::kMaxCh] = {0}; // last time signal seen
static double gHealthScanT = 0;           // periodic device-presence rescan
static bool gDevPresent = true;           // selected interface still connected

// every strike carries the selected voice into the zone it hits
static void armZoneVoice(int z, int patch) {
    if (patch < 0) patch = gEngine.params.padPatch.load();
    gEngine.params.padPatchZ[z].store(std::min(std::max(patch, 0), NPATCHES - 1));
}
static void fireZonePulse(int z) {
    armZoneVoice(z);
    float hz = std::max(zoneSweetLo(z), std::min(zoneSweetHi(z), gEngine.zoneHz[z].load()));
    gEngine.params.padHz[z].store(hz);
    gEngine.params.padVel[z].store(1.0f);
    gEngine.params.padGate[z].store(1);
    gTestPulse[z] = 0.9f;
}

// ring isolation: solo one zone (toggle off when soloing the same zone again)
// and kick it with a pulse so the isolated transducer is felt immediately
static void setSoloZone(int z) {
    int cur = gEngine.params.soloZone.load();
    int next = (z < 0 || z == cur) ? -1 : z;
    gEngine.params.soloZone.store(next);
    if (next >= 0) fireZonePulse(next);
}

// everything we control pushed to its ceiling: engine master, music/surround
// sends, all zone trims, and the interface's own hardware volume scalars
static void maxAllLevels() {
    gMasterVol = 1.0f;
    gEngine.params.masterVolume.store(1.0f);
    gEngine.params.musicGain.store(1.5f);
    gEngine.params.surrGain.store(1.5f);
    for (int z = 0; z < NZONES; z++) gEngine.params.zoneTrim[z].store(1.5f);
    if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size())
        maxDeviceHwVolume(gDevices[gSelDevice].id);
}

// demo velocity curve: floor at 30% so a shy tap still clearly thumps
static float velCurve(int v) {
    float x = v / 127.0f;
    return 0.30f + 0.70f * std::pow(x, 1.5f);
}

// a disc shaded by the GPU: one colour at `cc` (the light), another at the
// rim, interpolated across the triangles — no banding, no visible steps
static void shadedDisc(ImDrawList* dl, ImVec2 c, float r, ImVec2 cc, ImU32 colCenter, ImU32 colRim, int segs) {
    dl->PrimReserve(segs * 3, segs + 1);
    ImVec2 uv = dl->_Data->TexUvWhitePixel;
    unsigned base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(cc, uv, colCenter);
    for (int i = 0; i < segs; i++) {
        float a = i * dsp::kTwoPi / segs;
        dl->PrimWriteVtx(ImVec2(c.x + r * std::cos(a), c.y + r * std::sin(a)), uv, colRim);
    }
    for (int i = 0; i < segs; i++) {
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % segs));
    }
}

// light blue: the colour of the signal light in the beads
// (the circle bed is black and white: there the light is plain white)
static bool gLampMono = false;
static float gLampCol[3] = {150 / 255.0f, 205 / 255.0f, 1.0f};      // the lamps' colour (the octagon sets each ring's own, as on the canvas)
static inline ImU32 LB(float a) {
    int al = (int)(255 * std::min(1.0f, std::max(0.0f, a)));
    return gLampMono ? IM_COL32(255, 255, 255, al) : IM_COL32((int)(255 * gLampCol[0]), (int)(255 * gLampCol[1]), (int)(255 * gLampCol[2]), al);
}

// a small glass bead lit from the upper left. `sig` is the signal passing
// through its slice right now (-1..1): the bead swells with it and lights up
// light blue like a lamp, so the wave is seen travelling around the ring.
// `lvl` is the zone's level (0..1) for the slow ripple rings.
static void rippleDot(ImDrawList* dl, ImVec2 c, float r0, float sig, float lvl, float seed) {
    float t = (float)ImGui::GetTime();
    const int segs = 64;
    float on = std::min(1.0f, std::fabs(sig) * 1.3f);       // how lit the lamp is
    float r = r0 * (1.0f + 0.55f * on);                      // the bead swells with the signal
    if (on > 0.03f) {
        // lamp glow: a soft light-blue halo falling off to nothing
        if (gLampMono) shadedDisc(dl, c, r * (1.8f + 1.2f * on), c, LB(0.18f * on), LB(0.0f), segs);
        else shadedDisc(dl, c, r * (2.6f + 3.0f * on), c, LB(0.45f * on), LB(0.0f), segs);
    }
    if (lvl > 0.04f) {
        const int rings = 3;
        float ol = std::min(1.0f, lvl * 1.5f);
        for (int j = 0; j < rings; j++) {
            float ph = std::fmod(t * (0.9f + 0.6f * lvl) + seed + j / (float)rings, 1.0f);
            float rr = r0 + ph * (r0 * 2.2f + r0 * 3.5f * lvl);
            float a = (1.0f - ph) * (1.0f - ph) * (gLampMono ? 0.18f : 0.35f) * ol;
            dl->AddCircle(c, rr, LB(a), segs, std::max(0.8f, 1.6f * (1.0f - ph)));
        }
    }
    // contact shadow under the bead
    shadedDisc(dl, ImVec2(c.x + r * 0.15f, c.y + r * 0.45f), r * 1.25f, ImVec2(c.x + r * 0.15f, c.y + r * 0.45f),
               IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 0), segs);
    // the sphere: grey glass when dark, light blue from within when lit
    ImVec2 light(c.x - r * 0.35f, c.y - r * 0.38f);
    auto mixc = [&](float g, float bl) {                     // grey g (0..1) blended toward light blue by bl
        const float lr = gLampMono ? 1.0f : gLampCol[0], lg = gLampMono ? 1.0f : gLampCol[1], lb = gLampMono ? 1.0f : gLampCol[2];
        int R_ = (int)(255 * (g * (1 - bl) + lr * bl));
        int G_ = (int)(255 * (g * (1 - bl) + lg * bl));
        int B_ = (int)(255 * (g * (1 - bl) + lb * bl));
        return IM_COL32(R_, G_, B_, 255);
    };
    shadedDisc(dl, c, r, light, mixc(0.55f + 0.45f * on, 0.85f * on), mixc(0.10f + 0.20f * on, 0.9f * on), segs);
    // rim light (glass), and a tight specular
    dl->AddCircle(c, r - 0.5f, on > 0.1f ? LB(0.25f + 0.45f * on) : W(0.10f), segs, 1.0f);
    shadedDisc(dl, light, r * 0.34f, light, IM_COL32(255, 255, 255, (int)(255 * (0.75f + 0.25f * on))), IM_COL32(255, 255, 255, 0), 32);
}

// The circle's transducer light, seen under glass: not a bead but a point of
// light. A white-hot core, two soft glows, a fine cross of rays and a hairline
// halo, all swelling with the signal; quiet rings travel out with the level.
static void glowLamp(ImDrawList* dl, ImVec2 c, float r0, float sig, float lvl, float seed) {
    float t = (float)ImGui::GetTime();
    float on = std::min(1.0f, std::fabs(sig) * 1.3f);
    float br = 0.5f + 0.5f * std::sin(t * 1.3f + seed * 7.0f);          // a slow breath, so it is alive at rest
    float e = std::min(1.0f, 0.22f + 0.06f * br + 0.78f * on);          // how bright it burns
    shadedDisc(dl, c, r0 * (5.0f + 6.0f * on), c, W(0.05f + 0.13f * e), W(0.0f), 48);    // wide bloom
    shadedDisc(dl, c, r0 * (2.0f + 1.4f * on), c, W(0.16f + 0.34f * e), W(0.0f), 40);    // inner glow
    // rays: a fine four-point star, fading along its length
    const float len = r0 * (2.6f + 5.5f * on), wd = std::max(0.6f, r0 * 0.07f);
    for (int a = 0; a < 4; a++) {
        float ang = a * 1.5707963f + 0.7853982f, cx = std::cos(ang), cy = std::sin(ang);
        const int steps = 6;
        for (int i = 0; i < steps; i++) {
            float f0 = (float)i / steps, f1 = (float)(i + 1) / steps, al = (1.0f - f0) * (1.0f - f0) * (0.10f + 0.40f * e);
            dl->AddLine(ImVec2(c.x + cx * len * f0, c.y + cy * len * f0), ImVec2(c.x + cx * len * f1, c.y + cy * len * f1), W(al), wd);
        }
    }
    if (lvl > 0.04f) {
        float ol = std::min(1.0f, lvl * 1.5f);
        for (int j = 0; j < 3; j++) {
            float ph = std::fmod(t * (0.9f + 0.6f * lvl) + seed + j / 3.0f, 1.0f);
            dl->AddCircle(c, r0 * (1.2f + ph * (2.6f + 3.6f * lvl)), W((1.0f - ph) * (1.0f - ph) * 0.16f * ol), 48, 1.0f);
        }
    }
    dl->AddCircle(c, r0 * (1.55f + 0.5f * on), W(0.10f + 0.22f * e), 40, 1.0f);            // hairline halo
    float rc = r0 * (0.50f + 0.30f * on);
    shadedDisc(dl, c, rc * 1.9f, c, W(0.55f + 0.45f * e), W(0.0f), 32);                    // soft-edged core
    dl->AddCircleFilled(c, rc * 0.62f, W(0.80f + 0.20f * e), 24);
}

// ── AVA Circle: the round bed seen from above ──
// An inner disc and an outer ring, each in four quadrants; every piece is one
// transducer. Same glass as the octagon: white rounded pads that breathe with
// their level, a bead at the transducer that ripples with its signal. Click a
// pad to feel that transducer (PING).
static bool  gCircSpin = false;   // Settings > OUTPUT > Slow turn (circle_spin.txt)
static int   gCircLay = 0;        // Settings > BED > Layout: 0 two rings, 1 centre disc, 2 dots (circle_center.txt)
static float gCircTurn = 0;       // how far the slow turn has carried the view
// ── Hairline layout: the round bed as an isometric line drawing, after the
// AVA S1 figure in the press kit. A fluted plinth carries eight cushions (an
// inner disc and an outer ring, in quarters) with a transducer puck on the
// deck under each. Cushions shake with their transducer; the one under the
// pointer lifts and goes clear over its puck. One stroke, five greys.
// lvl / sig: each transducer's level (0..1) and newest signal sample (-1..1).
// Returns the cushion under the pointer, or -1.
static int drawHairlineBed(ImDrawList* dl, ImVec2 c, float Rpx, const float* lvl, const float* sig, const bool* wiredCh, const bool* heldCh, bool canHover) {
    const float WR = 50, RI = 23, G = 1.1f, PB = 11, T = 5.5f, LIFT = 1.6f, AMP = 0.42f, AXY = 0.12f;   // a small lift, a light tremble
    const ImU32 PLATE = IM_COL32(8, 9, 10, 255), HI = IM_COL32(208, 214, 224, 255), EDGE = IM_COL32(91, 93, 100, 255),
                LO = IM_COL32(41, 41, 45, 255);
    const float SW = 1.2f;
    typedef std::vector<ImVec2> Poly;
    struct Part { int tier, q; Poly pts, crease, nrm; float x, y, depth; };
    static std::vector<Part> parts;
    static float own[8] = {0};
    if (parts.empty()) {
        auto arc = [](float r, float a0, float a1, float g, int n, Poly& out, bool rev) {
            float d = std::asin(std::min(0.9f, g / 2 / r)) * 57.29578f;
            Poly t;
            for (int k = 0; k <= n; k++) { float a = (a0 + d + (a1 - a0 - 2 * d) * k / n) * 0.01745329f; t.push_back(ImVec2(r * std::cos(a), r * std::sin(a))); }
            if (rev) std::reverse(t.begin(), t.end());
            out.insert(out.end(), t.begin(), t.end());
        };
        auto area = [](const Poly& p) { float t = 0; for (size_t i = 0; i < p.size(); i++) { const ImVec2& a = p[i]; const ImVec2& b = p[(i + 1) % p.size()]; t += a.x * b.y - b.x * a.y; } return t; };
        for (int tier = 0; tier < 2; tier++)
            for (int q = 0; q < 4; q++) {
                // quarters centred up, right, down, left on screen, as the other layouts
                float a0 = 90.0f * q - 180.0f, a1 = a0 + 90.0f, m = (a0 + 45.0f) * 0.01745329f;
                Poly raw;
                if (!tier) { float cc = G / 2 * 1.41421356f; raw.push_back(ImVec2(cc * std::cos(m), cc * std::sin(m))); arc(RI - G / 2, a0, a1, G, 24, raw, false); }
                else { arc(WR, a0, a1, G, 40, raw, false); arc(RI + G / 2, a0, a1, G, 24, raw, true); }
                // round every corner
                Poly pts; const int n = (int)raw.size();
                for (int i = 0; i < n; i++) {
                    ImVec2 a = raw[(i + n - 1) % n], pp = raw[i], b = raw[(i + 1) % n];
                    float la = std::hypot(a.x - pp.x, a.y - pp.y), lb = std::hypot(b.x - pp.x, b.y - pp.y);
                    float t = std::min(1.4f, std::min(la / 2, lb / 2));
                    ImVec2 p1(pp.x + (a.x - pp.x) / la * t, pp.y + (a.y - pp.y) / la * t), p2(pp.x + (b.x - pp.x) / lb * t, pp.y + (b.y - pp.y) / lb * t);
                    for (int k = 0; k <= 3; k++) {
                        float u = k / 3.0f, w = 1 - u;
                        ImVec2 v(w * w * p1.x + 2 * w * u * pp.x + u * u * p2.x, w * w * p1.y + 2 * w * u * pp.y + u * u * p2.y);
                        if (pts.empty() || std::hypot(v.x - pts.back().x, v.y - pts.back().y) > 1e-3f) pts.push_back(v);
                    }
                }
                if (pts.size() > 1 && std::hypot(pts[0].x - pts.back().x, pts[0].y - pts.back().y) <= 1e-3f) pts.pop_back();
                Part pt; pt.tier = tier; pt.q = q; pt.pts = pts;
                // the crease is inset from the sharp outline: insetting the rounded one
                // folds over itself at the corners
                const float sgn = area(raw) > 0 ? 1.0f : -1.0f; const int m2 = (int)raw.size();
                for (int i = 0; i < m2; i++) {
                    ImVec2 a = raw[i], b = raw[(i + 1) % m2], cc = raw[(i + m2 - 1) % m2];
                    // a true inset: along the bisector of the two edges' normals, and
                    // further at a corner, so the line keeps its distance from both edges
                    float e1x = a.x - cc.x, e1y = a.y - cc.y, l1 = std::hypot(e1x, e1y); if (l1 < 1e-6f) l1 = 1;
                    float e2x = b.x - a.x, e2y = b.y - a.y, l2 = std::hypot(e2x, e2y); if (l2 < 1e-6f) l2 = 1;
                    float n1x = e1y / l1 * sgn, n1y = -e1x / l1 * sgn, n2x = e2y / l2 * sgn, n2y = -e2x / l2 * sgn;
                    float nx = n1x + n2x, ny = n1y + n2y, l = std::hypot(nx, ny); if (l < 1e-6f) { nx = n1x; ny = n1y; l = 1; }
                    nx /= l; ny /= l;
                    float miter = 1.0f / std::max(0.5f, nx * n1x + ny * n1y);
                    pt.crease.push_back(ImVec2(a.x - nx * 1.5f * miter, a.y - ny * 1.5f * miter));
                    pt.nrm.push_back(ImVec2(nx * miter, ny * miter));
                }
                float rr = tier ? (WR + RI) / 2 : RI * 0.55f, cx = 0, cy = 0;
                for (const ImVec2& v : raw) { cx += v.x; cy += v.y; }
                pt.x = rr * std::cos(m); pt.y = rr * std::sin(m); pt.depth = (cx + cy) / raw.size();
                parts.push_back(pt);
            }
    }
    // the camera: straight down from above, the quarters facing up, right, down, left.
    // Height does not show from here, so a cushion that lifts or shakes swells
    // a touch about its own centre instead.
    const float S = Rpx * 0.96f / WR, ca = 0.70710678f, sa = 0.70710678f, kk = 1.0f, zf = 0.0f;
    const float ox = c.x, oy = c.y;
    auto P = [&](float x, float y, float z) { return ImVec2(ox + S * (x * ca - y * sa), oy + S * ((x * sa + y * ca) * kk - z * zf)); };
    auto faces = [&](float nx, float ny) { return nx * sa + ny * ca >= -1e-6f; };
    auto hullOf = [](Poly pts) {
        std::sort(pts.begin(), pts.end(), [](const ImVec2& a, const ImVec2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
        auto cr = [](const ImVec2& o, const ImVec2& a, const ImVec2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
        Poly lo, up;
        for (const ImVec2& q : pts) { while (lo.size() > 1 && cr(lo[lo.size() - 2], lo.back(), q) <= 0) lo.pop_back(); lo.push_back(q); }
        for (int i = (int)pts.size() - 1; i >= 0; i--) { while (up.size() > 1 && cr(up[up.size() - 2], up.back(), pts[i]) <= 0) up.pop_back(); up.push_back(pts[i]); }
        lo.pop_back(); up.pop_back(); lo.insert(lo.end(), up.begin(), up.end());
        return lo;
    };
    auto plate = [&](const Poly& q, ImU32 stroke, bool fill, bool convex) {
        if (q.size() < 3) return;
        if (fill) { if (convex) dl->AddConvexPolyFilled(q.data(), (int)q.size(), PLATE); else dl->AddConcavePolyFilled(q.data(), (int)q.size(), PLATE); }
        dl->AddPolyline(q.data(), (int)q.size(), stroke, ImDrawFlags_Closed, SW);
    };
    auto drum = [&](float cx, float cy, float r, float z0, float z1, int n, ImU32 stroke) {
        Poly q;
        for (int k = 0; k < n; k++) { float a = k * 6.2831853f / n; q.push_back(P(cx + r * std::cos(a), cy + r * std::sin(a), z0)); q.push_back(P(cx + r * std::cos(a), cy + r * std::sin(a), z1)); }
        plate(hullOf(q), stroke, true, true);
    };

    // the pointer picks a cushion, tested against the rest pose
    int over = -1;
    if (canHover) {
        ImVec2 mp = ImGui::GetIO().MousePos;
        float X = (mp.x - ox) / S, Y = ((mp.y - oy) / S + T * zf) / kk;
        float x = X * ca + Y * sa, y = -X * sa + Y * ca, r = std::hypot(x, y);
        if (r <= WR + 2) {
            int q = (int)std::floor((std::atan2(y, x) * 57.29578f + 180.0f) / 90.0f); q = ((q % 4) + 4) % 4;
            over = (r < RI ? 0 : 4) + q;
        }
    }
    const float dt = ImGui::GetIO().DeltaTime, tNow = (float)ImGui::GetTime();

    // the plinth: a drum, fluted where it faces the viewer; then the deck's edge
    drum(0, 0, WR - 0.8f, -PB, 0, 96, EDGE);
    for (int k = 0; k < 90; k++) {
        float a = k * 4 * 0.01745329f, x = (WR - 0.8f) * std::cos(a), y = (WR - 0.8f) * std::sin(a);
        if (zf > 0.01f && std::cos(a) * sa + std::sin(a) * ca > 0.12f) dl->AddLine(P(x, y, -PB + 0.6f), P(x, y, -0.7f), LO, SW);
    }
    { Poly q; for (int k = 0; k < 96; k++) { float a = k * 6.2831853f / 96; q.push_back(P((WR - 0.8f) * std::cos(a), (WR - 0.8f) * std::sin(a), 0)); } plate(q, LO, false, true); }

    // a transducer puck on the deck under every cushion
    float e[8];
    for (int i = 0; i < 8; i++) {
        const Part& pt = parts[i];
        own[i] += ((i == over || heldCh[i] ? LIFT : 0.0f) - own[i]) * std::min(1.0f, dt * 9.0f);
        e[i] = std::max(std::min(1.0f, lvl[i] * 1.3f), own[i] / LIFT);
        drum(pt.x, pt.y, 2.6f, 0, 1.6f, 24, EDGE);
        ImVec2 d = P(pt.x, pt.y, 1.6f);
        dl->AddEllipseFilled(d, ImVec2(1.1f * S, 1.1f * S * kk), (e[i] > 0.10f || heldCh[i]) ? HI : EDGE, 0, 16);
    }

    // the cushions, far to near
    // (a ring quarter wraps round the disc, so its centre does not say what it
    // hides: the order is fixed. Far ring, side rings, the disc, near ring.)
    const int order[8] = {4, 7, 5, 0, 3, 1, 2, 6};
    for (int oi = 0; oi < 8; oi++) {
        const int i = order[oi]; const Part& pt = parts[i];
        const float w = tNow * 6.0f * 6.2831853f + i * 0.9f;
        const float drive = std::min(1.0f, lvl[i] * 1.3f);
        const float z = own[i] + drive * AMP * (1.0f + sig[i]);   // rides the transducer's own signal
        const float sc = 1.0f + 0.012f * own[i] + 0.006f * std::min(1.0f, drive * 5.0f) * sig[i];
        const float dx = drive * AXY * std::sin(w * 1.31f + 0.7f), dy = drive * AXY * std::cos(w * 1.73f + i);
        auto TP = [&](const ImVec2& a, float zz) { return P(pt.x + (a.x - pt.x) * sc + dx, pt.y + (a.y - pt.y) * sc + dy, zz); };
        const bool clear = own[i] / LIFT > 0.5f, hi = i == over || heldCh[i];
        const ImU32 st = hi ? HI : (wiredCh[i] ? EDGE : LO);
        const int n = (int)pt.pts.size();
        float ar = 0; for (int j = 0; j < n; j++) { const ImVec2& a = pt.pts[j]; const ImVec2& b = pt.pts[(j + 1) % n]; ar += a.x * b.y - b.x * a.y; }
        const float sgn = ar > 0 ? 1.0f : -1.0f;
        // the walls that face the viewer, then the top over them
        Poly run;
        auto flush = [&]() {
            if (run.size() > 1) {
                Poly q;
                for (const ImVec2& a : run) q.push_back(TP(a, z + T));
                for (int j = (int)run.size() - 1; j >= 0; j--) q.push_back(TP(run[j], z));
                if (zf > 0.01f) plate(q, st, !clear, false);
            }
            run.clear();
        };
        for (int j = 0; j < n; j++) {
            const ImVec2& a = pt.pts[j]; const ImVec2& b = pt.pts[(j + 1) % n];
            if (faces((b.y - a.y) * sgn, -(b.x - a.x) * sgn)) { if (run.empty()) run.push_back(a); run.push_back(b); } else flush();
        }
        flush();
        Poly top, cr;
        for (const ImVec2& a : pt.pts) top.push_back(TP(a, z + T));
        for (const ImVec2& a : pt.crease) cr.push_back(TP(a, z + T));
        plate(top, st, !clear, false);
        // a breath of light in the cushion while its transducer works: barely
        // there, rising with the level and flickering with the signal itself
        if (!clear && drive > 0.01f) {
            const float fl = std::min(1.0f, drive * 4.0f) * (0.030f + 0.055f * std::fabs(sig[i]));
            dl->AddConcavePolyFilled(top.data(), (int)top.size(), IM_COL32(208, 214, 224, (int)(255 * fl)));
        }
        dl->AddPolyline(cr.data(), (int)cr.size(), LO, ImDrawFlags_Closed, SW);
        // vibration, quietly: the crease line shivers as two faint echoes of
        // itself, a hair inside and outside, and soft rings travel out from the
        // transducer. Both fade in with the transducer's level and are gone at rest.
        if (drive > 0.01f) {
            // how visible it is saturates early, so quiet music still shows; how far it
            // moves stays small, and follows the transducer's own waveform
            const float vis = std::min(1.0f, drive * 5.0f);
            // (the echoes are the crease moved along its own normals, so they follow
            // its shape and never leave the cushion, corners included)
            const float amp = 0.10f + 0.22f * drive, ph = 0.5f + 0.5f * sig[i];
            for (int g = 0; g < 2; g++) {
                const float off = (g ? 1.0f : -0.75f) * amp * (0.35f + 0.65f * (g ? ph : 1.0f - ph));
                Poly gq;
                for (size_t j = 0; j < pt.crease.size(); j++) {
                    const ImVec2 a(pt.crease[j].x - pt.nrm[j].x * off, pt.crease[j].y - pt.nrm[j].y * off);
                    gq.push_back(P(pt.x + (a.x - pt.x) * sc + dx, pt.y + (a.y - pt.y) * sc + dy, z + T));
                }
                dl->AddPolyline(gq.data(), (int)gq.size(), IM_COL32(140, 144, 152, (int)(200 * vis * (0.25f + 0.75f * (g ? ph : 1.0f - ph)))), ImDrawFlags_Closed, SW);
            }
            const ImVec2 dc = P(pt.x + dx, pt.y + dy, z + T);
            for (int g = 0; g < 2; g++) {
                float rp = std::fmod(tNow * (0.55f + 0.35f * drive) + i * 0.37f + g * 0.5f, 1.0f);
                float rr = (2.0f + rp * (5.0f + 5.0f * drive)) * S;
                dl->AddEllipse(dc, ImVec2(rr, rr * kk), IM_COL32(208, 214, 224, (int)(130 * vis * (1.0f - rp) * (1.0f - rp))), 0, 40, SW);
            }
        }
        // a very soft light at the transducer: a few faint discs laid over each
        // other, always just there, a touch brighter while it works
        if (!clear && wiredCh[i]) {
            const ImVec2 lc = P(pt.x + dx, pt.y + dy, z + T);
            const float glow = 0.55f + 0.45f * std::min(1.0f, drive * 3.0f);
            for (int g = 5; g >= 1; g--) {
                const float rr = (1.1f + g * 1.0f) * S;
                dl->AddEllipseFilled(lc, ImVec2(rr, rr * kk), IM_COL32(208, 214, 224, (int)(255 * 0.020f * glow)), 0, 40);
            }
        }
        if (!clear) dl->AddEllipseFilled(P(pt.x + dx, pt.y + dy, z + T), ImVec2(1.1f * S, 1.1f * S * kk), e[i] > 0.10f ? HI : EDGE, 0, 16);
    }
    return over;
}

static bool gVisLights = true;        // Visual: the transducers' lights over the picture (vis_lights.txt)
static bool gCircLightsOnly = false;  // set while the Visual tab draws the circle: lights, no glass, no clicks
static void drawCircleBed(ImDrawList* dl, ImVec2 c, float R) {
    if (gOctStyle == 2) return;
    // the view sits 45 degrees round, so the transducers line up straight: up,
    // right, down, left. With Slow turn on it drifts round, one turn in ~2 min.
    static bool spinLoaded = false;
    if (!spinLoaded) {
        spinLoaded = true;
        if (FILE* f = fopen(appSupportFile("circle_spin.txt").c_str(), "r")) { int v = 0; if (fscanf(f, "%d", &v) == 1) gCircSpin = v == 1; fclose(f); }
        if (FILE* f = fopen(appSupportFile("circle_center.txt").c_str(), "r")) { int v = 0; if (fscanf(f, "%d", &v) == 1) gCircLay = std::min(4, std::max(0, v)); fclose(f); }
    }
    if (gCircSpin) gCircTurn = std::fmod(gCircTurn + ImGui::GetIO().DeltaTime * 0.05f, 6.2831853f);
    // the lights stay put (straight: up, right, down, left); with Slow turn on
    // it is the glass that moves over them, the two rings in opposite directions
    const float rot = -0.78539816f;
    const float ringRot[2] = {rot - gCircTurn * 1.3f, rot + gCircTurn};
    gLampMono = true;                                      // black and white only
    struct MonoOff { ~MonoOff() { gLampMono = false; } } monoOff;
    const bool outline = gOctStyle == 1;
    const float h = std::max(3.0f, R * 0.011f);            // half the gap: the octagon's padding
    const float rc = std::max(5.0f, R * 0.030f);           // corner radius, as the octagon's pads
    const float split = 0.585f * R;                        // where the inner disc meets the outer ring
    // inner pieces run to a rounded tip at the hub; outer ones are ring quarters
    const float rIn[2]  = {1.41421356f * (h + rc) - rc, split + h};
    const float rOut[2] = {split - h, 0.96f * R};
    const int baseAlpha[2] = {205, 150};                   // outer more transparent, like the octagon's rings
    const float kHalfPi = 1.5707963f, kTwoPi = 6.2831853f;
    float tNow = (float)ImGui::GetTime();

    // each layer's own signal for the beads (inner follows ROOT, outer HEART)
    const int sN = Engine::kScopeLen, sW = gEngine.scopeW.load(std::memory_order_relaxed);
    const int layerZone[2] = {ROOT, HEART};
    float layerLvl[2] = {std::max(gEngine.meter[2 + FEET].load(), std::max(gEngine.meter[2 + ROOT].load(), gEngine.meter[2 + BELLY].load())),
                         std::max(gEngine.meter[2 + HEART].load(), gEngine.meter[2 + HEAD].load())};
    float sigPk[2];
    for (int l = 0; l < 2; l++) {
        float pk = 0.02f;
        for (int i = 1; i <= 96; i++) pk = std::max(pk, std::fabs(gEngine.vibScope[layerZone[l]][(sW - i + sN) % sN]));
        sigPk[l] = pk;
    }

    ImVec2 m = ImGui::GetIO().MousePos;
    float md = std::sqrt((m.x - c.x) * (m.x - c.x) + (m.y - c.y) * (m.y - c.y));
    float ma = std::atan2(m.y - c.y, m.x - c.x);
    bool canHover = !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive() &&
                    !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const int nDev = gOut.running() ? gOut.activeChannels : 0;

    // the sound comes from underneath: one big light under the whole bed that
    // swells with the music, and a light under every transducer pulsing with
    // its own output, seen through the glass and spilling out between the pads
    ImVec2 lampP[8]; float lampL[8];                       // where each light sits, and how hard it is driven
    for (int k = 0; k < 8; k++) {
        int ring = k < 4 ? 0 : 1, q = k & 3;
        int ch = gEngine.params.circChan[k].load();
        lampL[k] = (ch >= 0 && ch < nDev) ? std::min(1.0f, gOut.chanPeak[ch].load() * 1.6f) : std::min(1.0f, layerLvl[ring]);
        float rm = ring ? 0.5f * (rIn[1] + rOut[1]) : 0.56f * rOut[0], am = -kHalfPi + (q + 0.5f) * kHalfPi + rot;
        lampP[k] = ImVec2(c.x + rm * std::cos(am), c.y + rm * std::sin(am));
    }
    const float causR = R * 0.105f;
    // The glass's colours, by which way a point faces the light (1 = toward it,
    // upper left): cool blue there, through violet and magenta, to warm peach
    // on the far side, where the light that crossed the glass pools.
    auto glassPal = [](float sh, float& r, float& g, float& b) {
        static const float st[5][4] = {{0.00f, 255, 206, 160}, {0.30f, 255, 70, 150}, {0.58f, 165, 80, 255}, {0.82f, 70, 120, 255}, {1.00f, 120, 200, 255}};
        sh = std::min(1.0f, std::max(0.0f, sh));
        int i = 0; while (i < 3 && sh > st[i + 1][0]) i++;
        float u = (sh - st[i][0]) / (st[i + 1][0] - st[i][0]); u = std::min(1.0f, std::max(0.0f, u));
        r = st[i][1] + (st[i + 1][1] - st[i][1]) * u; g = st[i][2] + (st[i + 1][2] - st[i][2]) * u; b = st[i][3] + (st[i + 1][3] - st[i][3]) * u;
    };
    // dispersion: glass splits the light it bends, so refracted light at the
    // edges comes out as a spectrum. h = place in the rainbow, sat = how far
    // from white.
    auto spectral = [](float h, float sat, int alpha) {
        h -= std::floor(h);
        float r = std::min(1.0f, std::max(0.0f, std::fabs(h * 6.0f - 3.0f) - 1.0f));
        float g = std::min(1.0f, std::max(0.0f, 2.0f - std::fabs(h * 6.0f - 2.0f)));
        float b = std::min(1.0f, std::max(0.0f, 2.0f - std::fabs(h * 6.0f - 4.0f)));
        sat = std::min(1.0f, std::max(0.0f, sat));
        return IM_COL32((int)(255 * (1 - sat + sat * r)), (int)(255 * (1 - sat + sat * g)), (int)(255 * (1 - sat + sat * b)), alpha);
    };
    // light under the glass, as seen at a point on a pane edge: thick glass
    // gathers it there, so an edge brightens as it passes over a light
    auto caustic = [&](ImVec2 v) {
        float s = 0;
        for (int l = 0; l < 8; l++) {
            float dx = v.x - lampP[l].x, dy = v.y - lampP[l].y;
            s += (0.22f + 0.78f * lampL[l]) * std::exp(-(dx * dx + dy * dy) / (causR * causR));
        }
        return std::min(1.0f, s);
    };
    if (gCircLightsOnly) {
        // Visual: only the eight lights, floating over the picture where the
        // transducers are. The pointer belongs to the visual here.
        if (gVisLights)
            for (int k = 0; k < 8; k++) {
                int ring = k < 4 ? 0 : 1;
                float sig = gEngine.vibScope[layerZone[ring]][(sW - 1 - (k & 3) * 3 + sN) % sN] / sigPk[ring] * std::min(1.0f, lampL[k] * 4.0f);
                glowLamp(dl, lampP[k], std::max(4.0f, R * 0.017f), sig, lampL[k], (k & 3) * 0.37f + ring * 0.9f);
            }
        return;
    }
    if (gCircLay == 4) {
        float sg[8]; bool wr[8], hd[8];
        for (int k = 0; k < 8; k++) {
            int ring = k < 4 ? 0 : 1, ch = gEngine.params.circChan[k].load();
            float sv = gEngine.vibScope[layerZone[ring]][(sW - 1 - (k & 3) * 3 + sN) % sN] / sigPk[ring];
            sg[k] = std::max(-1.0f, std::min(1.0f, sv));
            wr[k] = ch >= 0; hd[k] = ch >= 0 && gOut.pingChan.load() == ch;
        }
        int hk = drawHairlineBed(dl, c, R, lampL, sg, wr, hd, canHover);
        if (hk >= 0) {
            int ch = gEngine.params.circChan[hk].load();
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ch >= 0) ImGui::SetTooltip("%s  ·  Ch %d\nclick to feel this transducer", kCircNames[hk], ch + 1);
            else ImGui::SetTooltip("%s  ·  not wired (Settings > CHANNELS)", kCircNames[hk]);
            if (ImGui::IsMouseClicked(0) && ch >= 0 && ch < nDev) gOut.ping(ch);
        }
        return;
    }
    if (!outline) {
        float all = std::min(1.0f, std::max(layerLvl[0], layerLvl[1]));
        float breath = 0.5f + 0.5f * std::sin(tNow * 1.1f);
        shadedDisc(dl, c, R * (1.05f + 0.18f * all + 0.02f * breath), c,
                   LB(0.03f + 0.02f * breath + 0.14f * all), LB(0.0f), 96);
        for (int k = 7; k >= 0; k--) {
            int ring = k < 4 ? 0 : 1, q = k & 3;
            int ch = gEngine.params.circChan[k].load();
            float lvl = (ch >= 0 && ch < nDev) ? std::min(1.0f, gOut.chanPeak[ch].load() * 1.6f) : std::min(1.0f, layerLvl[ring]);
            float sig = gEngine.vibScope[layerZone[ring]][(sW - 1 - q * 3 + sN) % sN] / sigPk[ring] * std::min(1.0f, lvl * 4.0f);
            float pulse = std::min(1.0f, lvl * (0.80f + 0.20f * std::sin(tNow * 5.0f + q * 1.571f + ring)) + 0.30f * std::fabs(sig));
            float rm = ring ? 0.5f * (rIn[1] + rOut[1]) : 0.56f * rOut[0], am = -kHalfPi + (q + 0.5f) * kHalfPi + rot;
            ImVec2 p(c.x + rm * std::cos(am), c.y + rm * std::sin(am));
            shadedDisc(dl, p, R * (0.24f + 0.08f * ring) * (1.0f + 0.45f * pulse), p,
                       LB(0.02f + 0.22f * pulse), LB(0.0f), 64);
        }
    }

    // Dots layout: the bed as a sunburst of dots. Rings of dots over the inner
    // transducers, rays reaching out over the outer ones, the dots shrinking
    // outwards. Every dot belongs to the transducer beneath it and swells and
    // brightens as that transducer's vibration travels out to it.
    if (gCircLay == 2) {
        const int NA = 32, NR = 14;
        for (int i = 0; i < NR; i++) {
            float fr = (float)i / (float)(NR - 1);
            float rr = R * (0.085f + 0.875f * fr);
            for (int sl = 0; sl < NA; sl++) {
                bool onDot;
                if (i < 2)       onDot = (sl % 4) == (i ? 2 : 0);            // the two tightest rings: 8 dots
                else if (i < 6)  onDot = (sl % 2) == (i & 1);                // inner rings: 16 dots, staggered
                else if (i < 10) onDot = (sl % 2) == 0;                      // 16 rays
                else             onDot = (sl % 4) == 0;                      // the 8 long rays
                if (!onDot) continue;
                float ang = sl * kTwoPi / NA - kHalfPi + 0.39269908f + gCircTurn;   // turned 22.5 degrees: two long rays under each outer section, none lost in a gap
                float rl = ang - (-kHalfPi + rot); rl -= std::floor(rl / kTwoPi) * kTwoPi;
                int ring = rr > split ? 1 : 0, k = (ring ? 4 : 0) + std::min(3, (int)(rl / kHalfPi));
                int ch = gEngine.params.circChan[k].load();
                ImVec2 p0(c.x + rr * std::cos(ang), c.y + rr * std::sin(ang));
                float dist = std::sqrt((p0.x - lampP[k].x) * (p0.x - lampP[k].x) + (p0.y - lampP[k].y) * (p0.y - lampP[k].y)) / R;
                float sv = gEngine.vibScope[layerZone[ring]][(sW - 1 - (int)(dist * 240.0f) + sN) % sN] / sigPk[ring];
                sv = std::max(-1.0f, std::min(1.0f, sv));
                float lvl = lampL[k];
                float e = std::min(1.0f, lvl * (0.40f + 0.75f * std::fabs(sv)));
                bool held = ch >= 0 && gOut.pingChan.load() == ch;
                if (held) e = 1.0f;
                float push = R * 0.014f * sv * std::min(1.0f, lvl * 2.0f);   // the dot rides the wave
                ImVec2 p(c.x + (rr + push) * std::cos(ang), c.y + (rr + push) * std::sin(ang));
                float sz = std::max(1.2f, R * 0.0175f * (1.0f - 0.60f * fr)) * (1.0f + 0.85f * e);
                {   // no dots in the spaces between the sections
                    float base = std::max(1.2f, R * 0.0175f * (1.0f - 0.60f * fr));
                    float cr = rl - std::floor(rl / kHalfPi) * kHalfPi;
                    float dcut = rr * std::sin(std::min(cr, kHalfPi - cr));
                    if (dcut < h + base || std::fabs(rr - split) < h + base) continue;
                }
                float al = 0.24f + 0.76f * e;
                if (ch < 0) al *= 0.45f;
                if (outline) { dl->AddCircle(p, sz, W(al), 20, 1.0f); continue; }
                if (e > 0.25f) shadedDisc(dl, p, sz * 2.6f, p, W(0.22f * (e - 0.25f) / 0.75f), W(0.0f), 20);
                dl->AddCircleFilled(p, sz, W(al), 20);
            }
        }
        // the glass sections are laid over the dots below; they carry the hover and the click
    }

    for (int k = 7; k >= 0; k--) {                         // outer first, as the octagon draws
        int ring = k < 4 ? 0 : 1, q = k & 3;
        float r0 = rIn[ring], r1 = rOut[ring];
        float a0 = -kHalfPi + q * kHalfPi + ringRot[ring], a1 = a0 + kHalfPi;   // Q1 = top right, clockwise
        // corner circles: tangent to the arc and to the cut line set back by h
        float dO = std::asin(std::min(1.0f, (h + rc) / (r1 - rc)));
        float dI = std::asin(std::min(1.0f, (h + rc) / (r0 + rc)));
        auto pol = [&](float r, float a) { return ImVec2(c.x + r * std::cos(a), c.y + r * std::sin(a)); };
        // the outline as one clean clockwise loop (no repeated points: the
        // concave fill needs a simple polygon)
        ImVec2 pts[160]; int np = 0;
        auto arc = [&](ImVec2 o, float r, float s0, float s1, int n) {
            for (int i = 0; i <= n; i++) {
                float t = s0 + (s1 - s0) * (float)i / (float)n;
                ImVec2 v(o.x + r * std::cos(t), o.y + r * std::sin(t));
                if (np > 0 && std::fabs(v.x - pts[np - 1].x) + std::fabs(v.y - pts[np - 1].y) < 0.35f) continue;
                if (np < 160) pts[np++] = v;
            }
        };
        arc(c, r1, a0 + dO, a1 - dO, 48);
        arc(pol(r1 - rc, a1 - dO), rc, a1 - dO, a1 + kHalfPi, 8);
        arc(pol(r0 + rc, a1 - dI), rc, a1 + kHalfPi, a1 - dI + 3.14159265f, 8);
        if (a1 - dI > a0 + dI + 1e-3f) arc(c, r0, a1 - dI, a0 + dI, 32);
        arc(pol(r0 + rc, a0 + dI), rc, a0 + dI + 3.14159265f, a0 + 3 * kHalfPi, 8);
        arc(pol(r1 - rc, a0 + dO), rc, a0 - kHalfPi, a0 + dO, 8);
        if (np > 2 && std::fabs(pts[0].x - pts[np - 1].x) + std::fabs(pts[0].y - pts[np - 1].y) < 0.35f) np--;
        // one-disc layout: the inner four share a single round pane (drawn at
        // k == 0, after all four of their lights, so the lights sit under it)
        const bool disc = gCircLay == 1 && ring == 0;
        if (disc) { np = 0; arc(c, r1, 0.0f, kTwoPi * 95.0f / 96.0f, 95); }

        int ch = gEngine.params.circChan[k].load();
        bool wired = ch >= 0 && ch < nDev;
        // level: the transducer's own output when it is wired, else its layer
        float lvl = wired ? std::min(1.0f, gOut.chanPeak[ch].load() * 1.6f) : std::min(1.0f, layerLvl[ring]);
        float rel = ma - a0; rel -= std::floor(rel / kTwoPi) * kTwoPi;
        bool hov = canHover && md >= r0 && md <= r1 && rel <= kHalfPi;
        bool held = ch >= 0 && gOut.pingChan.load() == ch;
        // what this pane shows and what a click on it tests
        int hk = k, pch = ch; bool pwired = wired, anyCh = ch >= 0; float lvlP = lvl;
        if (disc) {
            hov = false; held = false;
            if (k == 0) {
                // the disc covers four transducers: a click tests the one under the cursor
                float rl = ma - (-kHalfPi + rot); rl -= std::floor(rl / kTwoPi) * kTwoPi;
                hk = std::min(3, (int)(rl / kHalfPi));
                pch = gEngine.params.circChan[hk].load(); pwired = pch >= 0 && pch < nDev;
                hov = canHover && md <= r1;
                anyCh = false;
                for (int l = 0; l < 4; l++) {
                    int cl = gEngine.params.circChan[l].load();
                    if (cl >= 0) { anyCh = true; if (gOut.pingChan.load() == cl) held = true; }
                    lvlP = std::max(lvlP, lampL[l]);
                }
            }
        }

        // audio-reactive glass, the octagon's recipe
        int a = (int)(baseAlpha[ring] * (0.60f + 0.40f * lvlP)
                      + 14.0f * std::sin(q * 1.7f + ring)
                      + (8.0f + 30.0f * lvlP) * std::sin(tNow * 1.6f + q * 1.571f + ring * 1.3f));
        a = std::min(250, std::max(55, a));
        if (!anyCh) a = (int)(a * 0.45f);                  // not wired to any output
        if (hov) { a = std::min(252, a + 44); ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); }
        if (held) a = 252;
        // the transducer: a lamp at the centre of the piece, rippling with its
        // signal. In glass mode it is drawn first, so it sits under the pane.
        auto drawLamp = [&]() {
            float sig = gEngine.vibScope[layerZone[ring]][(sW - 1 - q * 3 + sN) % sN] / sigPk[ring] * std::min(1.0f, lvl * 4.0f);
            if (outline) { rippleDot(dl, lampP[k], std::max(5.0f, R * 0.020f), sig, lvl, q * 0.37f + ring * 0.9f); return; }
            // a swarm of little lights of different sizes, each drifting on its own
            // slow path and twinkling. A few at rest; more wake outward, and they
            // swell and brighten, as the vibration through this transducer rises.
            ImVec2 o = lampP[k];
            // the transducer's own lamp is always there; the swarm rises around it
            glowLamp(dl, o, std::max(4.0f, R * 0.017f), sig, lvl, q * 0.37f + ring * 0.9f);
            const int   N = 760;
            const float drive = std::min(1.0f, lvl * 1.35f);
            const float front = std::max(0.0f, (drive - 0.08f) / 0.92f);   // nothing at rest: they come up after the lamp
            const float cloudR = R * 0.125f * (0.80f + 0.20f * drive);
            const float px = std::max(0.32f, R * 0.00075f);
            auto hash = [&](float n) { float v = std::sin(n) * 43758.5453f; return v - std::floor(v); };
            for (int i = 0; i < N; i++) {
                float f = (i + 0.5f) / N;
                float act = std::min(1.0f, std::max(0.0f, (front - f) / 0.10f));
                if (act <= 0.01f) break;                                  // ordered inside-out: the rest are dark
                float h1 = hash(i * 12.9898f + k * 78.233f), h2 = hash(i * 39.3467f + k * 11.135f), h3 = hash(i * 73.1561f + k * 5.271f);
                // its own path: a slow orbit (either way) with a breathing radius
                float th = i * 2.3999632f + k * 0.7f + tNow * (0.10f + 0.55f * h3) * (h1 < 0.5f ? 1.0f : -1.0f);
                float rad = std::sqrt(f) * (1.0f + 0.22f * std::sin(tNow * (0.5f + 1.3f * h1) + h2 * 6.2831853f));
                int di = (int)(std::sqrt(f) * 150.0f) + (int)(h1 * 6.0f);
                float sv = gEngine.vibScope[layerZone[ring]][(sW - 1 - di + sN) % sN] / sigPk[ring];
                float vib = std::min(1.0f, std::fabs(sv)) * std::min(1.0f, lvl * 4.0f);
                float rr = R * 0.022f + cloudR * rad * (1.0f + 0.12f * sv * drive);
                // sizes: mostly dust, a few clearly larger lights
                float big = h2 * h2 * h2 * h2;
                float sz = px * (0.55f + 0.5f * h1 + 2.6f * big) * (1.0f + 0.8f * vib * act);
                float tw = 0.60f + 0.40f * std::sin(tNow * (1.5f + 4.5f * h3) + h1 * 40.0f);   // twinkle
                float al = act * (0.12f + 0.48f * vib) * (1.0f - 0.50f * std::sqrt(f)) * tw;
                al = std::min(1.0f, al);
                ImVec2 pt(o.x + rr * std::cos(th), o.y + rr * std::sin(th));
                if (sz > 1.6f) {
                    shadedDisc(dl, pt, sz * 2.0f, pt, W(al * 0.20f), W(0.0f), 12);    // a soft halo on the larger ones
                    dl->AddCircleFilled(pt, sz, W(al), 12);
                } else {
                    dl->AddRectFilled(ImVec2(pt.x - sz, pt.y - sz), ImVec2(pt.x + sz, pt.y + sz), W(al), sz * 0.9f);
                }
            }
        };
        // Grill layout: the same eight sections, with the same spacing as the
        // glass, each one filled with horizontal grill bars. The bars light with
        // the section's transducer and ripple as its vibration passes along them.
        if (gCircLay == 3) {
            const int NB = 26;
            const float pitch = 2.0f * 0.96f * R / NB, th = pitch * 0.46f;
            ImVec2 uv = dl->_Data->TexUvWhitePixel;
            auto cross = [&](float y, float* xs) {             // where a level crosses the section's outline
                int nx = 0;
                for (int j = 0; j < np && nx < 16; j++) {
                    ImVec2 p0 = pts[j], p1 = pts[(j + 1) % np];
                    if ((p0.y <= y) == (p1.y <= y)) continue;
                    xs[nx++] = p0.x + (p1.x - p0.x) * (y - p0.y) / (p1.y - p0.y);
                }
                std::sort(xs, xs + nx);
                return nx & ~1;
            };
            for (int i = 0; i < NB; i++) {
                float y = c.y + (i - (NB - 1) * 0.5f) * pitch;
                // each bar is cut along the section's own edge, so the spaces
                // between sections are exactly the glass layout's
                float xt[16], xb[16];
                int nt = cross(y - th * 0.5f, xt), nb = cross(y + th * 0.5f, xb);
                if (nt != nb || nt == 0) continue;             // a row that only clips a corner
                for (int m = 0; m + 1 < nt; m += 2) {
                    float len = std::max(xt[m + 1] - xt[m], xb[m + 1] - xb[m]);
                    if (len < th * 0.5f) continue;
                    const int S = std::min(14, std::max(1, (int)(len / (R * 0.045f))));
                    dl->PrimReserve(S * 6, (S + 1) * 2);
                    unsigned base = dl->_VtxCurrentIdx;
                    for (int j = 0; j <= S; j++) {
                        float f = (float)j / S;
                        float xT = xt[m] + (xt[m + 1] - xt[m]) * f, xB = xb[m] + (xb[m + 1] - xb[m]) * f, x = 0.5f * (xT + xB);
                        float px = x - lampP[k].x, py = y - lampP[k].y;
                        float dist = std::sqrt(px * px + py * py) / R;
                        float sv = gEngine.vibScope[layerZone[ring]][(sW - 1 - (int)(dist * 240.0f) + sN) % sN] / sigPk[ring];
                        sv = std::max(-1.0f, std::min(1.0f, sv));
                        float e = held ? 1.0f : std::min(1.0f, lvl * (0.40f + 0.75f * std::fabs(sv)));
                        float g = 0.20f + 0.80f * e;
                        if (ch < 0) g *= 0.5f;
                        if (hov) g = std::min(1.0f, g + 0.14f);
                        // the ripple fades out at the cut ends, so the edges stay clean
                        float off = pitch * 0.14f * sv * std::min(1.0f, lvl * 2.0f) * std::sin(f * 3.14159265f);
                        int gv = (int)(255 * g);
                        ImU32 col = outline ? IM_COL32(255, 255, 255, gv / 3) : IM_COL32(gv, gv, gv, 255);
                        dl->PrimWriteVtx(ImVec2(xT, y - th * 0.5f + off), uv, col);
                        dl->PrimWriteVtx(ImVec2(xB, y + th * 0.5f + off), uv, col);
                    }
                    for (int j = 0; j < S; j++) {
                        unsigned b = base + j * 2;
                        dl->PrimWriteIdx((ImDrawIdx)b); dl->PrimWriteIdx((ImDrawIdx)(b + 2)); dl->PrimWriteIdx((ImDrawIdx)(b + 3));
                        dl->PrimWriteIdx((ImDrawIdx)b); dl->PrimWriteIdx((ImDrawIdx)(b + 3)); dl->PrimWriteIdx((ImDrawIdx)(b + 1));
                    }
                }
            }
            if (hov) {
                if (ch >= 0) ImGui::SetTooltip("%s  ·  Ch %d\nclick to feel this transducer", kCircNames[k], ch + 1);
                else ImGui::SetTooltip("%s  ·  not wired (Settings > CHANNELS)", kCircNames[k]);
                if (ImGui::IsMouseClicked(0) && wired) gOut.ping(ch);
            }
            continue;
        }
        if (disc && k != 0) { drawLamp(); continue; }
        if (!outline) {
            // the pane floats above the bed: a soft shadow down and to the right
            ImVec2 sp[160];
            for (int pass = 0; pass < 2; pass++) {
                float ox = R * (pass ? 0.011f : 0.022f), oy = R * (pass ? 0.016f : 0.032f);
                for (int i = 0; i < np; i++) sp[i] = ImVec2(pts[i].x + ox, pts[i].y + oy);
                dl->AddConcavePolyFilled(sp, np, IM_COL32(0, 0, 0, pass ? 70 : 38));
            }
            // the slab has thickness: its side wall shows below the top face,
            // with the bottom edge catching a line of light
            {
                const float dep = std::max(3.0f, R * 0.020f);
                for (int i = 0; i < np; i++) sp[i] = ImVec2(pts[i].x, pts[i].y + dep);
                dl->AddConcavePolyFilled(sp, np, IM_COL32(255, 255, 255, 5 + a / 16));
                int v0 = dl->VtxBuffer.Size;
                dl->AddPolyline(sp, np, IM_COL32(255, 255, 255, 255), ImDrawFlags_Closed, 1.2f);
                ImVec2 cc = disc ? c : pol(ring ? 0.5f * (r0 + r1) : 0.56f * r1, 0.5f * (a0 + a1));
                for (int i = v0; i < dl->VtxBuffer.Size; i++) {      // only the lower edge is seen
                    ImDrawVert& v = dl->VtxBuffer[i];
                    float dy = v.pos.y - cc.y, dx = v.pos.x - cc.x, d = std::sqrt(dx * dx + dy * dy) + 1e-4f;
                    float low = std::max(0.0f, dy / d);
                    unsigned al = (unsigned)((v.col >> IM_COL32_A_SHIFT) * 0.50f * low * low * (0.5f + 0.5f * a / 250.0f));
                    v.col = (v.col & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
                }
            }
            if (gCircLay != 2) drawLamp();                 // in the Dots layout the dots are the light
        }
        if (outline) {
            dl->AddConcavePolyFilled(pts, np, IM_COL32(255, 255, 255, a / 10));
            dl->AddPolyline(pts, np, held ? IM_COL32(255, 255, 255, 230) : IM_COL32(255, 255, 255, 40 + a / 4),
                            ImDrawFlags_Closed, held ? 2.5f : 1.0f);
        } else {
            // glass: the pad is a strip between its hub-side edge and its rim-side
            // edge, shaded by the GPU so the light falls off outwards from the hub
            ImVec2 eo[80], ei[80]; int no = 0, ni = 0;
            auto arcB = [&](ImVec2* buf, int& n, ImVec2 o, float r, float s0, float s1, int cnt) {
                for (int i = 0; i <= cnt; i++) {
                    float t = s0 + (s1 - s0) * (float)i / (float)cnt;
                    if (n < 80) buf[n++] = ImVec2(o.x + r * std::cos(t), o.y + r * std::sin(t));
                }
            };
            if (disc) { arcB(eo, no, c, r1, 0.0f, kTwoPi, 79); ei[0] = ei[1] = c; ni = 2; } else {
            arcB(eo, no, pol(r1 - rc, a0 + dO), rc, a0 - kHalfPi, a0 + dO, 8);
            arcB(eo, no, c, r1, a0 + dO, a1 - dO, 48);
            arcB(eo, no, pol(r1 - rc, a1 - dO), rc, a1 - dO, a1 + kHalfPi, 8);
            arcB(ei, ni, pol(r0 + rc, a0 + dI), rc, a0 + 3 * kHalfPi, a0 + dI + 3.14159265f, 8);
            if (a1 - dI > a0 + dI + 1e-3f) arcB(ei, ni, c, r0, a0 + dI, a1 - dI, 32);
            arcB(ei, ni, pol(r0 + rc, a1 - dI), rc, a1 - dI + 3.14159265f, a1 + kHalfPi, 8);
            }
            auto along = [](const ImVec2* buf, int n, float f) {      // point at length fraction f
                float len[80]; len[0] = 0;
                for (int i = 1; i < n; i++) len[i] = len[i - 1] + std::sqrt((buf[i].x - buf[i - 1].x) * (buf[i].x - buf[i - 1].x) + (buf[i].y - buf[i - 1].y) * (buf[i].y - buf[i - 1].y));
                float want = f * len[n - 1];
                int i = 1; while (i < n - 1 && len[i] < want) i++;
                float seg = len[i] - len[i - 1], u = seg > 1e-5f ? (want - len[i - 1]) / seg : 0.0f;
                return ImVec2(buf[i - 1].x + (buf[i].x - buf[i - 1].x) * u, buf[i - 1].y + (buf[i].y - buf[i - 1].y) * u);
            };
            // a dark glass lens: a smoked body that deepens toward its edges, and a
            // band of refracted light just inside each long edge, as thick glass bends
            // the light at its rim. Rows run hub side -> rim side.
            const int N = disc ? 80 : 48, rows = 13;
            const float rowT[rows]   = {0.0f, 0.030f, 0.046f, 0.100f, 0.165f, 0.35f, 0.50f, 0.65f, 0.835f, 0.900f, 0.954f, 0.970f, 1.0f};
            const float rowLoz[rows] = {0.0f, 0.0f,   1.0f,   0.80f,  0.0f,   0.0f,  0.0f,  0.0f,  0.0f,   0.80f,  1.0f,   0.0f,   0.0f};
            const float rowTint[rows]= {150,  150,    138,    118,    100,    84,    76,    84,    100,    118,    138,    150,    150};
            // how far the pooled colour reaches in from each long edge
            const float rowGlow[rows]= {1.0f, 1.0f,   0.96f,  0.80f,  0.58f,  0.24f, 0.06f, 0.24f, 0.58f,  0.80f,  0.96f,  1.0f,   1.0f};
            // across each bright band the colour runs through the spectrum, red at
            // the rim to violet inside; the middle of the pane stays nearly white
            const float rowHue[rows]   = {0.00f, 0.00f, 0.10f, 0.42f, 0.70f, 0.80f, 0.50f, 0.80f, 0.70f, 0.42f, 0.10f, 0.00f, 0.00f};
            const float rowChroma[rows]= {0.55f, 0.55f, 0.16f, 0.30f, 0.50f, 0.08f, 0.03f, 0.08f, 0.50f, 0.30f, 0.16f, 0.55f, 0.55f};
            const float rowEdge[rows]= {1.0f, 1.0f,   0.90f,  0.60f,  0.28f,  0.08f, 0.0f,  0.08f, 0.28f,  0.60f,  0.90f,  1.0f,   1.0f};
            const ImVec2 gc = disc ? c : pol(ring ? 0.5f * (r0 + r1) : 0.56f * r1, 0.5f * (a0 + a1));
            const float gsz = disc ? r1 : 0.5f * (r1 - r0) + 0.35f * r1;   // rough half size of the pane
            // the slice lights with its transducer: a faint wash over the whole pane,
            // a little more around the lamp, in time with the vibration through it
            const float vsig = std::fabs(gEngine.vibScope[layerZone[ring]][(sW - 1 - q * 3 + sN) % sN]) / sigPk[ring];
            const float vibe = std::min(1.0f, lvlP * 1.3f) * (0.50f + 0.50f * std::min(1.0f, vsig));
            const float ak = a / 250.0f;
            auto sstep = [](float e0, float e1, float x) { float t = std::min(1.0f, std::max(0.0f, (x - e0) / (e1 - e0))); return t * t * (3.0f - 2.0f * t); };
            ImVec2 uv = dl->_Data->TexUvWhitePixel;
            for (int pass = 0; pass < 2; pass++) {                    // 0 = smoked body, 1 = refracted light
                dl->PrimReserve((N - 1) * (rows - 1) * 6, N * rows);
                unsigned base = dl->_VtxCurrentIdx;
                for (int i = 0; i < N; i++) {
                    float f = (float)i / (float)(N - 1);
                    ImVec2 pi = along(ei, ni, f), po = along(eo, no, f);
                    // the bright band stops short of the corners, with soft ends
                    float ends = disc ? 1.0f : sstep(0.13f, 0.24f, f) * (1.0f - sstep(0.76f, 0.87f, f));
                    for (int j = 0; j < rows; j++) {
                        float t = rowT[j];
                        ImVec2 v(pi.x + (po.x - pi.x) * t, pi.y + (po.y - pi.y) * t);
                        ImU32 col;
                        if (pass == 0) {
                            // (a disc has no hub edge: its inner rows stay as clear as the middle)
                            col = IM_COL32(0, 0, 0, (int)(rowTint[disc && j < rows / 2 ? rows / 2 : j] * (anyCh ? 1.0f : 0.55f)));
                        } else {
                            float sh = std::min(1.0f, std::max(0.0f, 0.5f + 0.5f * (-0.6f * (v.x - gc.x) - 0.8f * (v.y - gc.y)) / gsz));
                            float side = (j < rows / 2 && ring == 0) ? 0.0f : 1.0f;    // no band at the hub: that edge is only a point
                            // the bands are lit from the upper left, so the pane reads as a solid
                            float al = rowLoz[j] * ends * side * (70.0f + 130.0f * ak + 50.0f * vibe) * (0.42f + 0.78f * sh);
                            // its face is glossy: a soft reflection sweeps in from the lit side
                            al += ak * (2.0f + 16.0f * sh * sh * sh + 28.0f * sstep(0.56f, 0.74f, sh) * (1.0f - 0.55f * sstep(0.74f, 1.0f, sh)));
                            // and light that crossed the slab comes out as a bright line just
                            // inside the far edge
                            if ((j == 1 || j == rows - 2) && !(disc && j == 1)) al += ak * 190.0f * (1.0f - sh) * (1.0f - sh) * ends * ((j == 1 && ring == 0) ? 0.0f : 1.0f);
                            float ca = caustic(v);                              // and its edges bend the light beneath
                            al += ca * ((disc && j < rows / 2 ? 0.0f : rowEdge[j]) * 170.0f + 12.0f);
                            float dd = 1e9f;
                            for (int l = k; l < (disc ? 4 : k + 1); l++)
                                dd = std::min(dd, ((v.x - lampP[l].x) * (v.x - lampP[l].x) + (v.y - lampP[l].y) * (v.y - lampP[l].y)) / (gsz * gsz));
                            al += vibe * (10.0f + 46.0f * std::exp(-dd * 2.4f));
                            // the pooled colour: strongest on the far side (warm) and in a
                            // cooler crescent toward the light, fading to black glass between
                            float gdir = std::max(std::pow(1.0f - sh, 1.5f), 0.70f * sh * sh);
                            float gl = rowGlow[j] * ((disc || ring == 0) && j < rows / 2 ? 0.0f : 1.0f) * (0.25f + 0.75f * ends)
                                     * (36.0f + 150.0f * ak + 60.0f * vibe) * gdir;
                            float pr, pg, pb; glassPal(sh + 0.06f * std::sin(tNow * 0.35f + k), pr, pg, pb);
                            float wsum = al * 0.55f, tot = wsum + gl + 1e-3f;      // the white parts, quieter than before
                            col = IM_COL32((int)((255 * wsum + pr * gl) / tot), (int)((255 * wsum + pg * gl) / tot), (int)((255 * wsum + pb * gl) / tot),
                                           (int)std::min(250.0f, wsum + gl));
                            (void)rowHue; (void)rowChroma;
                        }
                        dl->PrimWriteVtx(v, uv, col);
                    }
                }
                for (int i = 0; i < N - 1; i++)
                    for (int j = 0; j < rows - 1; j++) {
                        unsigned p = base + i * rows + j;
                        dl->PrimWriteIdx((ImDrawIdx)p); dl->PrimWriteIdx((ImDrawIdx)(p + rows)); dl->PrimWriteIdx((ImDrawIdx)(p + rows + 1));
                        dl->PrimWriteIdx((ImDrawIdx)p); dl->PrimWriteIdx((ImDrawIdx)(p + rows + 1)); dl->PrimWriteIdx((ImDrawIdx)(p + 1));
                    }
            }
            // glass edge: a soft bevel, then a hairline rim lit from the upper left
            ImVec2 pc = gc;
            auto litRim = [&](float thick, float gain) {
                int v0 = dl->VtxBuffer.Size;
                dl->AddPolyline(pts, np, IM_COL32(255, 255, 255, 255), ImDrawFlags_Closed, thick);
                for (int i = v0; i < dl->VtxBuffer.Size; i++) {
                    ImDrawVert& v = dl->VtxBuffer[i];
                    float dx = v.pos.x - pc.x, dy = v.pos.y - pc.y, d = std::sqrt(dx * dx + dy * dy) + 1e-4f;
                    float lit = 0.5f + 0.5f * (-0.6f * dx - 0.8f * dy) / d;
                    float far4 = (1.0f - lit) * (1.0f - lit); far4 *= far4;
                    float kk = held ? 0.95f : gain * ((0.22f + 0.78f * lit * lit + 0.55f * far4) * (0.55f + 0.45f * a / 250.0f) + 0.9f * caustic(v.pos));
                    unsigned al = (unsigned)((v.col >> IM_COL32_A_SHIFT) * std::min(1.0f, kk));
                    // the rim is iridescent: its colour runs round the pane
                    if (held) v.col = (v.col & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
                    else {      // the rim carries the same colours, a little toward white
                        float pr, pg, pb; glassPal(lit, pr, pg, pb);
                        v.col = IM_COL32((int)(0.35f * 255 + 0.65f * pr), (int)(0.35f * 255 + 0.65f * pg), (int)(0.35f * 255 + 0.65f * pb), (int)al);
                    }
                }
            };
            {   // the pane's thickness: a dark edge on the side away from the light
                int v0 = dl->VtxBuffer.Size;
                dl->AddPolyline(pts, np, IM_COL32(0, 0, 0, 255), ImDrawFlags_Closed, std::max(3.5f, R * 0.016f));
                for (int i = v0; i < dl->VtxBuffer.Size; i++) {
                    ImDrawVert& v = dl->VtxBuffer[i];
                    float dx = v.pos.x - pc.x, dy = v.pos.y - pc.y, d = std::sqrt(dx * dx + dy * dy) + 1e-4f;
                    float dark = 0.5f - 0.5f * (-0.6f * dx - 0.8f * dy) / d;
                    unsigned al = (unsigned)((v.col >> IM_COL32_A_SHIFT) * 0.80f * dark * dark);
                    v.col = (v.col & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
                }
            }
            litRim(std::max(6.0f, R * 0.030f), 0.17f);
            litRim(std::max(2.5f, R * 0.010f), 0.42f);       // a second, softer line: the rim reads as layered glass
            litRim(held ? 2.5f : 1.3f, 1.0f);
        }

        // the transducer: a bead at the centre of the piece, rippling with its signal
        if (outline && gCircLay != 2) drawLamp();

        if (hov) {
            if (pch >= 0) ImGui::SetTooltip("%s  ·  Ch %d\nclick to feel this transducer", kCircNames[hk], pch + 1);
            else ImGui::SetTooltip("%s  ·  not wired (Settings > CHANNELS)", kCircNames[hk]);
            if (ImGui::IsMouseClicked(0) && pwired) gOut.ping(pch);
        }
    }
}

// ── a slice of the octagon as a slab of thick glass, seen slightly from above
// and lit from the upper left. From the bottom up: its shadow on the floor,
// the slab's underside seen through the body, the side walls that face the
// eye, the top face (clear, a little milkier toward the light), then the
// bevel: a bright edge where the rim faces the light and, on the far side,
// the pale line of light the glass has carried across and let out.
// `a` is the slice's presence 0-255 (level, mute, solo, hover), `lvl` its
// zone's output, `depth` the slab's thickness on screen, `press` 0-1 how far
// it is pushed in.
template <class F> static void recolorFrom(ImDrawList* dl, int v0, F fn) {
    for (int i = v0; i < dl->VtxBuffer.Size; i++) fn(dl->VtxBuffer.Data[i]);
}
static void glassSlab(ImDrawList* dl, const ImVec2* p, int n, float r, int a, float lvl, bool held, float depth, float press) {
    if (n > 8) n = 8;
    const float af = a / 255.0f;
    const ImVec2 Ld(-0.55f, -0.835f);                 // toward the light
    auto A = [&](float v) { return (ImU32)std::min(255.0f, std::max(0.0f, v)); };
    ImVec2 ctr(0, 0);
    for (int i = 0; i < n; i++) { ctr.x += p[i].x; ctr.y += p[i].y; }
    ctr.x /= n; ctr.y /= n;
    const float sink = depth * 0.55f * press;         // a held slab sits lower
    ImVec2 top[8], base[8], sh[8];
    float tmin = 1e9f, tmax = -1e9f;
    for (int i = 0; i < n; i++) {
        top[i] = ImVec2(p[i].x, p[i].y - depth * 0.5f + sink);
        base[i] = ImVec2(p[i].x, p[i].y + depth * 0.5f);
        sh[i] = ImVec2(p[i].x + depth * 0.7f, p[i].y + depth * 1.5f);
        const float t = top[i].x * Ld.x + top[i].y * Ld.y;
        tmin = std::min(tmin, t); tmax = std::max(tmax, t);
    }
    const float tspan = std::max(1.0f, tmax - tmin);

    // shadow on the floor
    roundedPolyPath(dl, sh, n, r);
    dl->PathFillConvex(IM_COL32(0, 0, 0, A(120 * af)));
    // underside
    roundedPolyPath(dl, base, n, r);
    dl->PathFillConvex(IM_COL32(120, 122, 128, A(110 * af)));

    // side walls: only the parts of the rim that face down the screen are
    // seen. They follow the rounded outline point by point, corners included.
    {
        roundedPolyPath(dl, top, n, r);
        static thread_local std::vector<ImVec2> rim;
        rim.assign(dl->_Path.Data, dl->_Path.Data + dl->_Path.Size);
        dl->PathClear();
        const float h = depth - sink;
        const int m = (int)rim.size();
        for (int i = 0; i < m; i++) {
            const ImVec2 &t0 = rim[i], &t1 = rim[(i + 1) % m];
            ImVec2 e(t1.x - t0.x, t1.y - t0.y);
            const float el = std::hypot(e.x, e.y);
            if (el < 1e-3f) continue;
            ImVec2 nrm(e.y / el, -e.x / el);
            const ImVec2 mid((t0.x + t1.x) / 2, (t0.y + t1.y) / 2);
            if (nrm.x * (mid.x - ctr.x) + nrm.y * (mid.y - ctr.y) < 0) { nrm.x = -nrm.x; nrm.y = -nrm.y; }
            if (nrm.y <= 0.0f) continue;
            // walls turned toward the light (the left) are brighter; all of them
            // fall off toward the floor
            const float facing = 0.50f + 0.50f * std::max(0.0f, std::min(1.0f, 0.5f - nrm.x * 0.9f));
            const float show = std::min(1.0f, nrm.y * 3.0f);      // fades out as the rim turns edge-on
            const ImU32 cT = IM_COL32(A(232 * facing), A(236 * facing), A(242 * facing), A(235 * af * show));
            const ImU32 cB = IM_COL32(A(70 * facing), A(72 * facing), A(78 * facing), A(215 * af * show));
            dl->PrimReserve(6, 4);
            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            const ImDrawIdx vi = (ImDrawIdx)dl->_VtxCurrentIdx;
            dl->PrimWriteVtx(t0, uv, cT); dl->PrimWriteVtx(t1, uv, cT);
            dl->PrimWriteVtx(ImVec2(t1.x, t1.y + h), uv, cB); dl->PrimWriteVtx(ImVec2(t0.x, t0.y + h), uv, cB);
            dl->PrimWriteIdx(vi); dl->PrimWriteIdx(vi + 1); dl->PrimWriteIdx(vi + 2);
            dl->PrimWriteIdx(vi); dl->PrimWriteIdx(vi + 2); dl->PrimWriteIdx(vi + 3);
        }
    }

    // top face: clear glass, milkier and brighter toward the light
    {
        const int v0 = dl->VtxBuffer.Size;
        roundedPolyPath(dl, top, n, r);
        dl->PathFillConvex(IM_COL32(255, 255, 255, 255));
        const float body = (0.52f + 0.30f * lvl) * af;
        recolorFrom(dl, v0, [&](ImDrawVert& v) {
            float t = ((v.pos.x * Ld.x + v.pos.y * Ld.y) - tmin) / tspan;   // 1 = nearest the light
            float edgeA = (float)(v.col >> IM_COL32_A_SHIFT) / 255.0f;      // the fill's own soft edge
            float al = body * (0.50f + 0.80f * t * t);
            v.col = IM_COL32(A(228 + 27 * t), A(231 + 24 * t), A(236 + 19 * t), A(255 * al * edgeA));
        });
    }
    // the zone's own light, rising from inside the slab
    if (lvl > 0.02f) {
        ImVec2 in[8];
        float mind = 1e9f;
        for (int i = 0; i < n; i++) mind = std::min(mind, std::hypot(top[i].x - ctr.x, top[i].y - ctr.y));
        insetConvexPoly(top, n, std::min(mind * 0.30f, depth * 1.4f), in);
        roundedPolyPath(dl, in, n, r * 0.6f);
        dl->PathFillConvex(IM_COL32(255, 255, 255, A(110 * std::min(1.0f, lvl * 1.6f) * af)));
    }

    // bevel
    roundedPolyPath(dl, top, n, r);
    dl->PathStroke(IM_COL32(255, 255, 255, A(60 * af + 20)), ImDrawFlags_Closed, 1.0f);
    for (int i = 0; i < n; i++) {
        const ImVec2 &t0 = top[i], &t1 = top[(i + 1) % n];
        ImVec2 e(t1.x - t0.x, t1.y - t0.y);
        const float el = std::max(1e-3f, std::hypot(e.x, e.y));
        ImVec2 nrm(e.y / el, -e.x / el);
        const ImVec2 mid((t0.x + t1.x) / 2, (t0.y + t1.y) / 2);
        if (nrm.x * (mid.x - ctr.x) + nrm.y * (mid.y - ctr.y) < 0) { nrm.x = -nrm.x; nrm.y = -nrm.y; }
        const float lit = nrm.x * Ld.x + nrm.y * Ld.y;
        const float cut = std::min(r * 0.75f, el * 0.28f) / el;
        ImVec2 a0(t0.x + e.x * cut, t0.y + e.y * cut), a1(t1.x - e.x * cut, t1.y - e.y * cut);
        if (lit > 0.05f) {
            // the rim that faces the light: a hard bright line, and a softer one beside it
            const float in1 = 0.8f, in2 = 2.6f;
            dl->AddLine(ImVec2(a0.x - nrm.x * in2, a0.y - nrm.y * in2), ImVec2(a1.x - nrm.x * in2, a1.y - nrm.y * in2),
                        IM_COL32(255, 255, 255, A(70 * lit * (0.5f + 0.5f * af))), 2.2f);
            dl->AddLine(ImVec2(a0.x - nrm.x * in1, a0.y - nrm.y * in1), ImVec2(a1.x - nrm.x * in1, a1.y - nrm.y * in1),
                        IM_COL32(255, 255, 255, A(235 * lit * (0.45f + 0.55f * af))), 1.3f);
        } else if (lit < -0.05f) {
            // the far rim: light carried through the glass comes out here
            const float in = std::max(2.5f, depth * 0.55f);
            dl->AddLine(ImVec2(a0.x - nrm.x * in, a0.y - nrm.y * in), ImVec2(a1.x - nrm.x * in, a1.y - nrm.y * in),
                        IM_COL32(255, 255, 255, A((60 + 150 * lvl) * -lit * af)), 1.4f);
        }
    }
    if (held) {
        roundedPolyPath(dl, top, n, r);
        dl->PathStroke(IM_COL32(255, 255, 255, 235), ImDrawFlags_Closed, 2.2f);
    }
}

static bool gBedCore = true;      // the bed draws its own middle; beside the canvas the five channels meet there instead
static void harmonicBead(ImDrawList* dl, ImVec2 c, float r0, float sig, float lvl);
static const bool lampTest = getenv("AVA_LAMP_TEST") != nullptr;      // screenshots: every lamp lit
static const float* zoneTone(int row);      // the canvas's colour for a row: 0 head · 1 heart · 2 belly · 3 root · 4 feet
static int zoneRow(int z) { return z == HEAD ? 0 : z == HEART ? 1 : z == BELLY ? 2 : z == ROOT ? 3 : 4; }
static void lampTone(int row) { static const float plain[3] = {150 / 255.0f, 205 / 255.0f, 1.0f}; static const float cool[5][3] = {{0.95f, 0.97f, 1.0f}, {0.80f, 0.89f, 1.0f}, {0.64f, 0.80f, 1.0f}, {0.50f, 0.70f, 1.0f}, {0.38f, 0.60f, 1.0f}}; const float* t = row < 0 ? plain : cool[std::min(4, row)]; for (int i = 0; i < 3; i++) gLampCol[i] = t[i]; }
static void drawOctagon(ImDrawList* dl, ImVec2 c, float R) {
    if (gCircleBed) { drawCircleBed(dl, c, R); return; }
    if (gOctStyle == 2) return;                // hidden (Display > Octagon)
    struct Mono { bool was = gLampMono; Mono() { if (gMode == 0) gLampMono = true; } ~Mono() { gLampMono = was; } } mono;      // on the AUDIO page every light is white, and the harmonic black and white
    const bool outline = gOctStyle == 1;       // outlines only, minimal fill
    // zone per ring: center pad = FEET, then ROOT→HEAD outward (grounded
    // layout — same order as the MIDI zone pads)
    const int ringZone[4] = {ROOT, BELLY, HEART, HEAD};
    const float bounds[5] = {0.36f, 0.50f, 0.65f, 0.80f, 0.96f};
    // white glass slices — opacity steps per ring (outer most transparent) so
    // the shader background glows through the body
    const int ringAlpha[4] = {215, 185, 155, 125};
    float roundR = std::max(5.0f, R * 0.030f);
    // glass: each slice is a slab with thickness; a slightly wider gap leaves room for its wall
    const float slabDepth = std::max(2.5f, R * 0.013f);
    const float padGap = outline ? std::max(3.0f, R * 0.011f) : std::max(3.5f, R * 0.0135f);

    // octagon as MIDI controller: left-press strikes the pad under the mouse
    // (slice = pitch step, radial position = velocity), drag glides across
    // pads, release rings out. Right-click toggles the zone's vibration.
    int hoverZone = -1, hoverK = 0;
    float hoverFrac = 0.5f;
    // (while a pad drag is in progress ImGui holds the root window's MoveId as
    // the active id, so only block on a *real* item being active before the press)
    if (!ImGui::IsAnyItemHovered() && (gPadDrag || !ImGui::IsAnyItemActive()))
        hoverZone = octagonPadAt(c, R, ImGui::GetIO().MousePos, &hoverK, &hoverFrac);
    if (hoverZone >= 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(1)) {
            if (gZoneSlider[hoverZone] > 0.001f) {
                gZoneRestore[hoverZone] = gZoneSlider[hoverZone];
                gZoneSlider[hoverZone] = 0.0f;
            } else {
                gZoneSlider[hoverZone] =
                    gZoneRestore[hoverZone] > 0.001f ? gZoneRestore[hoverZone] : 0.6f;
            }
            gEngine.params.zoneLevel[hoverZone].store(gZoneSlider[hoverZone]);
        }
        if (ImGui::IsMouseClicked(0)) gPadDrag = true;
    }
    if (gPadDrag && ImGui::IsMouseDown(0) && hoverZone >= 0) {
        // pitch: patches with a fixed body frequency step semitones per slice;
        // zone-following patches step one octave across the 8 slices, capped
        // at the 200 Hz zone lowpass. Velocity: nearer the outer edge = harder
        int patch = std::min(std::max(gEngine.params.padPatch.load(), 0), NPATCHES - 1);
        float pbase = kPadPatches[patch].baseHz;
        float hz = pbase > 0
            ? pbase * std::pow(2.0f, hoverK / 12.0f)
            : std::min(zoneSweetHi(hoverZone), std::min(45.0f, gEngine.zoneHz[hoverZone].load()) *
                                   std::pow(2.0f, hoverK / 8.0f));
        float vel = 0.55f + 0.45f * hoverFrac;
        // WHALE is a full-body surge (in the source stems every zone peaks
        // together); the other patches play the pressed zone only
        bool allZones = kPadPatches[patch].allZones;
        if (gPadZone >= 0 && gPadZone != hoverZone && !allZones && !gTuneDrone[gPadZone])
            gEngine.params.padGate[gPadZone].store(0);
        for (int z = 0; z < NZONES; z++) {
            if (!allZones && z != hoverZone) continue;
            armZoneVoice(z);
            gEngine.params.padHz[z].store(hz);
            gEngine.params.padVel[z].store(vel);
            gEngine.params.padGate[z].store(1);
        }
        gPadZone = hoverZone;
        gPadK = hoverK;

        // MIDI out: new pad = new note; angle inside the slice bends, hold swells
        {
            int note = octNote(hoverZone, hoverK);
            int ch = outChanFor(hoverZone);
            if (gOutNote != note || gOutCh != ch) {
                outNoteOff();
                outNoteOn(ch, note, hoverFrac);
            }
            float sliceFrac = 0.5f;
            if (hoverZone != FEET) {
                ImVec2 m = ImGui::GetIO().MousePos;
                float theta = std::atan2(m.y - c.y, m.x - c.x);
                float rel = theta - (-dsp::kPi / 2 + dsp::kPi / 8);
                rel -= std::floor(rel / (2 * dsp::kPi)) * 2 * dsp::kPi;
                sliceFrac = rel / (dsp::kPi / 4);
                sliceFrac -= std::floor(sliceFrac);
            }
            outExpress(sliceFrac, glfwGetTime());
        }
    } else if (gPadZone >= 0 || !ImGui::IsMouseDown(0)) {
        outNoteOff();
        if (gPadZone >= 0)
            for (int z = 0; z < NZONES; z++) {
                if (gTuneDrone[z]) { // hand the zone back to its drone tuning
                    gEngine.params.padHz[z].store(gTuneHz[z]);
                    gEngine.params.padVel[z].store(0.9f);
                } else if (gMidiHeldNote[z] < 0 && !gMidiSustained[z])
                    gEngine.params.padGate[z].store(0);
            }
        gPadZone = -1;
        gPadK = -1;
        if (!ImGui::IsMouseDown(0)) gPadDrag = false;
    }

    auto vert = [&](float r, int k, float dy = 0.0f) {
        float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4;
        return ImVec2(c.x + r * R * std::cos(a), c.y + r * R * std::sin(a) + dy);
    };

    // rings, outer first so inner edges overlay cleanly
    // the beads carry the ring's own output: slice k shows the sample k taps
    // back in the scope buffer, so the wave is seen going around the ring
    const int sN = Engine::kScopeLen, sW = gEngine.scopeW.load(std::memory_order_relaxed);
    const int tapStep = 3;                                   // 3 × 0.67 ms per slice ≈ one 60 Hz cycle around
    float sigPk[NZONES];
    for (int z = 0; z < NZONES; z++) {
        float pk = 1e-3f;
        for (int i = 1; i <= 96; i++) pk = std::max(pk, std::fabs(gEngine.vibScope[z][(sW - i + sN) % sN]));
        sigPk[z] = std::max(pk, 0.02f);
    }
    auto sigAt = [&](int z, int k) {
        if (lampTest) return 0.75f * std::sin(k * 0.785f + z * 1.3f);
        return gEngine.vibScope[z][(sW - 1 - k * tapStep + sN) % sN] / sigPk[z]
             * std::min(1.0f, gEngine.meter[2 + z].load() * 4.0f);   // silent zone = dark, whatever the buffer holds
    };
    for (int ring = 3; ring >= 0; ring--) {
        float lvl = gEngine.meter[2 + ringZone[ring]].load();
        for (int k = 0; k < 8; k++) {
            ImVec2 raw[4] = {vert(bounds[ring + 1], k), vert(bounds[ring + 1], k + 1),
                             vert(bounds[ring], k + 1), vert(bounds[ring], k)};
            // equal fixed padding on every edge (slice↔slice and ring↔ring alike)
            ImVec2 q[4];
            insetConvexPoly(raw, 4, padGap, q);
            ImVec2 ctr((q[0].x + q[1].x + q[2].x + q[3].x) / 4,
                       (q[0].y + q[1].y + q[2].y + q[3].y) / 4);
            // audio-reactive glass: opacity breathes with the zone level and a
            // slow wave travels around the ring, deeper when the zone is loud
            float tNow = (float)ImGui::GetTime();
            int a = (int)(ringAlpha[ring] * (0.60f + 0.40f * lvl)
                          + 14.0f * std::sin(k * 1.7f + ring)
                          + (8.0f + 30.0f * lvl) *
                                std::sin(tNow * 1.6f + k * 0.785f + ring * 1.3f));
            a = std::min(250, std::max(55, a));
            if (gZoneSlider[ringZone[ring]] < 0.001f) a = (int)(a * 0.45f); // muted
            { int so = gEngine.params.soloZone.load();
              if (so >= 0 && so != ringZone[ring]) a = (int)(a * 0.30f); } // not soloed
            if (hoverZone == ringZone[ring]) a = std::min(252, a + (hoverK == k ? 44 : 12));
            bool held = gPadZone == ringZone[ring] && gPadK == k;
            if (held) a = 252;
            if (outline)
                roundedPolyFill(dl, q, 4, roundR, IM_COL32(255, 255, 255, a / 10),
                                held ? IM_COL32(255, 255, 255, 230) : IM_COL32(255, 255, 255, 40 + a / 4), held ? 2.5f : 1.0f);
            else {
                glassSlab(dl, q, 4, roundR, a, lvl, held, slabDepth, held ? 1.0f : 0.0f);
                ctr.y += -slabDepth * 0.5f + (held ? slabDepth * 0.55f : 0.0f);   // the bead rides on the top face
            }

            // bead embedded in the slice: dark when idle, lit + rippling when the zone fires
            lampTone(zoneRow(ringZone[ring]));
            rippleDot(dl, ctr, 3.6f, sigAt(ringZone[ring], k), lvl, k * 0.37f + ring * 0.9f);
        }
    }

    // center pad (FEET)
    {
        float lvl = gEngine.meter[2 + FEET].load();
        ImVec2 raw[8], pts[8];
        for (int k = 0; k < 8; k++) raw[k] = vert(bounds[0], k);
        insetConvexPoly(raw, 8, padGap, pts);
        int a = 205 + (int)(lvl * 45.0f);
        if (gZoneSlider[FEET] < 0.001f) a = (int)(a * 0.45f); // muted
        { int so = gEngine.params.soloZone.load();
          if (so >= 0 && so != FEET) a = (int)(a * 0.30f); } // not soloed
        if (hoverZone == FEET) a = std::min(252, a + 32);
        bool held = gPadZone == FEET;
        if (held) a = 252;
        if (outline)
            roundedPolyFill(dl, pts, 8, roundR * 1.4f, IM_COL32(255, 255, 255, a / 10),
                            held ? IM_COL32(255, 255, 255, 230) : IM_COL32(255, 255, 255, 90), held ? 2.5f : 1.0f);
        else
            glassSlab(dl, pts, 8, roundR * 1.4f, std::min(a, 252), lvl, held, slabDepth, held ? 1.0f : 0.0f);
        lampTone(4);
        if (gBedCore) harmonicBead(dl, outline ? c : ImVec2(c.x, c.y - slabDepth * 0.5f + (held ? slabDepth * 0.55f : 0.0f)), std::min(24.0f, std::max(11.0f, R * 0.070f)), sigAt(FEET, 0), lvl);
        lampTone(-1);
    }
}

// ── custom vertical slider pair (thin live meter + fat slider) ──
static void zoneColumn(int z, float x, float y, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();

    // header
    ImGui::PushFont(nullptr);
    ImVec2 nameSz = ImGui::CalcTextSize(kZoneNames[z]);
    dl->AddText(ImVec2(x + (w - nameSz.x) / 2, y), W(0.92f), kZoneNames[z]);
    char sub[24];
    snprintf(sub, sizeof(sub), "%.0f Hz", gEngine.zoneHz[z].load());
    ImVec2 subSz = ImGui::CalcTextSize(sub);
    dl->AddText(ImVec2(x + (w - subSz.x) / 2, y + 19), W(0.35f), sub);
    ImGui::PopFont();

    float top = y + 46;
    float bot = y + h - 40;          // leaves one row for the S / V readouts
    float sh = bot - top;
    float meterX = x + w / 2 - 14, sliderX = x + w / 2 + 6;

    // thin live meter
    float lvl = gEngine.meter[2 + z].load();
    dl->AddRectFilled(ImVec2(meterX - 1.5f, top), ImVec2(meterX + 1.5f, bot), W(0.10f), 2);
    dl->AddRectFilled(ImVec2(meterX - 1.5f, bot - sh * lvl), ImVec2(meterX + 1.5f, bot), W(0.85f), 2);

    // fat slider
    float v = gZoneSlider[z];
    dl->AddRectFilled(ImVec2(sliderX - 5, top), ImVec2(sliderX + 5, bot), W(0.10f), 5);
    float knobY = bot - sh * v;
    // gradient-ish fill: brighter near knob
    dl->AddRectFilledMultiColor(ImVec2(sliderX - 5, knobY), ImVec2(sliderX + 5, bot),
                                W(0.95f), W(0.95f), W(0.55f), W(0.55f));
    dl->AddCircleFilled(ImVec2(sliderX, knobY), 10.0f, W(0.97f));

    // drag handling
    ImGui::SetCursorScreenPos(ImVec2(sliderX - 14, top - 10));
    char id[16]; snprintf(id, sizeof(id), "##zs%d", z);
    ImGui::InvisibleButton(id, ImVec2(28, sh + 20));
    if (ImGui::IsItemActive()) {
        float ny = (bot - io.MousePos.y) / sh;
        gZoneSlider[z] = std::max(0.0f, std::min(1.0f, ny));
        gEngine.params.zoneLevel[z].store(gZoneSlider[z]);
        outCC(outChanFor(z), 20 + zoneIdx(z), gZoneSlider[z]);
    }

    // readouts: joined "S 11" / "V 70" under their bars, small type
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    char v1[12], v2[12];
    snprintf(v1, sizeof(v1), "%d", (int)std::lround(v * 100));
    snprintf(v2, sizeof(v2), "%d", (int)std::lround(lvl * 100));
    auto stacked = [&](float cx, float yy, const char* letter, const char* num) {
        ImVec2 ns = ImGui::CalcTextSize(num);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    ImVec2(cx - ns.x / 2, yy), W(0.85f), num);
        ImVec2 ls = ImGui::CalcTextSize(letter);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    ImVec2(cx - ls.x / 2, yy + 16), W(0.32f), letter);
    };
    stacked(meterX - 6, bot + 8, "S", v2);
    stacked(sliderX + 10, bot + 8, "V", v1);
    if (gFontSmall) ImGui::PopFont();
}

// label · value bar (V, what you set) · a thin live line under it (S, what
// the parameter is actually doing to the signal right now), same idea as the
// S / V pair under every zone column
static void miniParam(const char* label, std::atomic<float>& p, float x, float y, float w,
                      float live = -1.0f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    dl->AddText(ImVec2(x, y), W(0.35f), label);
    float barY = y + 18, barH = 3;
    float v = p.load();
    dl->AddRectFilled(ImVec2(x, barY), ImVec2(x + w, barY + barH), W(0.10f), 2);
    dl->AddRectFilled(ImVec2(x, barY), ImVec2(x + w * v, barY + barH), W(0.75f), 2);
    dl->AddCircleFilled(ImVec2(x + w * v, barY + barH / 2), 5.5f, W(0.95f));
    if (live >= 0.0f) {
        float ly = barY + 11;
        dl->AddRectFilled(ImVec2(x, ly), ImVec2(x + w, ly + 1.5f), W(0.07f), 1);
        if (live > 0.005f)
            dl->AddRectFilled(ImVec2(x, ly), ImVec2(x + w * std::min(1.0f, live), ly + 1.5f), W(0.30f + 0.6f * live), 1);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(x + w + 5, ly - 6), W(0.22f), "S");
        if (gFontSmall) ImGui::PopFont();
    }
    ImGui::SetCursorScreenPos(ImVec2(x - 4, barY - 9));
    char id[32]; snprintf(id, sizeof(id), "##mp%s", label);
    ImGui::InvisibleButton(id, ImVec2(w + 8, 20));
    if (ImGui::IsItemActive()) {
        float nv = (io.MousePos.x - x) / w;
        p.store(std::max(0.0f, std::min(1.0f, nv)));
        outParamCC(label, p.load());
    }
}

// strike one zone from MIDI (velocity already curved). Strikes stay in the
// felt band: transducers give almost no tactile output above ~110 Hz, so a
// tuner orb or CC knob parked high must not silence a pad hit.
static void midiStrikeZone(int z, float vel, float hz, int patch = -1) {
    if (patch < 0) patch = gEngine.params.padPatch.load();
    armZoneVoice(z, patch);
    if (kPadPatches[patch].baseHz > 0.0f) hz = kPadPatches[patch].baseHz;
    // every strike lands inside the zone's sweet band (rings 30-70, centre 20-80)
    hz = std::max(zoneSweetLo(z), std::min(zoneSweetHi(z), hz));
    fprintf(stderr, "[MIDI] strike %s %.0f Hz vel %.2f -> ch %d\n", kZoneNames[z], hz, vel,
            gEngine.params.zoneChan[z].load() + 1);
    gEngine.params.padHz[z].store(hz);
    gEngine.params.padVel[z].store(vel);
    gEngine.params.padGate[z].store(1);
}

// ── VFX sequencer ──
// A VFX is a scored list of strikes (time, zone, voice, velocity, hold) that
// rolls across the rings: waves head-to-toe, ripples out from the belly,
// full-body slams. TUNER VFX are the same ideas exaggerated: hotter
// velocities (the engine clips at full scale), stacked voices, sub under it.
struct SeqStep { float t; int zone; int patch; float vel; float hold; };
struct VfxDef {
    const char* name;
    const char* hint;
    bool tuner;
    std::vector<SeqStep> steps;
    float length; // seconds, for the progress bar on the tile
    int icon;     // PadIcon
};
static std::vector<VfxDef> gVfx;
struct SeqEvent { double at; int zone; int patch; float vel; float hold; };
static std::vector<SeqEvent> gSeq;
static int gVfxLast = -1;          // last fired VFX (highlight)
static double gVfxLastT = -10;     // when it fired

static void seqAll(std::vector<SeqStep>& v, float t, int patch, float vel, float hold) {
    for (int z = 0; z < NZONES; z++) v.push_back({t, z, patch, vel, hold});
}
// body order FEET→HEAD (dir 1) or HEAD→FEET (dir -1), one zone per gap
static void seqWave(std::vector<SeqStep>& v, float t, int dir, int patch, float vel,
                    float hold, float gap) {
    for (int i = 0; i < NZONES; i++) {
        int z = dir > 0 ? kTuneOrder[i] : kTuneOrder[NZONES - 1 - i];
        v.push_back({t + i * gap, z, patch, vel, hold});
    }
}
// out from the belly: BELLY, then HEART+ROOT, then HEAD+FEET
static void seqRipple(std::vector<SeqStep>& v, float t, int patch, float vel, float hold,
                      float gap, bool back) {
    v.push_back({t, BELLY, patch, vel, hold});
    v.push_back({t + gap, HEART, patch, vel, hold});
    v.push_back({t + gap, ROOT, patch, vel, hold});
    v.push_back({t + 2 * gap, HEAD, patch, vel, hold});
    v.push_back({t + 2 * gap, FEET, patch, vel, hold});
    if (back) {
        v.push_back({t + 3 * gap, HEART, patch, vel * 0.85f, hold});
        v.push_back({t + 3 * gap, ROOT, patch, vel * 0.85f, hold});
        v.push_back({t + 4 * gap, BELLY, patch, vel * 0.7f, hold});
    }
}
static void buildVfx() {
    if (!gVfx.empty()) return;
    auto add = [&](const char* name, const char* hint, bool tuner, std::vector<SeqStep> st, int icon) {
        float len = 0;
        for (auto& e : st) len = std::max(len, e.t + e.hold);
        gVfx.push_back({name, hint, tuner, std::move(st), len, icon});
    };
    std::vector<SeqStep> v;
    // ── VFX: every ring working together ──
    v.clear(); seqWave(v, 0, 1, PAD_KICK, 0.95f, 0.22f, 0.09f);
    add("WAVE UP", "kicks feet to head", false, v, IC_UP);
    v.clear(); seqWave(v, 0, -1, PAD_KICK, 0.95f, 0.22f, 0.09f);
    add("WAVE DOWN", "kicks head to feet", false, v, IC_DOWN);
    v.clear(); seqRipple(v, 0, PAD_TOM, 0.9f, 0.2f, 0.11f, true);
    add("RIPPLE", "toms out from the belly", false, v, IC_RIPPLE);
    v.clear();
    for (int i = 0; i < 9; i++) { int k = i < 5 ? i : 8 - i; v.push_back({i * 0.08f, kTuneOrder[k], PAD_TOM, 0.9f, 0.18f}); }
    add("BOUNCE", "feet, head, feet, fast", false, v, IC_BOUNCE);
    v.clear();
    v.push_back({0, HEART, PAD_HEART, 1.0f, 1.9f}); v.push_back({0, BELLY, PAD_HEART, 1.0f, 1.9f});
    v.push_back({0.05f, ROOT, PAD_HEART, 0.6f, 1.9f}); v.push_back({0.05f, FEET, PAD_HEART, 0.6f, 1.9f});
    add("HEARTBEAT", "two lub-dubs in the core", false, v, IC_ECG);
    v.clear(); seqWave(v, 0, -1, PAD_TOM, 0.95f, 0.2f, 0.1f);
    v.push_back({0.6f, FEET, PAD_BOOM, 1.0f, 0.8f}); seqWave(v, 0.9f, 1, PAD_KICK, 0.9f, 0.18f, 0.07f);
    add("DRUM SWEEP", "toms down, boom, kicks up", false, v, IC_SWEEP);
    v.clear();
    v.push_back({0, FEET, PAD_BOOM, 1.0f, 0.9f}); v.push_back({0.12f, ROOT, PAD_KICK, 0.95f, 0.22f});
    v.push_back({0.24f, BELLY, PAD_KICK, 0.95f, 0.22f}); v.push_back({0.36f, HEART, PAD_TOM, 0.9f, 0.3f});
    v.push_back({0.48f, HEAD, PAD_SNARE, 0.9f, 0.14f});
    add("CASCADE", "boom to snare up the body", false, v, IC_STAIRS);
    v.clear(); seqAll(v, 0, PAD_QUAKE, 1.0f, 2.5f);
    add("EARTHQUAKE", "2.5 s full-body shake", false, v, IC_ZIGZAG);
    v.clear(); seqAll(v, 0, PAD_WHALE, 1.0f, 4.0f);
    add("WHALE SURGE", "4 s full-body surge", false, v, IC_WHALE);
    v.clear(); seqWave(v, 0, 1, PAD_THUNDER, 0.95f, 2.2f, 0.15f);
    add("THUNDER ROLL", "rumble climbs the body", false, v, IC_BOLT);
    v.clear(); seqAll(v, 0, PAD_BRAAM, 1.0f, 1.5f); v.push_back({0, FEET, PAD_BOOM, 1.0f, 1.0f});
    add("BRAAM HIT", "horn on every ring", false, v, IC_HORN);
    v.clear(); seqAll(v, 0, PAD_RISER, 0.9f, 4.0f); seqAll(v, 4.05f, PAD_IMPACT, 1.0f, 1.8f);
    add("RISE & DROP", "4 s climb, then the hit", false, v, IC_RISEDROP);
    // ── TUNER VFX: exaggerated ──
    v.clear(); seqWave(v, 0, 1, PAD_KICK, 1.4f, 0.3f, 0.09f); seqWave(v, 0.06f, 1, PAD_BOOM, 0.9f, 0.5f, 0.09f);
    add("MEGA WAVE UP", "kick + boom, feet to head", true, v, IC_UP);
    v.clear(); seqWave(v, 0, -1, PAD_KICK, 1.4f, 0.3f, 0.09f); seqWave(v, 0.06f, -1, PAD_BOOM, 0.9f, 0.5f, 0.09f);
    add("MEGA WAVE DOWN", "kick + boom, head to feet", true, v, IC_DOWN);
    v.clear(); seqRipple(v, 0, PAD_IMPACT, 1.3f, 0.5f, 0.11f, true);
    add("MEGA RIPPLE", "impacts out from the belly", true, v, IC_RIPPLE);
    v.clear(); seqAll(v, 0, PAD_IMPACT, 1.4f, 2.0f); v.push_back({0, FEET, PAD_BOOM, 1.4f, 1.2f}); seqAll(v, 0.2f, PAD_BRAAM, 1.0f, 2.5f);
    add("FULL BODY SLAM", "impact, boom, horn at once", true, v, IC_SLAM);
    v.clear(); seqAll(v, 0, PAD_QUAKE, 1.4f, 4.0f);
    for (int i = 0; i < 8; i++) v.push_back({i * 0.5f, FEET, PAD_BOOM, 1.2f, 0.4f});
    add("DEEP QUAKE", "4 s quake over booms", true, v, IC_ZIGZAG);
    v.clear(); seqAll(v, 0, PAD_RISER, 1.2f, 4.0f); seqAll(v, 4.05f, PAD_IMPACT, 1.4f, 2.0f);
    seqWave(v, 4.3f, -1, PAD_TOM, 1.2f, 0.25f, 0.1f); v.push_back({4.9f, FEET, PAD_BOOM, 1.4f, 1.5f});
    add("TSUNAMI", "climb, hit, roll down, boom", true, v, IC_RISEDROP);
    v.clear(); seqAll(v, 0, PAD_HEART, 1.4f, 3.6f);
    add("HEART MAX", "hot lub-dub on every ring", true, v, IC_HEART);
    v.clear();
    { static const int hop[8] = {FEET, HEAD, ROOT, HEART, BELLY, FEET, HEAD, BELLY};
      for (int i = 0; i < 16; i++) v.push_back({i * 0.07f, hop[i % 8], (i & 1) ? PAD_TOM : PAD_KICK, 1.3f, 0.15f}); }
    seqAll(v, 1.2f, PAD_BOOM, 1.4f, 1.0f);
    add("DRUM STORM", "16 hits, then boom", true, v, IC_STORM);
}
static void fireVfx(int idx) {
    buildVfx();
    if (idx < 0 || idx >= (int)gVfx.size()) return;
    double now = glfwGetTime();
    for (auto& st : gVfx[idx].steps) gSeq.push_back({now + st.t, st.zone, st.patch, st.vel, st.hold});
    gVfxLast = idx;
    gVfxLastT = now;
    fprintf(stderr, "[VFX] %s\n", gVfx[idx].name);
}
static void stopVfx() {
    gSeq.clear();
    for (int z = 0; z < NZONES; z++) gTestPulse[z] = std::min(gTestPulse[z], 0.05f);
}
// fire every event that has come due (called once per frame)
static void advanceSequencer(double now) {
    for (size_t i = 0; i < gSeq.size();) {
        if (gSeq[i].at <= now) {
            SeqEvent e = gSeq[i];
            float hz = kPadPatches[e.patch].baseHz > 0 ? kPadPatches[e.patch].baseHz : gTuneHz[e.zone];
            midiStrikeZone(e.zone, e.vel, hz, e.patch);
            gTestPulse[e.zone] = std::max(gTestPulse[e.zone], e.hold);
            gSeq.erase(gSeq.begin() + i);
        } else i++;
    }
}
// audition a voice: the whole bed answers — every ring, at once. (It used to
// strike only the core, which read as random when different slices lit up.)
static void auditionVoice(int patch) {
    const PadPatchDef& pd = kPadPatches[patch];
    float hold = pd.cat == CAT_DRUM ? 0.25f : (pd.atkS > 1.0f ? 3.5f : 1.2f);
    for (int z = 0; z < NZONES; z++) {
        midiStrikeZone(z, 0.95f, pd.baseHz > 0 ? pd.baseHz : gTuneHz[z], patch);
        gTestPulse[z] = std::max(gTestPulse[z], hold);
    }
}

// ── keyboard = the octagon launcher ──
// Four rows of eight keys mirror the four rings, outer to inner is top to
// bottom on the keyboard, space is the centre. Press = that slot at full
// velocity on every ring, release = let go. Nothing is timed: a held key is a
// held bed.  1-8 pads (drones) · Q-I cinematic · A-K drums · Z-, VFX · space =
// the armed voice through the whole bed.
static int gKeyHold[NZONES] = {0};      // how many keys are holding each zone
static bool gKeyDown[4][8] = {{false}};
static int gKeyHoldRef(int z) { return gKeyHold[z]; }
static bool gKeySpace = false;
static const char* kKeyRowLabels[4][8] = {
    {"1", "2", "3", "4", "5", "6", "7", "8"},
    {"Q", "W", "E", "R", "T", "Y", "U", "I"},
    {"A", "S", "D", "F", "G", "H", "J", "K"},
    {"Z", "X", "C", "V", "B", "N", "M", ","}};
static const int kKeyRowRing[4] = {0, 1, 2, 3}; // launcher ring (0 = pads … 3 = VFX)
struct LaunchSlot { int kind; int idx; }; // kind 0 = voice, 1 = VFX (by name), -1 = empty
static LaunchSlot launchSlot(int ring, int k);
static void keyPressSlot(LaunchSlot sl) {
    if (sl.kind == 0) {
        gEngine.params.padPatch.store(sl.idx);
        const PadPatchDef& pd = kPadPatches[sl.idx];
        for (int z = 0; z < NZONES; z++) {
            midiStrikeZone(z, 1.0f, pd.baseHz > 0 ? pd.baseHz : gTuneHz[z], sl.idx);
            gTestPulse[z] = 0;   // no timer: the key decides when it ends
            gKeyHold[z]++;
        }
    } else if (sl.kind == 1) {
        fireVfx(sl.idx);
    }
}
static void keyReleaseSlot(LaunchSlot sl) {
    if (sl.kind == 0) {
        for (int z = 0; z < NZONES; z++) {
            gKeyHold[z] = std::max(0, gKeyHold[z] - 1);
            if (gKeyHold[z] == 0 && !zoneHeldElsewhere(z) && gTestPulse[z] <= 0.0f)
                gEngine.params.padGate[z].store(0);
        }
    } else if (sl.kind == 1 && gVfxLast == sl.idx) {
        stopVfx();
    }
}
#include "artifact_ui.inc"
#include "omni_ui.inc"
#include "orbit_ui.inc"
static void keyboardLauncher() {
    ImGuiIO& io = ImGui::GetIO();
    const bool omni = gMode == 3 && !gMini;      // there the same keys play notes
    // Keys count only once the window has been focused for a moment: a
    // keystroke meant for the app you were typing in when AVA opened must
    // not fire the whole bed. Losing focus lets go of everything held, so a
    // key-up that never reaches us cannot leave a pad sounding forever.
    static double focusedSince = -1.0;
    bool focused = glfwGetWindowAttrib(glfwGetCurrentContext(), GLFW_FOCUSED) == GLFW_TRUE;
    if (!focused) omKeysUp();
    const bool orbits = gMode == 4 && !gMini;    // and there they play, stop and undo
    if (!focused || omni || orbits) {
        if (!focused) focusedSince = -1.0;
        bool any = gKeySpace;
        for (int r = 0; r < 4 && !any; r++) for (int k = 0; k < 8; k++) any |= gKeyDown[r][k];
        if (any) {
            for (int r = 0; r < 4; r++) for (int k = 0; k < 8; k++)
                if (gKeyDown[r][k]) { gKeyDown[r][k] = false; keyReleaseSlot(launchSlot(kKeyRowRing[r], k)); }
            if (gKeySpace) { gKeySpace = false; int cur = std::min(std::max(gEngine.params.padPatch.load(), 0), NPATCHES - 1); keyReleaseSlot({0, cur}); }
        }
        if (!focused) return;
    }
    if (focusedSince < 0) focusedSince = glfwGetTime();
    if (glfwGetTime() - focusedSince < 0.4) return;
    if (io.WantTextInput) { omKeysUp(); return; }
    static const ImGuiKey rows[4][8] = {
        {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8},
        {ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_T, ImGuiKey_Y, ImGuiKey_U, ImGuiKey_I},
        {ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_F, ImGuiKey_G, ImGuiKey_H, ImGuiKey_J, ImGuiKey_K},
        {ImGuiKey_Z, ImGuiKey_X, ImGuiKey_C, ImGuiKey_V, ImGuiKey_B, ImGuiKey_N, ImGuiKey_M, ImGuiKey_Comma}};
    if (omni) { omKeys(rows, true); return; }
    if (orbits) { obKeys(); return; }
    for (int r = 0; r < 4; r++)
        for (int k = 0; k < 8; k++) {
            bool down = ImGui::IsKeyDown(rows[r][k]);
            if (down && !gKeyDown[r][k]) { gKeyDown[r][k] = true; keyPressSlot(launchSlot(kKeyRowRing[r], k)); }
            else if (!down && gKeyDown[r][k]) { gKeyDown[r][k] = false; keyReleaseSlot(launchSlot(kKeyRowRing[r], k)); }
        }
    // space: the armed voice through the whole bed, held while down
    bool sp = ImGui::IsKeyDown(ImGuiKey_Space);
    if (sp && !gKeySpace) {
        gKeySpace = true;
        int cur = std::min(std::max(gEngine.params.padPatch.load(), 0), NPATCHES - 1);
        keyPressSlot({0, cur});
    } else if (!sp && gKeySpace) {
        gKeySpace = false;
        int cur = std::min(std::max(gEngine.params.padPatch.load(), 0), NPATCHES - 1);
        keyReleaseSlot({0, cur});
    }
}

#ifdef __APPLE__
// MIDI on/off, remembered across launches (midi.txt): "in 0|1", "out 0|1",
// then one "block <device name>" per controller AVA should ignore. Lets
// Ableton (or any DAW) own the controllers + skip the AVA OS Octagon port.
static void saveMidiPrefs() {
    if (FILE* f = fopen(appSupportFile("midi.txt").c_str(), "w")) {
        fprintf(f, "in %d\nout %d\n", gMidi.enabled() ? 1 : 0, gOutOn ? 1 : 0);
        for (auto& n : gMidi.blocked()) fprintf(f, "block %s\n", n.c_str());
        fclose(f);
    }
}
static void loadMidiPrefs() {
    FILE* f = fopen(appSupportFile("midi.txt").c_str(), "r");
    if (!f) return;
    char line[300];
    while (fgets(line, sizeof(line), f)) {
        std::string l(line);
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        if (l.rfind("in ", 0) == 0) gMidi.setEnabled(l[3] != '0');
        else if (l.rfind("out ", 0) == 0) gOutOn = l[4] != '0';
        else if (l.rfind("block ", 0) == 0) gMidi.setBlocked(l.substr(6), true);
    }
    fclose(f);
}
// let go of everything MIDI is holding (input switched off mid-note)
static void midiReleaseAll() {
    gMidiSustain = false;
    gEngine.params.fxStrobe.store(0);
    gEngine.params.fxChoke.store(0);
    for (int z = 0; z < NZONES; z++) {
        bool had = gMidiHeldNote[z] >= 0 || gMidiSustained[z];
        gMidiHeldNote[z] = -1;
        gMidiSustained[z] = false;
        if (had && !zoneHeldElsewhere(z)) gEngine.params.padGate[z].store(0);
    }
}
// the octagon port: OFF removes "AVA OS Octagon" from the system entirely so
// a DAW never sees it, ON publishes it again
static void setMidiOut(bool on) {
    if (gOutOn) outNoteOff();
    gOutOn = on;
    if (on && !gMidiOut.running()) gMidiOut.start();
    if (!on && gMidiOut.running()) gMidiOut.stop();
}
#endif

// drain MIDI, run the pad map, advance wave/pulse schedulers. Called once
// per frame; all engine access is via atomics so this is thread-clean.
// ── Magenta session: how a controller plays the model ──
// Faders blend the six sources, pads call scenes (a blend the faders glide to),
// keys give it the harmony to follow, and the octagon plays a body chord into
// it: touching FEET holds the root, BUTT the fifth, up to HEAD.
// Every control can be re-bound: LEARN, click the control, move the knob / hit the pad.
enum { MAG_FADER0 = 0, MAG_CHAOS = 6, MAG_SOURCES = 7, MAG_LEVEL = 8, MAG_NOTES = 9, MAG_SCENE0 = 10, MAG_NCTL = 18 };
struct MagBind { int kind = 0, num = 0, chan = -1; };   // kind 0 none · 1 CC · 2 note; chan -1 = any
static MagBind gMagBind[MAG_NCTL];
static int gMagLearn = -2;           // -2 off · -1 armed, waiting for a control · >=0 that control waits for MIDI
static bool gMagKeys = true;         // keyboard notes (48 and up) are the harmony
static bool gMagOctagon = true;      // the octagon's pads hold a body chord
static int gMagKey = 2, gMagChord = 0;   // D · minor
static int gMagOctNote[NZONES] = {-1, -1, -1, -1, -1};
static double gMagFlash[MAG_NCTL] = {0};
static const char* kMagKeys[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* kMagChords[4] = {"Minor", "Major", "Open fifths", "Suspended"};
// semitones above the root for FEET, BUTT, BELLY, HEART, HEAD
static const int kMagChordNotes[4][5] = {{0, 7, 12, 15, 22}, {0, 7, 12, 16, 23}, {0, 7, 12, 19, 24}, {0, 7, 12, 17, 22}};
struct MagBlock { char name[20]; float w[MagentaSrc::kSlots]; float sec; };
// the journeys, as they are laid out in the Ableton set (its markers), each with
// the songs that sit under it. Picking a song starts a jam from the real recording:
// it becomes the first sound, and the model carries on from its strongest passage.
struct MagSong { const char* id; const char* name; };
struct MagJourney { const char* name; bool drums; MagSong songs[6]; };
static const MagJourney kMagJourneys[] = {
    {"Soar into the Day", false, {{"soar_day", "Soar Day"}, {"mystic_rising", "Mystic Rising"}}},
    {"Awakened State", false, {{"alpha", "Alpha"}, {"beta", "Beta"}, {"gamma", "Gamma"}, {"mystic_rising", "Mystic Rising"}}},
    {"Songs for the Soul", false, {{"spread", "Spread"}, {"swt5", "SWT5"}, {"little_moon", "Little Moon"}, {"bwtl", "BWTL"}, {"sending_mark", "Sending Mark"}, {"stardust", "Stardust"}}},
    {"Nature Bath", false, {{"pp", "PP"}, {"whale_song", "Whale Song"}, {"fire_cleanse", "Fire Cleanse"}, {"stream", "Stream"}}},
    {"Energy Boost", true, {{"mood_boost", "Mood Boost"}, {"recharge", "Recharge"}, {"sending_mark", "Sending Mark"}}},
    {"Inner Glow", false, {{"fearless", "Fearless"}, {"sending_mark", "Sending Mark"}, {"mystic_rising", "Mystic Rising"}}},
};
// live streams to jam from: the model listens to what is on air and carries on from it
struct MagRadio { const char* name; const char* note; const char* url; };
static const MagRadio kMagRadio[] = {
    {"SomaFM Dark Zone", "dark ambient", "https://ice1.somafm.com/darkzone-128-mp3"},
};
static std::string gMagRadioName;
static std::string gMagSongName;             // the song this jam started from
static std::string gMagPendingContinue;      // a recording to play into the model as soon as it is ready
// one sound at a time, by what it is
struct MagBank { const char* group; bool drums; const char* t[6]; };
static const MagBank kMagBank[] = {
    {"Drums", true, {"tight acoustic drum kit", "brushed jazz drums", "808 drum machine", "breakbeat, chopped", "hand percussion, congas and shakers", "slow frame drum heartbeat, low toms"}},
    {"Bass", false, {"deep sub bass drone", "walking upright bass", "picked electric bass", "acid bassline", "warm 808 bass", "moog bass, round and slow"}},
    {"Piano and keys", false, {"grand piano, romantic", "felt piano, sparse", "rhodes electric piano", "hammond organ", "lush synthesizer pad, full and rich", "glassy digital bells"}},
    {"Guitars and strings", false, {"clean electric guitar, chorus", "overdriven guitar riffs", "fingerpicked acoustic guitar", "string quartet", "slow string orchestra", "harp arpeggios"}},
    {"Winds and voice", false, {"tenor saxophone", "muted trumpet", "bansuri flute", "soft choir, wordless", "throat singing drone", "bright brass section"}},
    {"Textures", false, {"field recording of rain", "low crackling fire", "tape hiss and vinyl crackle", "granular shimmer", "ocean waves, slow", "singing bowls"}},
    {"Cello drones in C", false, {"low cello drone in C, bowed and sustained", "two cellos in C and G, open fifth drone", "deep cello drone in C major, slow bow changes", "cello and double bass drone on C, dark and warm", "cello harmonics over a C drone, airy", "cello ensemble holding a C major chord, slow swells"}},
    {"Cello legato", false, {"legato cello melody, slow and singing", "solo cello legato in C major, long bowed phrases", "warm legato cello, low register", "legato cello duet, flowing lines", "tender legato cello, soft vibrato", "legato cello over a C drone, meditative"}},
    {"Ocean", false, {"ocean waves on a beach, close and gentle", "distant ocean surf, wide and low", "big ocean swells, crashing on rocks", "underwater ocean ambience, deep and muffled", "calm sea lapping, small waves on pebbles", "stormy ocean, wind and heavy waves"}},
    {"Rain", false, {"gentle rain on leaves, soft", "heavy rain on a tin roof", "rain and distant thunder, rolling", "light drizzle on a window, close", "rain in a forest, dripping", "tropical downpour, dense and loud"}},
    {"For the bed", false, {"deep ocean sub bass drone, slow swells", "slow heartbeat pulse, very low", "long low gong swells", "didgeridoo drone", "low toms, slow and wide", "40 hertz hum, steady and warm"}},
};
// a short name for a layer, read from its description
static const char* magLayerName(const char* text) {
    std::string t(text);
    for (char& c : t) c = (char)tolower((unsigned char)c);
    static const struct { const char* name; const char* keys[10]; } k[] = {
        {"Drums", {"drum", "kick", "percussion", "hi-hat", "break", "tom", "conga", "heartbeat", "clap"}},
        {"Bass", {"bass", "808", "sub ", "tumbao"}},
        {"Piano", {"piano"}},
        {"Keys", {"rhodes", "organ", "pad", "synth", "bell", "celesta", "keys"}},
        {"Guitar", {"guitar"}},
        {"Strings", {"string", "harp", "cello", "violin", "orchestra"}},
        {"Winds", {"sax", "trumpet", "flute", "brass", "horn", "melodica", "accordion", "didgeridoo"}},
        {"Voice", {"choir", "voice", "vocal", "throat singing"}},
        {"Texture", {"rain", "fire", "ocean", "hiss", "granular", "bowl", "gong", "drone", "hum", "tanpura"}},
    };
    for (const auto& e : k)
        for (const char* key : e.keys) if (key && t.find(key) != std::string::npos) return e.name;
    return "Sound";
}
static int gMagScene = -1;
static int gMagPick = 0;                    // the instrument being shaped
static int gShView = 0;                     // the instrument panel's picture: 0 the sum · 1 its degrees stacked · 2 the instruments stacked
static bool gBuildOpen = false;             // the instrument panel's builder (how it is played, what it is made of, when it sounds, keep) is unfolded
static int gShapeOpen = -1;                 // the instrument whose shape panel is open (-1 = the bed is shown)
// the journey's curve: how intense the music is over the length of the piece (time 0..1, value 0..1)
static std::vector<ImVec2> gCurve = {ImVec2(0, 0.15f), ImVec2(0.35f, 0.9f), ImVec2(0.7f, 0.3f), ImVec2(1, 0.7f)};
static float curveAt(float t) {
    if (gCurve.empty()) return 0.5f;
    if (t <= gCurve.front().x) return gCurve.front().y;
    for (size_t i = 1; i < gCurve.size(); i++)
        if (t <= gCurve[i].x) { const float a = gCurve[i - 1].x, b = gCurve[i].x; float u = b > a ? (t - a) / (b - a) : 1.0f; u = u * u * (3 - 2 * u); return gCurve[i - 1].y + (gCurve[i].y - gCurve[i - 1].y) * u; }
    return gCurve.back().y;
}
// ── where a piece starts from: a mood. A few words for the whole piece, the
// instruments that play it, how long it is and the shape of its journey. Every
// description here has a ready-made style file (tools/make_text_styles.py), so
// picking a mood, even while the music plays, encodes nothing.
struct MagMood { const char* name; const char* desc; bool drums; const char* snd[4]; float lvl[4]; int minutes; int arc; };
// the journey shapes a mood can start with
static const float kMagArc[5][5][2] = {
    {{0, 0.30f}, {0.30f, 0.55f}, {0.70f, 0.25f}, {1, 0.04f}, {-1, 0}},      // 0 settle: down into near silence
    {{0, 0.15f}, {0.35f, 0.90f}, {0.70f, 0.30f}, {1, 0.70f}, {-1, 0}},      // 1 wave: up, down, and up again
    {{0, 0.12f}, {0.55f, 0.60f}, {0.85f, 1.00f}, {1, 0.20f}, {-1, 0}},      // 2 build: a long climb, a peak, a landing
    {{0, 0.10f}, {0.50f, 0.95f}, {1, 0.06f}, {-1, 0}, {-1, 0}},             // 3 arc: out of silence and back to it
    {{0, 0.50f}, {0.35f, 0.85f}, {0.60f, 0.65f}, {0.85f, 0.90f}, {1, 0.20f}},   // 4 a day outside: always there, never empty
};
static const MagMood kMagMoods[] = {
    {"Deep rest", "slow deep ambient music for rest, warm and low", false, {"singing bowls", "deep sub bass drone", "soft choir, wordless", "harp arpeggios"}, {0.6f, 0.45f, 0.35f, 0}, 12, 0},
    {"Ocean", "deep ocean at night, slow waves of sound", false, {"ocean waves, slow", "deep ocean sub bass drone, slow swells", "slow string orchestra", "harp arpeggios"}, {0.5f, 0.5f, 0.45f, 0}, 12, 1},
    {"Forest morning", "sunrise in a forest, gentle acoustic music", false, {"fingerpicked acoustic guitar", "bansuri flute", "field recording of rain", "hand percussion, congas and shakers"}, {0.6f, 0.4f, 0.25f, 0}, 6, 2},
    {"Ceremony", "ancient ceremony, ritual drums and drones", true, {"slow frame drum heartbeat, low toms", "throat singing drone", "long low gong swells", "didgeridoo drone"}, {0.55f, 0.45f, 0.35f, 0}, 20, 3},
    {"Heartbeat", "steady slow pulse, grounding low music", true, {"slow heartbeat pulse, very low", "moog bass, round and slow", "rhodes electric piano", "low toms, slow and wide"}, {0.55f, 0.45f, 0.4f, 0}, 12, 1},
    {"Weightless", "floating in space, vast shimmering ambient", false, {"granular shimmer", "rhodes electric piano", "deep sub bass drone", "soft choir, wordless"}, {0.5f, 0.45f, 0.4f, 0}, 20, 3},
    {"Night drive", "night drive, hypnotic electronic groove", true, {"808 drum machine", "acid bassline", "rhodes electric piano", "clean electric guitar, chorus"}, {0.5f, 0.5f, 0.35f, 0}, 6, 2},
    {"Rise", "uplifting, building energy, euphoric", true, {"tight acoustic drum kit", "picked electric bass", "grand piano, romantic", "bright brass section"}, {0.45f, 0.45f, 0.5f, 0}, 6, 2},
    {"Jazz lounge", "late night jazz lounge, smoky and relaxed", true, {"brushed jazz drums", "walking upright bass", "rhodes electric piano", "tenor saxophone"}, {0.4f, 0.5f, 0.45f, 0.35f}, 12, 1},
    {"Cinematic", "epic cinematic score, slow build to a huge climax", true, {"slow string orchestra", "low toms, slow and wide", "soft choir, wordless", "bright brass section"}, {0.6f, 0.3f, 0.35f, 0}, 20, 2},
    // what a piece is for: the opening screen's choices. Low sounds first, because the bed is where it is felt
    {"Energize", "energizing vibroacoustic journey, deep pulsing low end, rising momentum", true, {"slow heartbeat pulse, very low", "moog bass, round and slow", "low toms, slow and wide", "granular shimmer"}, {0.55f, 0.5f, 0.4f, 0.25f}, 12, 2},
    {"Heal", "healing vibroacoustic journey, deep warm sub bass waves and long silences", false, {"deep sub bass drone", "singing bowls", "soft choir, wordless", "slow string orchestra"}, {0.6f, 0.5f, 0.3f, 0.25f}, 20, 0},
    {"Motivate", "motivating vibroacoustic journey, steady low drums building to a peak", true, {"low toms, slow and wide", "moog bass, round and slow", "slow string orchestra", "grand piano, romantic"}, {0.5f, 0.5f, 0.4f, 0.3f}, 12, 2},
    {"Inspire", "inspiring vibroacoustic journey, vast slow swells of low sound opening into light", false, {"deep ocean sub bass drone, slow swells", "slow string orchestra", "soft choir, wordless", "harp arpeggios"}, {0.55f, 0.5f, 0.35f, 0.25f}, 20, 3},
    {"Nature", "real recordings: sea, birds, kalimba, wine glasses, the deep", false, {"ocean waves, slow", "birds in the woods", "kalimba, soft and slow", "wine glasses, long and pure"}, {0.75f, 0.6f, 0.65f, 0.55f}, 12, 4},
};
static const int kNature = 14;
static const int kIntent[6] = {14, 10, 11, 12, 13, 9};      // Nature, Energize, Heal, Motivate, Inspire, Cinematic
static const int kMagMoodN = (int)(sizeof kMagMoods / sizeof kMagMoods[0]);
static int gMood = -2;                      // the mood this piece started from (-1 = a blank piece, -2 = never chosen)
// instruments you built and kept: two sounds melted together, a way of playing, a place in the sound space
struct MyInstr { std::string name, a, b; float mix = 0.5f; int artic = -1, play = 0; float pos[3] = {0, 0, 0}; };
static std::vector<MyInstr> gMyInstr;
static bool gMyInstrLoaded = false;
// ── the piece: blends laid end to end on a timeline. Each block is a setting of
// the six faders and how long to stay there; the playhead walks it and the
// faders glide from block to block. Select a block and move the faders to tune it.
static std::vector<MagBlock> gPiece;
static int gPieceSel = -1, gPieceAt = -1;
static double gPieceT = 0;
static bool gPiecePlaying = false, gPieceLoop = false; static bool gJamSong = false;      // the piece plays on top of the song in Spotify
static std::string gMagRecMsg, gMagRecFolder;
static double pieceLen() { double t = 0; for (auto& b : gPiece) t += b.sec; return t; }
// the body mix: how much of the generated music each of the five channels gets
static float gZoneLvl[NZONES] = {1, 1, 1, 1, 1};
static bool gZoneMute[NZONES] = {false, false, false, false, false};
static int gZoneSolo = -1;
static int gJourney = -1;                 // the journey this jam started from (-1 = none)
static void savePiece() {
    if (gMagenta.noSave) return;
    FILE* f = fopen(appSupportFile(gMagenta.mrt3() ? "create_mrt3.txt" : "create_arrangement.txt").c_str(), "w");
    if (!f) return;
    fprintf(f, "loop %d\njourney %d\nmood %d\n", (int)gPieceLoop, gJourney, gMood);
    for (int z = 0; z < NZONES; z++) fprintf(f, "zone %d %g %d\n", z, gZoneLvl[z], (int)gZoneMute[z]);
    for (auto& b : gPiece) fprintf(f, "block %g %g %g %g %g %g %g %s\n", b.sec, b.w[0], b.w[1], b.w[2], b.w[3], b.w[4], b.w[5], b.name);
    for (auto& p : gCurve) fprintf(f, "curve %g %g\n", p.x, p.y);
    fclose(f);
}
static void loadPiece() {
    gPiece.clear();
    std::vector<ImVec2> curve;
    if (FILE* f = fopen(appSupportFile(gMagenta.mrt3() ? "create_mrt3.txt" : "create_arrangement.txt").c_str(), "r")) {
        char line[200]; int d, z; float v; float cx, cy;
        while (fgets(line, sizeof line, f)) {
            MagBlock b = {}; int off = 0;
            if (sscanf(line, "loop %d", &d) == 1) gPieceLoop = d != 0;
            else if (sscanf(line, "curve %f %f", &cx, &cy) == 2) curve.push_back(ImVec2(std::min(1.0f, std::max(0.0f, cx)), std::min(1.0f, std::max(0.0f, cy))));
            else if (sscanf(line, "journey %d", &d) == 1) gJourney = d;
            else if (sscanf(line, "mood %d", &d) == 1) gMood = std::min(kMagMoodN - 1, std::max(-2, d));
            else if (sscanf(line, "zone %d %f %d", &z, &v, &d) == 3 && z >= 0 && z < NZONES) { gZoneLvl[z] = std::min(1.5f, std::max(0.0f, v)); gZoneMute[z] = d != 0; }
            else if (sscanf(line, "block %f %f %f %f %f %f %f %n", &b.sec, &b.w[0], &b.w[1], &b.w[2], &b.w[3], &b.w[4], &b.w[5], &off) >= 7) {
                snprintf(b.name, sizeof b.name, "%s", off > 0 ? line + off : "");
                for (char* c = b.name; *c; c++) if (*c == '\n' || *c == '\r') *c = 0;
                b.sec = std::min(1200.0f, std::max(5.0f, b.sec));
                gPiece.push_back(b);
            }
        }
        fclose(f);
    }
    if (curve.size() >= 2) { curve.front().x = 0; curve.back().x = 1; gCurve = curve; }
    if (gPiece.empty()) {            // a first arrangement: pad and piano, then bass, then drums, and out
        static const MagBlock kFirst[4] = {
            {"Intro", {0.6f, 0.3f, 0, 0, 0, 0}, 30}, {"Build", {0.5f, 0.4f, 0.5f, 0, 0, 0}, 45},
            {"Peak", {0.4f, 0.4f, 0.6f, 0.7f, 0, 0}, 60}, {"Outro", {0.6f, 0.2f, 0.2f, 0, 0, 0}, 30}};
        for (const MagBlock& b : kFirst) gPiece.push_back(b);
    }
}
static void pieceSeek(double t) { gPieceT = std::min(std::max(0.0, t), pieceLen()); gPieceAt = -1; }
// how long the whole piece is: its parts keep their proportions
static void setPieceLen(double sec) {
    const double len = pieceLen();
    if (len <= 0 || gPiece.empty()) return;
    const double at = gPieceT / len;
    for (auto& b : gPiece) b.sec = (float)std::min(1200.0, std::max(5.0, b.sec * sec / len));
    gPieceT = at * pieceLen(); gPieceAt = -1;
}
// what is heard of the curve: when the piece loops, its last stretch bends to where it starts, so the circle closes
static float curveHeard(float t) {
    float v = curveAt(t);
    if (gPieceLoop && t > 0.92f && !gCurve.empty()) { float u = std::min(1.0f, (t - 0.92f) / 0.08f); u = u * u * (3 - 2 * u); v += (gCurve.front().y - v) * u; }
    return v;
}
static int gScoreView = 0;              // the lanes show: 0 what is coming while it plays, everything when stopped · 1 everything · 2 what is coming
static int gCreatePage = 0;             // Create: 0 choose what it is for · 1 the bed and play · 2 the tools
// how loud the journey is at a height of its curve: the top is full, most of the way
// down is only softer, and the very bottom is near silence (about 30 dB under)
static float journeyGain(float c) { return 0.03f + 0.97f * std::pow(std::min(1.0f, std::max(0.0f, c)), 0.45f); }
static void loadMyInstr() {
    gMyInstrLoaded = true; gMyInstr.clear();
    FILE* f = fopen(appSupportFile("instruments.txt").c_str(), "r");
    if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        std::string l(line); while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        std::vector<std::string> q; size_t a = 0;
        for (size_t i = 0; i <= l.size(); i++) if (i == l.size() || l[i] == '|') { q.push_back(l.substr(a, i - a)); a = i + 1; }
        if (q.size() < 9 || q[0].empty() || q[1].empty()) continue;
        MyInstr m; m.name = q[0]; m.a = q[1]; m.b = q[2];
        m.mix = (float)atof(q[3].c_str()); m.artic = atoi(q[4].c_str()); m.play = atoi(q[5].c_str());
        for (int k = 0; k < 3; k++) m.pos[k] = (float)atof(q[6 + k].c_str());
        gMyInstr.push_back(m);
    }
    fclose(f);
}
static void saveMyInstr() {
    FILE* f = fopen(appSupportFile("instruments.txt").c_str(), "w");
    if (!f) return;
    for (const auto& m : gMyInstr) fprintf(f, "%s|%s|%s|%.3f|%d|%d|%.3f|%.3f|%.3f\n", m.name.c_str(), m.a.c_str(), m.b.c_str(), m.mix, m.artic, m.play, m.pos[0], m.pos[1], m.pos[2]);
    fclose(f);
}
// the music as it went by: the last half minute of level, for the music and each zone
struct MagHist { float m, z[NZONES]; };
static const int kMagHistN = 600;            // 20 a second
static MagHist gMagHist[kMagHistN];
static int gMagHistAt = 0;
// a pad on the controller: jump to that section
static void magScene(int i) {
    if (i < 0 || i >= (int)gPiece.size()) return;
    double t = 0; for (int k = 0; k < i; k++) t += gPiece[k].sec;
    pieceSeek(t);
    gPieceAt = i; gMagScene = -1;
    gMagFlash[MAG_SCENE0 + i] = glfwGetTime();
}
static void magDefaultBinds() {
    for (auto& b : gMagBind) b = MagBind();
    for (int i = 0; i < 6; i++) gMagBind[MAG_FADER0 + i] = {1, 77 + i, -1};   // Launch Control XL faders 1-6
    gMagBind[MAG_CHAOS] = {1, 83, -1};                                          // fader 7
    gMagBind[MAG_LEVEL] = {1, 84, -1};                                          // fader 8
    gMagBind[MAG_SOURCES] = {1, 13, -1};                                        // top row, knobs 1 and 2
    gMagBind[MAG_NOTES] = {1, 14, -1};
    for (int i = 0; i < 8; i++) gMagBind[MAG_SCENE0 + i] = {2, 24 + i, -1};    // the octave under the body pads
}
static void saveMagMidi() {
    FILE* f = fopen(appSupportFile("magenta_midi.txt").c_str(), "w");
    if (!f) return;
    fprintf(f, "keys %d\noctagon %d\nkey %d\nchord %d\n", (int)gMagKeys, (int)gMagOctagon, gMagKey, gMagChord);
    for (int i = 0; i < MAG_NCTL; i++) fprintf(f, "bind %d %d %d %d\n", i, gMagBind[i].kind, gMagBind[i].num, gMagBind[i].chan);
    fclose(f);
}
static void loadMagMidi() {
    magDefaultBinds();
    FILE* f = fopen(appSupportFile("magenta_midi.txt").c_str(), "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        int a, b, c, d;
        if (sscanf(line, "keys %d", &a) == 1) gMagKeys = a != 0;
        else if (sscanf(line, "octagon %d", &a) == 1) gMagOctagon = a != 0;
        else if (sscanf(line, "key %d", &a) == 1) gMagKey = std::min(11, std::max(0, a));
        else if (sscanf(line, "chord %d", &a) == 1) gMagChord = std::min(3, std::max(0, a));
        else if (sscanf(line, "bind %d %d %d %d", &a, &b, &c, &d) == 4 && a >= 0 && a < MAG_NCTL) gMagBind[a] = {b, c, d};
    }
    fclose(f);
}
// start a jam from one of a journey's songs: the recording is the first sound, three
// low sounds made for the bed sit ready beside it, and the sections bring them in and out
static bool magHasSong(const char* id) { for (const auto& p : gMagenta.presets) if (p.id == id) return true; return false; }
// ── Spotify into Create ──
// A song Spotify plays can be learned by listening to it (its style becomes a
// recording that blends like a journey's song), and the model can take a song
// over where it stands and carry on from it.
static int gSpMode = 0;            // 0 idle · 1 learn this song · 2 learn the next songs · 3 jam from this song · 4 the jam is on its way
static int gSpLeft = 0, gSpDone = 0;
static std::string gSpMsg, gSpTrack, gSpFirst, gSpSought;
static double gSpMsgT = -100, gSpQuietT = 0, gSpNextT = 0;
static void spotifySay(const std::string& m) { gSpMsg = m; gSpMsgT = glfwGetTime(); }
static bool spotifyBusy() { return gSpMode != 0; }
static bool spotifySaying() { return gSpMode != 0 || glfwGetTime() - gSpMsgT < 7.0; }
static std::string spotifyTitle(const SpotifyState& sp) { return sp.artist.empty() ? sp.name : sp.name + " - " + sp.artist; }
// the last seconds the tap heard, as the model wants them: 48 kHz
static std::vector<float> spotifyHeard48k(double secs) {
    std::vector<float> x = gTap.lastHeard(secs);
    const double r = gTap.tapSampleRate;
    if (x.empty() || std::fabs(r - 48000.0) < 1.0) return x;
    const size_t n = x.size() / 2, m = (size_t)((double)n * 48000.0 / r);
    std::vector<float> y(m * 2);
    for (size_t i = 0; i < m; i++) {
        const double q = (double)i * r / 48000.0;
        const size_t a = std::min((size_t)q, n - 1), b = std::min(a + 1, n - 1);
        const float f = (float)(q - (double)a);
        y[i * 2] = x[a * 2] * (1 - f) + x[b * 2] * f;
        y[i * 2 + 1] = x[a * 2 + 1] * (1 - f) + x[b * 2 + 1] * f;
    }
    return y;
}
static void spotifyLearnStart(int mode, int count) {
    std::string why;
    if (!gMagenta.installed(&why)) { spotifySay(why); return; }
    gSpMode = mode; gSpLeft = count; gSpDone = 0; gSpQuietT = 0;
    gSpFirst.clear(); gSpSought.clear(); gSpTrack.clear();
    if (gMagenta.state() == MagentaSrc::Off || gMagenta.state() == MagentaSrc::Failed) gMagenta.power(true);
    spotifySay("listening to Spotify");
}
// a learned song as the composition's song: on the first instrument, and carried
// on from if it was heard since the app opened
static void magSpotifySong(const std::string& id) {
    std::string name;
    bool passage = false;
    for (const auto& p : gMagenta.presets) if (p.id == id) { name = p.name; passage = p.hasPassage; }
    if (name.empty()) return;
    gJourney = -1; gMagSongName = name;
    gMagenta.slotRecording(0, id);
    gMagenta.slots[0].label = name;
    gMagenta.slots[0].target = 0.9f;
    if (passage) gMagPendingContinue = id;
    gMagenta.commitPrompts(); gMagenta.save();
}
static std::string gSpInflMsg;         // what the Spotify influence is doing, in words
// Spotify steers the piece: while the SPOTIFY slider is up, follow the song Spotify is playing
// (a song heard before is taken at once; a new one is listened to for about half a minute first)
static void spotifyInfluenceTick() {
    if (gMagenta.infl <= 0.005f) { gSpInflMsg = "off: the piece is only its own instruments"; return; }
    if (gMagenta.inflId.rfind("mic_", 0) == 0) { gSpInflMsg = "answering the phrase you played (LIVE > ANSWER lets go)"; return; }
    std::string have;
    for (const auto& p : gMagenta.presets) if (p.id == gMagenta.inflId) have = p.name;
    const SpotifyState sp = spotifyGet();
    if (!sp.running || sp.name.empty() || sp.player != 1) {
        gSpInflMsg = have.empty() ? "play a song in Spotify: the piece will lean towards its style" : "leaning towards " + have + " (Spotify is not playing now)";
        return;
    }
    const std::string title = spotifyTitle(sp);
    if (title == have) { gSpInflMsg = "leaning towards " + have; return; }
    for (const auto& p : gMagenta.presets) if (p.name == title) { gMagenta.setInfluence(p.id); gMagenta.save(); gSpInflMsg = "leaning towards " + title; return; }
    static double lastTry = -100;
    if (gSpMode == 0 && glfwGetTime() - lastTry > 20.0) { lastTry = glfwGetTime(); spotifyLearnStart(1, 1); }
    gSpInflMsg = gSpMode != 0 && !gSpMsg.empty() ? gSpMsg : "waiting to listen to " + sp.name;
    if (!have.empty()) gSpInflMsg += "  (still leaning towards " + have + ")";
}
static void spotifyLearnTick() {
    const std::string got = gMagenta.takeLearned();
    if (got.rfind("mic_", 0) == 0) { gMagenta.setInfluence(got); if (gMagenta.infl < 0.6f) gMagenta.infl = 0.6f; gMagenta.save(); }   // a phrase from the mic: the piece answers in its style
    else if (!got.empty() && gMagenta.infl > 0.005f) { gMagenta.setInfluence(got); gMagenta.save(); }
    spotifyInfluenceTick();           // a song has just been learned: it is in the lists now
    // AVA_SPOTIFY_LEARN=1: learn the song Spotify is playing on launch and say how it went (a check without the UI)
    static const bool hook = getenv("AVA_SPOTIFY_LEARN") != nullptr;
    if (hook) {
        static bool began = false; static std::string said;
        if (!began && glfwGetTime() > 3.0) { began = true; spotifyLearnStart(1, 1); }
        if (gSpMsg != said) { said = gSpMsg; fprintf(stderr, "[spotify] %s\n", said.c_str()); }
        if (!got.empty()) fprintf(stderr, "[spotify] learned id %s\n", got.c_str());
    }
    if (gMagenta.takeJammed()) {
        // the model is playing on from the song: hand over
        if (spotifyGet().player == 1) spotifyCmd(kSpotifyPlayPause);
        if (!gPlaying) startAudio();
        gPiecePlaying = true; gPieceT = 0; gPieceAt = -1;
        gJourney = -1; gMagSongName = gSpTrack;
        gMagenta.slots[0].label = gSpTrack;
        gMagenta.slots[0].target = 0.9f;
        gMagenta.commitPrompts(); gMagenta.save();
        gSpMode = 0;
        spotifySay("playing on from " + gSpTrack);
    }
    if (gSpMode == 0) return;
    const double tn = glfwGetTime();
    auto stop = [&](const std::string& m) { gSpMode = 0; spotifySay(m); };
    auto count = [&]() { char b[64]; snprintf(b, sizeof b, "learned %d song%s", gSpDone, gSpDone == 1 ? "" : "s"); return std::string(b); };
    if (gMagenta.state() == MagentaSrc::Failed) { stop(gMagenta.status()); return; }
    if (!gMagenta.canLearn()) { stop("the music model's library is too old to learn songs"); return; }
    if (gSpMode == 4) {          // success arrives above, as the jam
        if (!gMagenta.listening() && !gMagenta.learnMsg.empty()) stop(gMagenta.learnMsg);
        return;
    }
    const SpotifyState sp = spotifyGet();
    const double now = spotifyNow();
    if (!sp.running || sp.name.empty()) { stop("Spotify is not playing anything"); return; }
    if (sp.player != 1) {        // paused: wait a little, then let go
        if (gSpQuietT == 0) gSpQuietT = tn;
        if (tn - gSpQuietT > 20.0) stop(gSpDone ? count() + ", then Spotify stopped" : "Spotify is paused");
        else gSpMsg = "press play in Spotify";
        return;
    }
    gSpQuietT = 0;
    if (!gTap.running()) {       // still being set up, or waiting for Spotify's sound to open: not a reason to give up
        if (gListenOn.load() && (gTapState.load() == 1 || gTap.waiting.load() || tn < 8.0)) gSpMsg = "waiting for the Mac's audio";
        else stop("AVA is not listening: turn on Follow the music in Settings");
        return;
    }
    const std::string title = spotifyTitle(sp);
    if (gSpMode == 2) {
        if (title == gSpTrack) {     // this one is learned: waiting for Spotify to move on
            if (tn - gSpNextT > 12.0) stop(count() + ": Spotify did not move to another song");
            return;
        }
        if (gSpFirst.empty()) gSpFirst = title;
        else if (gSpDone > 0 && title == gSpFirst) { stop(count() + ": the playlist came round"); return; }
        // the middle of a song says more about it than its opening
        if (gSpSought != title) {
            gSpSought = title;
            if (sp.duration > 90 && sp.at(now) < sp.duration * 0.3) { spotifyCmd(kSpotifySeek, sp.duration * 0.35); return; }
        }
    }
    // unbroken seconds of this song that the tap actually holds
    const double need = gSpMode == 3 ? 12.0 : 30.0,
                 heard = std::min(std::min(38.0, sp.heard(now)), (double)gTap.histN.load() / std::max(1.0, gTap.tapSampleRate));
    char b[200];
    if (heard < need) { snprintf(b, sizeof b, "listening to %s: %d of %d s", sp.name.c_str(), (int)heard, (int)need); gSpMsg = b; return; }
    if (gMagenta.state() != MagentaSrc::Ready) { gSpMsg = "loading the music model"; return; }
    if (gMagenta.listening()) return;
    std::vector<float> x = spotifyHeard48k(std::min(heard, 30.0));
    if (!gMagenta.learn(title, std::move(x), gSpMode == 3 ? 0 : -1, gSpMode == 3)) {
        if (!gMagenta.learnMsg.empty()) stop(gMagenta.learnMsg);
        return;
    }
    gSpTrack = title; gSpDone++;
    if (gSpMode == 3) { gSpMode = 4; gSpMsg = "carrying on from " + sp.name + ": about 20 seconds"; }
    else if (gSpMode == 1) stop("learned " + sp.name);
    else if (--gSpLeft <= 0) stop(count());
    else { gSpNextT = tn; spotifyCmd(kSpotifyNext); snprintf(b, sizeof b, "learned %s  ·  %d to go", sp.name.c_str(), gSpLeft); gSpMsg = b; }
}

static void magJourney(int j, int song) {
    if (j < 0 || j >= (int)(sizeof kMagJourneys / sizeof kMagJourneys[0]) || song < 0 || song >= 6) return;
    const MagJourney& jr = kMagJourneys[j];
    const MagSong& sg = jr.songs[song];
    if (!sg.id || !magHasSong(sg.id)) return;
    static const char* kWith[3] = {"deep sub bass drone, slow swells", "warm analog pad, slowly evolving", "slow frame drum heartbeat, low toms"};
    static const MagBlock kArc[4] = {{"Begin", {0.9f, 0, 0, 0, 0, 0}, 60}, {"Deepen", {0.7f, 0.4f, 0.2f, 0, 0, 0}, 120},
                                     {"Peak", {0.6f, 0.4f, 0.4f, 0.4f, 0, 0}, 120}, {"Return", {0.9f, 0.2f, 0, 0, 0, 0}, 60}};
    gJourney = j; gMagSongName = sg.name;
    gMagenta.slotRecording(0, sg.id);
    for (int k = 1; k < MagentaSrc::kSlots; k++) {
        MagentaSrc::Slot& sl = gMagenta.slots[k];
        if (!sl.preset.empty()) gMagenta.slotRecording(k, "");
        snprintf(sl.text, sizeof sl.text, "%s", k <= 3 ? kWith[k - 1] : "");
    }
    for (auto& sl : gMagenta.slots) sl.label.clear();
    for (auto& sl : gMagenta.slots) for (const auto& p : gMagenta.presets) if (p.id == sl.preset) sl.label = p.name;
    gMagenta.slots[0].label = sg.name;
    for (int k = 0; k < MagentaSrc::kSlots; k++) gMagenta.slots[k].target = kArc[0].w[k];     // eases there
    gMagenta.drums = jr.drums; gMagenta.chaos = 1.0f;
    gPiece.assign(kArc, kArc + 4);
    gPieceSel = -1; gPieceAt = -1; gPieceT = 0; gMagScene = -1;
    gMagPendingContinue = sg.id;
    gMagenta.commitPrompts(); gMagenta.save(); savePiece();
}
// start a piece from a mood, or move the piece that is playing over to it. Nothing
// is switched: instruments that stay keep their level, the ones that change melt
// from the old sound into the new one, the ones that go fade out. At rest the mood
// also brings its own length and journey; while it plays, the journey under way is kept.
static std::string natureDir() {
#ifdef __APPLE__
    char exe[2048]; uint32_t sz = sizeof exe; struct stat st{};
    if (_NSGetExecutablePath(exe, &sz) == 0) { const std::string c = std::string(dirname(exe)) + "/../Resources/nature"; if (stat(c.c_str(), &st) == 0) return c; }
#endif
#ifdef AVA_ASSETS_DIR
    return AVA_ASSETS_DIR "/nature";
#else
    return "nature";
#endif
}
static void magMood(int m) {
    const bool nat = m == kNature;
    if (nat != gMagenta.nature.on.load() && gMagenta.playing()) gMagenta.pause();      // the model and the recordings do not cross over: press play again
    gMagenta.nature.on.store(nat); if (nat) gMagenta.nature.load(natureDir());
    gMagenta.infl = 0;                    // a new piece is its own: no song from another day bends it
    const bool live = gMagenta.playing();
    const int last = MagentaSrc::kSlots - 1;
    gJourney = -1; gMagSongName.clear(); gMagPendingContinue.clear(); gMagRadioName.clear();
    gMood = m < 0 || m >= kMagMoodN ? -1 : m;
    for (int k = 0; k < MagentaSrc::kSlots; k++) {
        MagentaSrc::Slot& sl = gMagenta.slots[k];
        const char* t = gMood < 0 ? "" : k < 4 ? kMagMoods[gMood].snd[k] : k == last ? kMagMoods[gMood].desc : "";
        const float lv = gMood < 0 ? 0.0f : k < 4 ? kMagMoods[gMood].lvl[k] : k == last ? 0.5f : 0.0f;
        if (!t[0]) { gMagenta.remove(k); continue; }
        if (!sl.preset.empty()) gMagenta.slotRecording(k, "");
        const float was = live ? sl.w : 0.0f;
        sl = MagentaSrc::Slot();
        snprintf(sl.text, sizeof sl.text, "%s", t);
        sl.w = was; sl.target = lv;
    }
    if (gMood >= 0) gMagenta.drums = kMagMoods[gMood].drums;
    // a new piece is already a composition: its instruments come in one after the other, and the later ones leave first
    if (gMood >= 0 && !live) {
        static const float kIn[4] = {0.0f, 0.10f, 0.24f, 0.42f}, kOut[4] = {1.0f, 1.0f, 0.90f, 0.78f};
        for (int k = 0; k < 4; k++) if (gMagenta.slots[k].text[0]) { gMagenta.slots[k].from = kIn[k]; gMagenta.slots[k].to = kOut[k]; }
    }
    if (nat) {      // five sounds, all of them there within the first half minute, to the end
        static const float kIn[5] = {0, 0.008f, 0.02f, 0.035f, 0}; MagentaSrc::Slot& d = gMagenta.slots[4]; const float was = live ? d.w : 0; d = MagentaSrc::Slot();
        snprintf(d.text, sizeof d.text, "%s", NatureSrc::voice(NatureSrc::kDeep).key); d.w = was; d.target = 0.7f; gMagenta.slots[last] = MagentaSrc::Slot();
        for (int k = 0; k < 5; k++) { gMagenta.slots[k].from = kIn[k]; gMagenta.slots[k].to = 1; }
    }
    if (!live) {
        if (gMood >= 0) {
            gCurve.clear();
            for (const auto& pt : kMagArc[kMagMoods[gMood].arc]) { if (pt[0] < 0) break; gCurve.push_back(ImVec2(pt[0], pt[1])); }
            setPieceLen(kMagMoods[gMood].minutes * 60.0);
        }
        gPieceT = 0; gPieceAt = -1;
        for (auto& sl : gMagenta.slots) sl.w = sl.target;
    }
    gMagPick = 0; gShapeOpen = -1;
    gMagenta.commitPrompts(); gMagenta.save(); savePiece();
}
#ifdef __APPLE__
static void magSetControl(int ctl, float v01) {
    gMagFlash[ctl] = glfwGetTime();
    if (ctl < 6) { gMagenta.slots[ctl].w = gMagenta.slots[ctl].target = v01; gMagScene = -1; }
    else if (ctl == MAG_CHAOS) gMagenta.chaos = 0.6f + 1.2f * v01;
    else if (ctl == MAG_SOURCES) gMagenta.followStyle = 6.0f * v01;
    else if (ctl == MAG_NOTES) gMagenta.followNotes = 8.0f * v01;
    else if (ctl == MAG_LEVEL) gMagenta.levelDb = -30.0f + 36.0f * v01;
}
// true = the event belonged to Magenta and is used up
static bool magMidi(const MidiEvent& e) {
    const bool live = gMagenta.state() == MagentaSrc::Ready;
    const bool noteOn = e.type == 0x90, noteOff = e.type == 0x80, cc = e.type == 0xB0;
    if (gMagLearn >= 0 && (noteOn || cc)) {          // LEARN: the first thing moved binds to the armed control
        const bool trigger = gMagLearn >= MAG_SCENE0;
        if (cc || trigger) {
            for (auto& b : gMagBind) if (b.kind == (cc ? 1 : 2) && b.num == e.a && (b.chan < 0 || b.chan == e.channel)) b = MagBind();
            gMagBind[gMagLearn] = {cc ? 1 : 2, e.a, e.channel};
            gMagLearn = -2;
            saveMagMidi();
            return true;
        }
    }
    if (!live) return false;
    if (cc || noteOn)
        for (int i = 0; i < MAG_NCTL; i++) {
            const MagBind& b = gMagBind[i];
            if (b.kind != (cc ? 1 : 2) || b.num != e.a || (b.chan >= 0 && b.chan != e.channel)) continue;
            if (i >= MAG_SCENE0) { if (noteOn || e.b >= 64) magScene(i - MAG_SCENE0); }
            else if (cc) magSetControl(i, e.b / 127.0f);
            else continue;
            return true;
        }
    if (noteOff) for (int i = MAG_SCENE0; i < MAG_NCTL; i++) if (gMagBind[i].kind == 2 && gMagBind[i].num == e.a) return true;
    // MRT2 follows pitches. For MRT3, held keys only gate TOUCH parts.
    if (gMagKeys && (noteOn || noteOff) && e.a >= 48) { gMagenta.note(e.a, noteOn); return true; }
    return false;
}
#endif
// ── Create: playing along (the LIVE page) ──
// MRT3 uses the dry mic audio itself. The pitch readout remains a tuner only.
// MRT2 FOLLOW holds one detected note for the model like a key
// on a keyboard, on top of the KEY's own notes, so it plays around what is being played.
// MIRROR: a phrase played into the mic is handed to the model, which answers in its style
// or carries on from it. LOOPS and CUE live in LiveJam (live_jam.h).
static bool gFollow = false;
static int gFollowLow = 1;              // what is listened for: 0 a voice (from 60 Hz) · 1 an instrument (from 200 Hz: harmonica, flute)
// MRT3 on Google's own engine: what it plays (-2 as the drums switch says, -1 it decides, else 0..6),
// how much it takes its style from what it hears, and how early its sound is let out (ms)
// -3 is the jam: AVA listens to what you play (bass, drums, or the rest) and has the model play
// the parts you leave, so on the bed you and it are felt in different zones.
static int gMrt3Role = -3;
static int gJamYou = 0, gJamRole = -2;   // what you are heard playing (bass 1 · drums 2 · other 4), and the role that leaves it
static float gMrt3Mirror = 0.0f, gMrt3Offset = 60.0f;
static void pushMrt3Live() { gMagenta.mrt3Param(0, (float)(gMrt3Role == -3 ? gJamRole : gMrt3Role)); gMagenta.mrt3Param(1, gMrt3Mirror); gMagenta.mrt3Param(2, gMrt3Offset); }
static float gFollowHold = 0.6f;        // a note stays held this long after it stops, so the model has time to hear it
static int gFollowNote = -1; static float gFollowHz = 0, gFollowSure = 0;
static long long gMirrorFrom = -1;      // a phrase is being listened to since this moment of the mic (-1 = not listening)
static std::string gLiveMsg; static double gLiveMsgT = -100;
static int gCreateRight = 0;            // the right card's page: 0 the five layers · 1 the sounds to play by hand · 2 live
static void liveSay(const std::string& m) { gLiveMsg = m; gLiveMsgT = glfwGetTime(); }
static int gPhraseBars = 4;             // repeat to renew: how long the held phrase is
static std::string gPhraseMsg;          // what it is waiting for ("" = nothing)
static bool gSupNoDrums = false;        // the drums sit out while somebody plays along
#include "agent_band.h"
#include "agent_band_glue.inc"
#include "canvas_data.inc"
static void saveLive() {
    if (getenv("AVA_SHOT")) return;
    if (FILE* f = fopen(appSupportFile(gMagenta.mrt3() ? "live_mrt3.txt" : "live.txt").c_str(), "w")) {
        fprintf(f, "follow %d %d %g\nfeel %d\ncue %d %g %g\n", (int)gFollow, gFollowLow, gFollowHold, (int)gJam.micFeel.load(), gOut.cueChanL.load(), gJam.cueLevel.load(), gJam.dropSec.load());
        const JamSupport& u = gJam.sup;
        fprintf(f, "support %g %g %g %g %g %g %d\n", u.amount.load(), u.duckDb.load(), u.roomDb.load(), u.space.load(), u.answer.load(), u.backSec.load(), (int)gSupNoDrums);
        fprintf(f, "renew %g %d\n", gJam.phrase.renew.load(), gPhraseBars);
        bandSave(f);
        if (gMagenta.mrt3()) fprintf(f, "mrt3 %d %g %g\n", gMrt3Role, gMrt3Mirror, gMrt3Offset);
        fclose(f);
    }
}
static void loadLive() {
    gJam.sup.amount.store(0.6f);        // it supports until told to lead
    gBand.on = true; gBand.give = 0.35f;  // the instruments are a band until told otherwise (SUPPORT already turns the whole of it down for you)
    FILE* f = fopen(appSupportFile(gMagenta.mrt3() ? "live_mrt3.txt" : "live.txt").c_str(), "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof line, f)) {
        int a, b; float x, y;
        if (bandLoad(line)) continue;
        if (sscanf(line, "follow %d %d %f", &a, &b, &x) == 3) { gFollow = a != 0; gFollowLow = b ? 1 : 0; gFollowHold = std::min(4.0f, std::max(0.1f, x)); }
        else if (sscanf(line, "renew %f %d", &x, &a) == 2) { gPhraseBars = a == 2 || a == 8 ? a : 4; }
        else if (sscanf(line, "feel %d", &a) == 1) gJam.micFeel.store(a != 0);
        else if (sscanf(line, "cue %d %f %f", &a, &x, &y) == 3) { gOut.cueChanL.store(a < -1 || a > 14 ? -1 : a); gJam.cueLevel.store(std::min(2.0f, std::max(0.0f, x))); gJam.dropSec.store(std::min(30.0f, std::max(0.5f, y))); }
        else if (float u0, u1, u2, u3, u4, u5; sscanf(line, "support %f %f %f %f %f %f %d", &u0, &u1, &u2, &u3, &u4, &u5, &a) == 7) {
            auto c = [](float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); };
            JamSupport& u = gJam.sup;
            u.amount.store(c(u0, 0, 1)); u.duckDb.store(c(u1, 0, 24)); u.roomDb.store(c(u2, 0, 18)); u.space.store(c(u3, 0, 1)); u.answer.store(c(u4, 0, 1)); u.backSec.store(c(u5, 0.2f, 8)); gSupNoDrums = a != 0;
        }
        else if (sscanf(line, "mrt3 %d %f %f", &a, &x, &y) == 3) { gMrt3Role = a < -3 || a > 6 ? -3 : a; gMrt3Mirror = std::min(1.0f, std::max(0.0f, x)); gMrt3Offset = std::min(200.0f, std::max(0.0f, y)); }
    }
    fclose(f);
    pushMrt3Live();
}
// the phrase is over: hand it to the model. carryOn = it also listens to it and plays on from it.
static void mirrorEnd(bool carryOn) {
    if (gMirrorFrom < 0) return;
    std::vector<float> x = gJam.micSince(gMirrorFrom);
    gMirrorFrom = -1;
    if (x.size() / 2 < 48000) { liveSay("under a second: play a longer phrase"); return; }
    double sq = 0; for (float v : x) sq += (double)v * v;
    if (std::sqrt(sq / (double)x.size()) < 0.0008) { liveSay("the mic heard nothing"); return; }
    if (gMagenta.state() != MagentaSrc::Ready) { liveSay("press PLAY first: the model is not loaded"); return; }
    // the style is read ten seconds at a time: a shorter phrase is repeated until it fills that
    std::vector<float> y = x;
    while (y.size() / 2 < 484800) y.insert(y.end(), x.begin(), x.end());
    if (y.size() / 2 > 24 * 48000) y.erase(y.begin(), y.end() - 24 * 48000 * 2);
    char nm[48]; time_t tt = time(nullptr); strftime(nm, sizeof nm, "Phrase %H.%M.%S", localtime(&tt));
    if (!gMagenta.learn(nm, std::move(y), -1, carryOn, "mic_")) liveSay(gMagenta.learnMsg.empty() ? "the model is busy listening: try again in a moment" : gMagenta.learnMsg);
    else liveSay(carryOn ? "carrying on from your phrase (it takes over in about 40 s)" : "reading your phrase: the piece will lean towards it");
}
static void liveTick(float dt) {
    static int cand = -1, sounding = -1; static float candT = 0, lostT = 0;
    const bool on = gFollow && gMicOn && gIn.running() && gMagenta.state() == MagentaSrc::Ready;
    gMagenta.guide.store(on && gMagenta.mrt3());
    {   // SUPPORT: the quick part (level, the dip) is done in the audio; the slow part is asked of the model here.
        // Some calm always, more of it while somebody plays.
        const JamSupport& u = gJam.sup;
        const float am = u.amount.load(), sp = am * u.space.load(), y = gMicOn ? u.you.load() : 0.0f;
        gMagenta.spaceAll = -sp * (0.35f + 0.45f * y);
        gMagenta.chaosCut = sp * (0.20f + 0.25f * y);
        gMagenta.drumsRest = gSupNoDrums && am > 0.05f && y > 0.5f;
        static float tSent = 1.0f; const float tw = 1.0f - gMagenta.chaosCut;
        if (gMagenta.mrt3() && std::fabs(tw - tSent) > 0.02f) { tSent = tw; gMagenta.mrt3Param(3, tw); }
    }
    {   // repeat to renew: hold a phrase while the knob is under "always new"
        static int startsSeen = 0, barsHeld = 4; static long long from = 0; static float tryT = 0, alignT = 0;
        PhraseLoop& p = gJam.phrase;
        p.level.store(std::min(1.0f, std::max(0.0f, gMagenta.journeyLevel.load())));
        if (gMagenta.starts != startsSeen) { startsSeen = gMagenta.starts; from = gJam.capFrames(); p.stop(); }      // another piece: its own phrase
        const bool want = p.renew.load() < 0.995f && gCreatePage == 2;      // only where its control is seen (Tools), and never kept from the last launch: it was a loop nobody could find
        if (p.on() && (!want || barsHeld != gPhraseBars)) p.stop();
        gPhraseMsg.clear();
        if (want && !p.on() && gMagenta.playing()) {
            const double have = (double)(gJam.capFrames() - from) / LiveJam::kSR;
            gPhraseMsg = "listening for a phrase";
            tryT += dt;
            if (have >= 12.0 && tryT >= 1.0f && p.state.load() == 0) {      // twelve seconds: enough to find a beat in
                tryT = 0;
                if (gJam.holdPhrase(gPhraseBars, from).frames) { barsHeld = gPhraseBars; gPhraseMsg.clear(); }
            }
        } else tryT = 1.0f;
        if (p.on() && (alignT += dt) > 0.25f) { alignT = 0; p.align(); }
    }
    int n = -1;
    gFollowHz = 0; gFollowSure = 0;
    if (gMicOn && gIn.running()) {
        float buf[4096], hz, sure, rms;
        gJam.micMono(buf, 4096);
        LiveJam::pitch(buf, 4096, hz, sure, rms, gFollowLow ? 200.0f : 60.0f);
        if (hz > 0 && sure >= 0.8f && rms >= 0.004f) {
            gFollowHz = hz; gFollowSure = sure;
            n = (int)std::lround(69.0 + 12.0 * std::log2(hz / 440.0));
            while (n < 36) n += 12;
            while (n > 96) n -= 12;
        }
        // the jam: which part you are playing, heard over a few seconds, and the model takes the others
        if (gMagenta.mrt3() && gMrt3Role == -3) {
            static float score[3] = {0, 0, 0}, held = 0;      // bass · drums · other
            float hz2, sure2, rms2;
            LiveJam::pitch(buf, 4096, hz2, sure2, rms2, 40.0f);
            double lo = 0, all = 0; float lp = 0, pk = 0;
            for (int i = 0; i < 4096; i++) { lp += (buf[i] - lp) * 0.0207f; lo += (double)lp * lp; all += (double)buf[i] * buf[i]; pk = std::max(pk, std::fabs(buf[i])); }   // under about 160 Hz
            const bool heard = on && rms2 >= 0.006f;
            int c = -1;
            if (heard) {
                const float low = all > 1e-9 ? (float)(lo / all) : 0, crest = pk / std::max(1e-5f, rms2);
                if ((sure2 >= 0.75f && hz2 > 0 && hz2 < 170.0f) || low > 0.6f) c = 0;
                else if (sure2 < 0.5f && crest > 4.0f) c = 1;
                else c = 2;
            }
            const float k = std::min(1.0f, dt / (heard ? 2.5f : 8.0f));      // what you stopped playing is let go of slowly
            for (int i = 0; i < 3; i++) score[i] += ((i == c ? 1.0f : 0.0f) - score[i]) * k;
            int you = 0;
            for (int i = 0; i < 3; i++) if (score[i] > ((gJamYou >> i) & 1 ? 0.15f : 0.35f)) you |= 1 << i;
            held += dt;
            if (you != gJamYou && held >= 4.0f) {             // a change of part is a change in the music: not more often than this
                static const int kRoleOf[8] = {6, 0, 1, 3, 2, 4, 5, 6};
                const int it = 7 & ~you;
                gJamYou = you; held = 0;
                gJamRole = !you ? -2 : it ? kRoleOf[it] : 2;   // you play everything: it adds colour on top
                pushMrt3Live();
            }
        }
    }
    if (gMrt3Role == -3 && gJamYou && !(gMicOn && gIn.running())) { gJamYou = 0; gJamRole = -2; pushMrt3Live(); }
    if (!on || gMagenta.mrt3()) n = -1;
    if (n == cand) candT += dt; else { cand = n; candT = 0; }
    if (n >= 0 && candT >= 0.045f) {            // the same note for 45 ms: it is being played
        lostT = 0;
        if (n != sounding) { if (sounding >= 0) gMagenta.note(sounding, false); gMagenta.note(n, true); sounding = n; }
    }
    if (n < 0) { lostT += dt; if (sounding >= 0 && (lostT > gFollowHold || !on)) { gMagenta.note(sounding, false); sounding = -1; } }
    gFollowNote = sounding;
    if (gMirrorFrom >= 0 && gJam.micFrames() - gMirrorFrom > 24LL * 48000) mirrorEnd(false);   // 24 seconds is all the model takes
}
// The picture of the music: a sum of spherical harmonics. Each band of what the model is playing (lowest to
// highest) feeds one degree (0 .. 8): the band's level is that degree's amount, shared between its orders by how
// hard the band is striking, and each order's phase turns at a speed set by the band's level and the stereo width.
// Kept up every frame (shTick), drawn by the instrument panel, and felt on the bed when FEEL is on.
static const int SHL = 8;
static float shE[SHL + 1] = {0}, shC[SHL + 1] = {0}, shPh[SHL + 1][SHL + 1] = {{0}}, shA[SHL + 1][SHL + 1] = {{0}}, shN[SHL + 1][SHL + 1] = {{0}}, shBase = 0.4f;
static float gFeelGain[NZONES] = {1, 1, 1, 1, 1};      // what FEEL makes of each zone right now (1 = untouched, never above 1)
// the sum of every degree above 0 in the direction m (a unit vector, y up); only >= 0: that one degree alone
static float shSum(const float* m, int only) {
    const float x = std::min(1.0f, std::max(-1.0f, m[1])), sx = std::sqrt(std::max(0.0f, 1.0f - x * x)), ph = std::atan2(m[2], m[0]);
    float f = 0, pmm = 1.0f;
    for (int mm = 0; mm <= SHL; mm++) {
        if (mm) pmm *= -(2 * mm - 1) * sx;                    // P_m^m
        float p0 = pmm, p1 = x * (2 * mm + 1) * pmm;
        const float cm = std::cos(mm * ph), sm = std::sin(mm * ph);
        for (int l = mm; l <= SHL; l++) {
            float pl;
            if (l == mm) pl = p0; else if (l == mm + 1) pl = p1;
            else { pl = ((2 * l - 1) * x * p1 - (l + mm - 1) * p0) / (l - mm); p0 = p1; p1 = pl; }
            if (l == 0) continue;                            // degree 0 is the size of the whole form
            if (only >= 0 && l != only) continue;
            const float am = shA[l][mm];
            if (am > 1e-5f) f += am * shN[l][mm] * pl * (cm * std::cos(shPh[l][mm]) - sm * std::sin(shPh[l][mm]));
        }
    }
    return f;
}
// where zone z of the body lies on the form: five places down one side of it, head near the top, feet near the
// bottom. Turning (feelTurn) walks the body round the form, so it feels the same music from another side.
static void feelDir(int z, float* m) {
    const float th = (z + 0.5f) / NZONES * 3.1415927f, ph = gMagenta.feelTurn;
    m[0] = std::sin(th) * std::cos(ph); m[1] = std::cos(th); m[2] = std::sin(th) * std::sin(ph);
}
// The same nine bands for whatever the engine is being fed (Audio mode: the Mac's sound, the mic, a file),
// read on the window's thread from the engine's last 21 ms. Used for the picture when the model is not playing.
static float gLiveBand[SHL + 1] = {0}, gLiveHit[SHL + 1] = {0}, gLiveWide = 0;
static void liveBandsTick(float dt) {
    static const float kHz[SHL] = {60, 120, 250, 500, 1000, 2000, 4000, 8000};
    static float kA[SHL] = {0}, lp[SHL] = {0}, env[SHL + 1] = {0}, slow[SHL + 1] = {0}, sideEnv = 0;
    if (kA[0] == 0) for (int k = 0; k < SHL; k++) kA[k] = 1.0f - std::exp(-6.2831853f * kHz[k] / 48000.0f);
    const int N = Engine::kVecLen, w0 = gEngine.vecW.load(std::memory_order_relaxed);
    double e[SHL + 1] = {0}, es = 0, em = 0;
    for (int i = 0; i < N; i++) {
        const int q = (w0 + i) % N;
        const float L = gEngine.vecL[q], R = gEngine.vecR[q], x = 0.5f * (L + R), sd = 0.5f * (L - R);
        float prev = 0;
        for (int k = 0; k < SHL; k++) { lp[k] += (x - lp[k]) * kA[k]; const float b = lp[k] - prev; prev = lp[k]; e[k] += (double)b * b; }
        const float hi = x - prev; e[SHL] += (double)hi * hi;
        es += (double)sd * sd; em += (double)x * x;
    }
    for (int k = 0; k <= SHL; k++) {
        const float db = 10.0f * std::log10((float)(e[k] / N) + 1e-12f);
        const float lv = gPlaying ? std::min(1.0f, std::max(0.0f, (db + 62.0f) / 44.0f)) : 0.0f;
        env[k] += (lv - env[k]) * std::min(1.0f, dt / (lv > env[k] ? 0.015f : 0.22f));
        slow[k] += (env[k] - slow[k]) * std::min(1.0f, dt / 0.18f);
        gLiveBand[k] = env[k]; gLiveHit[k] = std::min(1.0f, std::max(0.0f, (env[k] - slow[k]) * 6.0f));
    }
    sideEnv += ((float)std::sqrt(es / (em + es + 1e-12)) - sideEnv) * std::min(1.0f, dt / 0.3f);
    gLiveWide = gPlaying ? std::min(1.0f, sideEnv * 2.0f) : 0.0f;
}
static void shTick(float dtIn, bool model) {
    const bool live = !model && gPlaying;      // no model music: the picture is of what the engine is fed
    const bool playing = model || live;
    if (live) liveBandsTick(std::min(0.1f, dtIn));
    if (shN[0][0] == 0) {
        double fact[2 * SHL + 2]; fact[0] = 1; for (int i = 1; i < 2 * SHL + 2; i++) fact[i] = fact[i - 1] * i;
        for (int l = 0; l <= SHL; l++) for (int mm = 0; mm <= l; mm++) shN[l][mm] = (float)(std::sqrt(fact[l - mm] / fact[l + mm]) * (mm ? 1.41421356 : 1.0));
    }
    const float dt = std::min(0.1f, dtIn), deg = std::min((float)SHL, std::max(0.0f, gMagenta.shDeg));
    const float wide = model ? gMagenta.side.load() : live ? gLiveWide : 0.0f;
    static const bool fake = getenv("AVA_SH_TEST") != nullptr;      // screenshots: stand-in levels, no model needed
    float tot = 0;
    for (int l = 0; l <= SHL; l++) {
        float lv = model ? gMagenta.band[l].load() : live ? gLiveBand[l] : 0.0f, hit = model ? gMagenta.bandHit[l].load() : live ? gLiveHit[l] : 0.0f;
        if (fake) { lv = 0.45f + 0.35f * std::sin(1.7f * l + 0.6f); hit = 0.5f + 0.5f * std::sin(2.3f * l); shE[l] = lv; shC[l] = hit; shPh[l][l / 2] = 0.7f * l; }
        shE[l] += (lv - shE[l]) * (1.0f - std::exp(-dt / 0.10f));
        shC[l] += (hit - shC[l]) * (1.0f - std::exp(-dt / (hit > shC[l] ? 0.05f : 0.35f)));
        const float gate = std::min(1.0f, std::max(0.0f, deg - l + 1.0f));      // the slider lets the top degree in gradually
        tot += shE[l];
        float wsum = 0, w[SHL + 1];
        for (int mm = 0; mm <= l; mm++) { const float u = l ? (float)mm / l : 0.0f, d = u - shC[l]; w[mm] = std::exp(-d * d / 0.09f); wsum += w[mm]; }
        for (int mm = 0; mm <= l; mm++) {
            shA[l][mm] = gate * shE[l] * w[mm] / wsum * (1.0f + 0.5f * l);
            shPh[l][mm] = std::fmod(shPh[l][mm] + dt * ((l + mm) & 1 ? -1.0f : 1.0f) * (0.12f + 1.5f * shE[l] + 0.8f * wide) * (0.4f + 0.6f * mm / std::max(1, l)), 6.2831853f);
        }
    }
    const float want = playing ? 0.30f + 0.30f * std::min(1.0f, tot / 4.5f) : 0.42f;
    shBase += (want - shBase) * (1.0f - std::exp(-dt / 0.4f));
    // FEEL: every zone as strong as the form reaches towards it, measured against the body's average. The
    // strongest zone stays at its own level and the others come down, so this never makes anything louder.
    float f[NZONES], mean = 0, raw[NZONES], mx = 0;
    for (int z = 0; z < NZONES; z++) { float m[3]; feelDir(z, m); f[z] = shSum(m, -1); mean += f[z] / NZONES; }
    for (int z = 0; z < NZONES; z++) { raw[z] = std::max(0.10f, 1.0f + 1.3f * gMagenta.feelDepth * (f[z] - mean)); mx = std::max(mx, raw[z]); }
    const bool on = gMagenta.feel && (model || fake);      // FEEL shapes the model's music only: Audio mode's sound is left as it is
    if (static int once = 0; on && fake && getenv("AVA_FEEL") && ++once == 30)
        fprintf(stderr, "[feel] turn %.0f deg depth %.2f · head %.2f heart %.2f belly %.2f butt %.2f feet %.2f\n", gMagenta.feelTurn * 57.29578f, gMagenta.feelDepth, raw[0] / mx, raw[1] / mx, raw[2] / mx, raw[3] / mx, raw[4] / mx);
    for (int z = 0; z < NZONES; z++) gFeelGain[z] += ((on ? raw[z] / mx : 1.0f) - gFeelGain[z]) * (1.0f - std::exp(-dt / 0.12f));
}
// The form of the sound as zone z of the body faces it: the same solid of spherical harmonics, seen from that
// place on it. Where it swells towards the section the surface comes forward and is lit. (Audio mode's channels.)
static void drawZoneForm(ImDrawList* dl, ImVec2 dc, int z, float level, bool on, float R0) {
    float fw[3]; feelDir(z, fw);
    const float ax[3] = {std::fabs(fw[1]) > 0.9f ? 1.0f : 0.0f, std::fabs(fw[1]) > 0.9f ? 0.0f : 1.0f, 0.0f};
    float rt[3] = {ax[1] * fw[2] - ax[2] * fw[1], ax[2] * fw[0] - ax[0] * fw[2], ax[0] * fw[1] - ax[1] * fw[0]};
    { const float n = std::sqrt(rt[0] * rt[0] + rt[1] * rt[1] + rt[2] * rt[2]); for (float& q : rt) q /= n; }
    float up[3] = {fw[1] * rt[2] - fw[2] * rt[1], fw[2] * rt[0] - fw[0] * rt[2], fw[0] * rt[1] - fw[1] * rt[0]};
    {   // the picture turns slowly, each section at its own pace, faster the louder it is
        static float sp[NZONES] = {0, 1.3f, 2.6f, 3.9f, 5.2f};
        sp[z] += std::min(0.05f, ImGui::GetIO().DeltaTime) * (0.22f + 0.05f * z + 0.9f * (on ? level : 0.0f));
        const float cs = std::cos(sp[z]), sn = std::sin(sp[z]);
        float r2[3], u2[3];
        for (int i = 0; i < 3; i++) { r2[i] = cs * rt[i] + sn * up[i]; u2[i] = -sn * rt[i] + cs * up[i]; }
        for (int i = 0; i < 3; i++) { rt[i] = r2[i]; up[i] = u2[i]; }
    }
    const int topL = (int)std::ceil(std::min((float)SHL, std::max(0.0f, gMagenta.shDeg)));
    const float R = R0 * (0.82f + 0.18f * level) * (0.8f + 0.2f * std::min(1.0f, shE[0] * 1.6f)), dimA = on ? 1.0f : 0.25f;
    enum { NA = 6, NB = 16 };
    ImVec2 pt[NA + 1][NB]; float br[NA + 1][NB];
    for (int ia = 0; ia <= NA; ia++)
        for (int ib = 0; ib < NB; ib++) {
            const float an = ia / (float)NA * 1.5707963f, bn = ib / (float)NB * 6.2831853f;
            const float ca = std::cos(an), sa = std::sin(an), cb = std::cos(bn), sb = std::sin(bn);
            const float d[3] = {ca * fw[0] + sa * (cb * rt[0] + sb * up[0]), ca * fw[1] + sa * (cb * rt[1] + sb * up[1]), ca * fw[2] + sa * (cb * rt[2] + sb * up[2])};
            float f = 0;
            for (int l = 1; l <= topL; l++) f += shSum(d, l) / (1.0f + 0.5f * l);
            const float bump = std::tanh(f * (1.4f + 1.6f * level)), r = 0.72f + (0.22f + 0.10f * level) * bump;
            pt[ia][ib] = ImVec2(dc.x + R * r * sa * cb, dc.y - R * r * sa * sb);
            br[ia][ib] = (0.12f + 0.62f * ca * ca + 0.34f * bump) * (0.6f + 0.4f * level);
        }
    const ImDrawListFlags was = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;      // no seams between the faces
    for (int ia = NA - 1; ia >= 0; ia--)                // rim first, the middle (nearest) last
        for (int ib = 0; ib < NB; ib++) {
            const int jb = (ib + 1) % NB;
            const float t = std::min(1.0f, std::max(0.08f, 0.25f * (br[ia][ib] + br[ia][jb] + br[ia + 1][ib] + br[ia + 1][jb]))) * dimA;
            dl->AddQuadFilled(pt[ia][ib], pt[ia][jb], pt[ia + 1][jb], pt[ia + 1][ib], IM_COL32((int)(34 + (120 - 34) * t), (int)(34 + (190 - 34) * t), (int)(38 + (255 - 38) * t), 255));
        }
    dl->Flags = was;
}
// The light at the centre of the octagon: a small solid of spherical harmonics in place of a ball. Silent, it turns
// slowly through a few pure harmonics; with sound, each band of the music is one degree of it (shA, shPh). The lobes
// that push outward are lit, the ones between them stay dark, and the whole lamp swells with the feet like the beads.
static void harmonicBead(ImDrawList* dl, ImVec2 c, float r0, float sig, float lvl) {
    enum { NT = 26, NP = 44, NV = (NT + 1) * NP };
    static float dir[NV][3], bas[NV][SHL + 1][SHL + 1][2]; static bool made = false;
    if (!made) {      // the harmonics on a fixed grid, worked out once: a frame is then only a weighted sum
        made = true;
        double fact[2 * SHL + 2]; fact[0] = 1; for (int i = 1; i < 2 * SHL + 2; i++) fact[i] = fact[i - 1] * i;
        for (int i = 0; i <= NT; i++) for (int j = 0; j < NP; j++) {
            const int v = i * NP + j; const float th = 3.14159265f * i / NT, ph = 6.2831853f * j / NP, x = std::cos(th), sx = std::sin(th);
            dir[v][0] = sx * std::cos(ph); dir[v][1] = x; dir[v][2] = sx * std::sin(ph);
            float pmm = 1;
            for (int m = 0; m <= SHL; m++) {
                if (m) pmm *= -(2 * m - 1) * sx;
                float p0 = pmm, p1 = x * (2 * m + 1) * pmm;
                for (int l = m; l <= SHL; l++) {
                    float pl; if (l == m) pl = p0; else if (l == m + 1) pl = p1; else { pl = ((2 * l - 1) * x * p1 - (l + m - 1) * p0) / (l - m); p0 = p1; p1 = pl; }
                    const float n = (float)(std::sqrt(fact[l - m] / fact[l + m]) * (m ? 1.41421356 : 1.0));
                    bas[v][l][m][0] = n * pl * std::cos(m * ph); bas[v][l][m][1] = n * pl * std::sin(m * ph);
                }
            }
        }
    }
    const float dt = std::min(0.05f, ImGui::GetIO().DeltaTime), on = std::min(1.0f, std::fabs(sig) * 1.3f);
    static float turn = 0.6f, rest = 0, lit = 0, w[SHL + 1][SHL + 1][2] = {{{0}}};
    turn = std::fmod(turn + dt * (0.35f + 0.9f * std::min(1.0f, lvl)), 6.2831853f); rest += dt / 9.0f; lit += (on - lit) * std::min(1.0f, dt * 14.0f);
    float loud = 0; for (int l = 1; l <= SHL; l++) loud += shE[l]; loud = std::min(1.0f, loud * 0.9f);
    float to[SHL + 1][SHL + 1][2] = {{{0}}};
    {   // at rest: one pure harmonic melting into the next
        static const int R[5][2] = {{3, 2}, {4, 4}, {5, 3}, {4, 2}, {6, 4}};
        const int i = (int)rest % 5; float u = rest - std::floor(rest); u = std::min(1.0f, std::max(0.0f, (u - 0.55f) / 0.45f)); u = u * u * (3 - 2 * u);
        to[R[i][0]][R[i][1]][0] += (1 - u) * (1 - loud); to[R[(i + 1) % 5][0]][R[(i + 1) % 5][1]][0] += u * (1 - loud);
    }
    if (loud > 0) for (int l = 1; l <= SHL; l++) for (int m = 0; m <= l; m++) { const float a = 1.6f * loud * shA[l][m]; to[l][m][0] += a * std::cos(shPh[l][m]); to[l][m][1] -= a * std::sin(shPh[l][m]); }
    for (int l = 1; l <= SHL; l++) for (int m = 0; m <= l; m++) for (int q = 0; q < 2; q++) w[l][m][q] += (to[l][m][q] - w[l][m][q]) * std::min(1.0f, dt * 9.0f);
    static float val[NV]; float big = 0.15f;
    for (int v = 0; v < NV; v++) { float f = 0; for (int l = 1; l <= SHL; l++) for (int m = 0; m <= l; m++) f += w[l][m][0] * bas[v][l][m][0] + w[l][m][1] * bas[v][l][m][1]; val[v] = f; big = std::max(big, std::fabs(f)); }
    // lamp glow, the rings that travel out with the level, the shadow it stands in: as the other beads
    const float r = r0 * (1.0f + 0.30f * lit), t = (float)ImGui::GetTime();
    shadedDisc(dl, ImVec2(c.x + r * 0.12f, c.y + r * 0.35f), r * 1.35f, ImVec2(c.x + r * 0.12f, c.y + r * 0.35f), IM_COL32(0, 0, 0, 130), IM_COL32(0, 0, 0, 0), 48);
    // the bloom: light filling the octagon it stands in, wide and faint, then closer and brighter; it breathes at rest and swells with the sound
    const float amt = std::min(1.0f, 0.42f + 0.10f * std::sin(t * 0.8f) + 0.35f * lit + 0.45f * std::min(1.0f, lvl)), wide = r0 * 4.9f;
    for (int j = 0; j < 3; j++) shadedDisc(dl, c, wide * (1.04f - 0.16f * j), c, IM_COL32(4, 4, 8, 150), IM_COL32(4, 4, 8, 0), 72);      // first a dark well, so that there is something for the light to fill
    for (int j = 0; j < 4; j++) { static const float rr[4] = {0.96f, 0.70f, 0.46f, 0.30f}, aa[4] = {0.24f, 0.32f, 0.42f, 0.55f}; shadedDisc(dl, c, wide * rr[j] * (0.86f + 0.14f * amt), c, LB(aa[j] * amt), LB(0.0f), 72); }
    if (lvl > 0.04f) for (int j = 0; j < 3; j++) { const float ph = std::fmod(t * (0.9f + 0.6f * lvl) + j / 3.0f, 1.0f); dl->AddCircle(c, r0 * (1.0f + ph * (1.1f + 1.8f * lvl)), LB((1 - ph) * (1 - ph) * 0.35f * std::min(1.0f, lvl * 1.5f)), 64, std::max(0.8f, 1.6f * (1 - ph))); }
    // the solid: turned, tilted towards you, lit from the upper left
    static float P[NV][3], Nz[NV]; static ImU32 col[NV];
    float zc[5][3], zl[5]; for (int z = 0; z < NZONES; z++) { const int row = zoneRow(z); const float* t3 = zoneTone(row); for (int q = 0; q < 3; q++) zc[row][q] = 0.18f + 0.82f * t3[q]; zl[row] = lampTest ? 0.5f + 0.4f * std::sin(row * 2.1f) : std::min(1.0f, gEngine.meter[2 + z].load()); }
    const float ct = std::cos(turn), st = std::sin(turn), cx = std::cos(0.62f), sx = std::sin(0.62f);
    for (int v = 0; v < NV; v++) {
        const float q = r * (0.30f + 0.78f * std::pow(std::fabs(val[v]) / big, 0.8f)), x = dir[v][0] * ct + dir[v][2] * st, z = -dir[v][0] * st + dir[v][2] * ct, y = dir[v][1];
        P[v][0] = q * x; P[v][1] = q * (y * cx - z * sx); P[v][2] = q * (y * sx + z * cx);
    }
    for (int i = 0; i <= NT; i++) for (int j = 0; j < NP; j++) {
        const int v = i * NP + j, a = std::min((int)NT, i + 1) * NP + j, b = std::max(0, i - 1) * NP + j, e = i * NP + (j + 1) % NP, f = i * NP + (j + NP - 1) % NP;
        const float ux = P[a][0] - P[b][0], uy = P[a][1] - P[b][1], uz = P[a][2] - P[b][2], vx = P[e][0] - P[f][0], vy = P[e][1] - P[f][1], vz = P[e][2] - P[f][2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx; float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-5f || i == 0 || i == NT) { nx = P[v][0]; ny = P[v][1]; nz = P[v][2]; len = std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-6f; }
        if (nx * P[v][0] + ny * P[v][1] + nz * P[v][2] < 0) len = -len;
        nx /= len; ny /= len; nz /= len; Nz[v] = nz;
        const float dif = std::max(0.0f, -0.48f * nx + 0.55f * ny + 0.68f * nz), hv = std::max(0.0f, -0.262f * nx + 0.300f * ny + 0.917f * nz), sp = std::pow(hv, 26.0f), rim = std::pow(1 - std::max(0.0f, nz), 3.0f);
        const float lobe = std::fabs(val[v]) / big, up = val[v] > 0 ? 1.0f : 0.80f;
        // the five colours of the canvas, head at the top of the form to feet at the bottom; a loud zone lights its own part
        const float at = std::min(3.999f, std::max(0.0f, 2.0f - 2.6f * dir[v][1])); const int za = std::min(3, (int)at); const float zf = at - za;
        const float glow = std::min(1.0f, 0.25f * lit + 1.4f * (zl[za] * (1 - zf) + zl[za + 1] * zf));
        const float g = std::min(1.0f, (0.46f + 0.95f * dif) * (0.55f + 0.45f * lobe) * up + 0.55f * glow * lobe + 0.20f * rim);
        float o[3]; for (int q = 0; q < 3; q++) { const float tone = gLampMono ? 1.0f : zc[za][q] * (1 - zf) + zc[za + 1][q] * zf; o[q] = std::min(1.0f, tone * g + 0.70f * sp + 0.18f * glow * lobe); }
        if (gLampMono) { float k = std::min(1.0f, std::max(0.0f, (0.75f * dif + 0.35f * lobe + 0.15f * glow - 0.38f) / 0.72f)); k = k * k * (3 - 2 * k); o[0] = o[1] = o[2] = std::min(1.0f, 0.03f + 0.90f * k + 0.60f * sp + 0.10f * rim); }      // black and white: the folds go to black
        col[v] = IM_COL32((int)(255 * o[0]), (int)(255 * o[1]), (int)(255 * o[2]), 255);
    }
    // far faces first
    struct Face { float z; int v[4]; }; static std::vector<Face> face; face.clear();
    for (int i = 0; i < NT; i++) for (int j = 0; j < NP; j++) { Face F; F.v[0] = i * NP + j; F.v[1] = i * NP + (j + 1) % NP; F.v[2] = F.v[1] + NP; F.v[3] = F.v[0] + NP; F.z = P[F.v[0]][2] + P[F.v[1]][2] + P[F.v[2]][2] + P[F.v[3]][2]; face.push_back(F); }
    std::sort(face.begin(), face.end(), [](const Face& a, const Face& b) { return a.z < b.z; });
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    // its volume: the same form again and again, larger and thinner, each shell brightest where it faces you and gone at its edge
    enum { SH = 18 }; static ImU32 sc[NV];
    for (int h = SH; h >= 1; h--) {
        const float u = h / (float)SH, k = 1 + 2.1f * u * (0.75f + 0.25f * amt), al = 0.175f * amt * (1 - u) * (1 - 0.4f * u); int nf = 0; for (const Face& F : face) nf += F.z > 0;
        for (int v = 0; v < NV; v++) { const float w2 = std::max(0.0f, Nz[v]); sc[v] = LB(al * w2 * w2 * (3 - 2 * w2)); }
        dl->PrimReserve(nf * 6, NV); const unsigned b0 = dl->_VtxCurrentIdx; for (int v = 0; v < NV; v++) dl->PrimWriteVtx(ImVec2(c.x + P[v][0] * k, c.y - P[v][1] * k), uv, sc[v]);
        for (const Face& F : face) if (F.z > 0) for (int q : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx((ImDrawIdx)(b0 + F.v[q]));
    }
    dl->PrimReserve((int)face.size() * 6, NV);
    const unsigned base = dl->_VtxCurrentIdx;
    for (int v = 0; v < NV; v++) dl->PrimWriteVtx(ImVec2(c.x + P[v][0], c.y - P[v][1]), uv, col[v]);
    for (const Face& F : face) for (int q : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx((ImDrawIdx)(base + F.v[q]));
    shadedDisc(dl, ImVec2(c.x - r * 0.15f, c.y - r * 0.25f), r * 1.5f, ImVec2(c.x - r * 0.15f, c.y - r * 0.25f), LB(0.16f * amt), LB(0.0f), 48);      // and a little of the light spills over the front
}
// every frame: glides, and the octagon's held pads become held notes
static std::atomic<bool> gPulling{false};
static void magentaTick(float dt) {
    // AVA_MAGENTA_TURN=<degrees a second>: instruments placed off-centre and the sound
    // space turning, for a screenshot or to see what moving styles costs while it
    // plays. Nothing of it is saved.
    static bool spaceTest = false;
    if (!spaceTest) { spaceTest = true;
        if (const char* tv = getenv("AVA_MAGENTA_TURN")) {
            static const float kAt[6][3] = {{-0.6f, 0.3f, -0.4f}, {0.7f, 0.5f, 0.2f}, {-0.2f, -0.6f, 0.5f}, {0.4f, -0.3f, -0.6f}, {0.1f, 0.8f, 0.3f}, {-0.7f, -0.1f, 0.4f}};
            gMagenta.noSave = true; gMagenta.turn = (float)atof(tv);
            for (int k = 0; k < MagentaSrc::kSlots; k++) for (int a = 0; a < 3; a++) gMagenta.slots[k].pos[a] = kAt[k][a];
            fprintf(stderr, "[magenta] sound space %s, turning %g deg/s\n", gMagenta.hasSpace() ? "on" : "MISSING", gMagenta.turn);
        }
    }
    gMagenta.tick(dt);
    shTick(dt, gMagenta.playing()); channelsTick();
    liveTick(dt);
    bandTick(dt);
    if (!gMagenta.mrt3()) spotifyLearnTick();
    // AVA_MAGENTA_AUTOPLAY=1: load and play on launch, and report for the first
    // half minute (a check that the model reaches the bed, without touching the UI)
    static const bool autoplay = getenv("AVA_MAGENTA_AUTOPLAY") != nullptr;
    if (autoplay) {
        static int stage = 0; static double t0 = 0, tLog = 0;
        const double tn = glfwGetTime();
        if (stage == 0) {
            if (getenv("AVA_CREATE_INTENT") && tn < 2.0) return; if (!gMagenta.nature.on.load()) gMagenta.power(true); stage = 1; fprintf(stderr, "[magenta] loading\n");
        }
        else if (stage == 1 && gMagenta.state() == MagentaSrc::Ready && gMagenta.enc != 1) {
            if (const char* pull = getenv("AVA_PULL")) {      // a silent test: what the speakers would get, taken at real speed and written to a file (AVA_PULL=<file.f32>, AVA_PULL_SEC)
                const float sec = getenv("AVA_PULL_SEC") ? (float)atof(getenv("AVA_PULL_SEC")) : 30.0f; gPulling.store(true); gPiecePlaying = true;
                gMagenta.noSave = true; if (const char* e = getenv("AVA_STY")) { int a, x, y; if (sscanf(e, "%d,%d,%d", &a, &x, &y) == 3) for (auto& sl : gMagenta.slots) { sl.sty[a][0] = x; sl.sty[a][1] = y; } } if (const char* e = getenv("AVA_POS")) { float q[3] = {0, 0, 0}; sscanf(e, "%f,%f,%f", q, q + 1, q + 2); for (auto& sl : gMagenta.slots) for (int a = 0; a < 3; a++) sl.pos[a] = q[a]; }      // tests: every instrument put at one place of the grid
                std::thread([pull, sec] {
                    std::vector<float> L(480), R(480), out; const auto t = std::chrono::steady_clock::now();
                    for (int i = 0; i < (int)(sec * 100); i++) { std::this_thread::sleep_until(t + std::chrono::milliseconds(10 * i)); if (!gMagenta.readCb(&gMagenta, L.data(), R.data(), 480)) { std::fill(L.begin(), L.end(), 0.0f); std::fill(R.begin(), R.end(), 0.0f); } else { float cl[480], cr[480]; gJam.process(L.data(), R.data(), 480, cl, cr); } for (int k = 0; k < 480; k++) { out.push_back(L[k]); out.push_back(R[k]); } }
                    if (FILE* f = fopen(pull, "wb")) { fwrite(out.data(), sizeof(float), out.size(), f); fclose(f); }
                    gPulling.store(false);
                }).detach();
            } else if (!gPlaying) startAudio();
            gMagenta.play(); stage = 2; t0 = tLog = tn;
        }
        if (static bool moved = false; stage == 2 && !moved && getenv("AVA_POS_AT") && tn - t0 > 11) {      // tests: eleven seconds in, one instrument is dragged across the grid ("slot,x,y,z")
            moved = true; int k = 0; float q[3] = {0, 0, 0}; sscanf(getenv("AVA_POS_AT"), "%d,%f,%f,%f", &k, q, q + 1, q + 2); for (int a = 0; a < 3; a++) gMagenta.slots[std::min(4, std::max(0, k))].pos[a] = q[a]; fprintf(stderr, "[grid] moved at %.2f\n", tn - t0);
            fprintf(stderr, "[magenta] playing\n");
        } else if (stage == 1 && gMagenta.state() == MagentaSrc::Failed) { fprintf(stderr, "[magenta] failed: %s\n", gMagenta.status().c_str()); stage = 3; }
        else if (stage == 2 && tn - tLog > 3.0) {
            tLog = tn;
            fprintf(stderr, "[magenta] t %.0f s%s · on the bed %d · level %.3f · %.1f ms per frame · behind %d · ahead %.2f s · output ch 3-7 peaks %.3f %.3f %.3f %.3f %.3f\n", tn - t0, gMagenta.listening() ? " · listening" : "",
                    (int)gOut.genLive.load(), gMagenta.peak.load(), gMagenta.frameMs, gMagenta.dropped, gMagenta.ahead,
                    gOut.chanPeak[2].load(), gOut.chanPeak[3].load(), gOut.chanPeak[4].load(), gOut.chanPeak[5].load(), gOut.chanPeak[6].load());
            fprintf(stderr, "[magenta] the model wrote %.1f dB · leveller %+.1f dB · journey x%.2f\n", gMagenta.rawDb.load(), gMagenta.gainDb.load(), gMagenta.journeyLevel.load());
            fprintf(stderr, "[magenta] out: %s · %s%s · music ch 1-2 peaks %.3f %.3f · volume %.2f\n",
                    gSelDevice >= 0 && gSelDevice < (int)gDevices.size() ? gDevices[gSelDevice].name.c_str() : "no device chosen",
                    gOut.running() ? "running" : "NOT running", gOut.lastError.empty() ? "" : (" · " + gOut.lastError).c_str(),
                    gOut.chanPeak[0].load(), gOut.chanPeak[1].load(), gMasterVol);
            // AVA_MAGENTA_AUTOPLAY=<recording id>: eight seconds in, continue from that
            // recording while it plays (the listen must not leave a hole), and report longer
            static bool listened = false;
            const char* id = getenv("AVA_MAGENTA_AUTOPLAY");
            const bool song = id && id[0] && strcmp(id, "1") != 0;
            if (song && !listened && tn - t0 > 8.0) { listened = true; gMagenta.continueFrom(id); fprintf(stderr, "[magenta] listening to %s\n", id); }
            if (tn - t0 > (song ? 90.0 : 30.0)) stage = 3;
        }
    }
    if (!gMagPendingContinue.empty() && gMagenta.state() == MagentaSrc::Ready && !gMagenta.listening()) {
        gMagenta.continueFrom(gMagPendingContinue); gMagPendingContinue.clear();
    }
    for (int z = 0; z < NZONES; z++)
        gOut.genZone[z].store(!gZoneMute[z] && (gZoneSolo < 0 || gZoneSolo == z) ? gZoneLvl[z] * gFeelGain[z] : 0.0f);
    // the piece: the playhead walks the blocks while the model plays
    if (gPiecePlaying && gMagenta.playing() && !gPiece.empty()) {
        gPieceT += dt;
        const double len = pieceLen();
        if (gPieceT >= len) { if (gPieceLoop) { gPieceT = 0; gPieceAt = -1; } else { gPieceT = len; gPiecePlaying = false; } }
        double t = 0; int at = (int)gPiece.size() - 1;
        for (int i = 0; i < (int)gPiece.size(); i++) { if (gPieceT < t + gPiece[i].sec) { at = i; break; } t += gPiece[i].sec; }
        if (at != gPieceAt && gPiecePlaying) gPieceAt = at;
    }
    // the journey's curve leans every instrument: up the curve is more intense
    gMagenta.pieceAt = (float)(gPieceT / std::max(1.0, pieceLen()));
    gMagenta.pieceFade = (float)std::min(0.08, 12.0 / std::max(60.0, pieceLen()));      // an entrance takes about twelve seconds
    gMagenta.pieceSec = std::max(60.0, pieceLen()); {      // a song in Spotify and a piece: they play together. The song has the form and the key; you say who plays on it
        static double seen = -9, keyAt = -9; const SpotifyState& sp = spotifyGet(); if (sp.running && sp.player == 1 && gTap.running()) seen = glfwGetTime(); gJamSong = gPiecePlaying && glfwGetTime() - seen < 1.5; gOut.songUnder.store(gJamSong);
        if (!gJamSong) { gMagenta.songKey = -1; if (seen > 0 && glfwGetTime() - seen < 1.5) keyAt = -9; } else if (glfwGetTime() - keyAt > 20) { keyAt = glfwGetTime(); gMagenta.songKey = gEngine.analyzer.out.keyIndex.load(); gMagenta.songMode = gEngine.analyzer.out.keyMinor.load() ? 1 : 0; }
    }
    gMagenta.looping = gPiecePlaying && !gBand.on && !gJamSong; gMagenta.looperTick(); { static const bool say = getenv("AVA_PULL"); static int was = -1; if (say && gMagenta.looping) { const Looper::At c = Looper::at(gPieceT, gMagenta.pieceSec); if (c.i != was) { was = c.i; fprintf(stderr, "[loop] %.1f %s", gPieceT, Looper::name(c.kind)); for (int k = 0; k < 5; k++) fprintf(stderr, " %.2f", gMagenta.heard(k, (float)((gPieceT + c.sec * 0.6) / gMagenta.pieceSec))); fprintf(stderr, " new=%s\n", gMagenta.newName); } } }      // it moves in chapters, unless the instruments already take turns
    gMagenta.lean[0] = (curveHeard(gMagenta.pieceAt) - 0.5f) * 0.9f;
    // and the curve is loudness too: its top is full, its very bottom is near silence
    gMagenta.journeyLevel.store(journeyGain(curveHeard(gMagenta.pieceAt)) * gBand.level * (gMagenta.looping && !gMagenta.nature.on.load() ? Looper::lift(gPieceT, gMagenta.pieceSec) : 1.0f));
    // an instrument set to TOUCH sounds while a pad of the bed or a key is held
    {
        bool held = gMagenta.heldNotes() > 0;
        for (int z = 0; z < NZONES; z++) if (gEngine.params.padGate[z].load() != 0) held = true;
        gMagenta.touch = held;
    }
    gMagenta.yaw = gMagenta.pitch = gMagenta.turn = 0;
    // history for the moving picture: the loudest moment of each 50 ms
    {
        static float acc = 0; static MagHist cur = {};
        const bool on = gMagenta.playing();
        cur.m = std::max(cur.m, on ? gMagenta.peak.load() : 0.0f);
        for (int z = 0; z < NZONES; z++) {
            const int c = gEngine.params.zoneChan[z].load();
            if (on && c >= 0 && c < OutputUnit::kMaxCh) cur.z[z] = std::max(cur.z[z], gOut.chanPeak[c].load());
        }
        acc += dt;
        if (acc >= 0.05f) { acc = 0; gMagHist[gMagHistAt] = cur; gMagHistAt = (gMagHistAt + 1) % kMagHistN; cur = MagHist(); }
    }
    const bool live = gMagenta.state() == MagentaSrc::Ready && gMagOctagon;
    static const int kDeg[NZONES] = {4, 3, 2, 1, 0};   // HEAD HEART BELLY BUTT FEET -> chord degree
    for (int z = 0; z < NZONES; z++) {
        const bool held = live && gEngine.params.padGate[z].load() != 0;
        const int want = held ? 36 + gMagKey + kMagChordNotes[gMagChord][kDeg[z]] : -1;
        if (want == gMagOctNote[z]) continue;
        if (gMagOctNote[z] >= 0) gMagenta.note(gMagOctNote[z], false);
        if (want >= 0) gMagenta.note(want, true);
        gMagOctNote[z] = want;
    }
}

static void processMidi(double now, float dt) {
#ifdef __APPLE__
    // hot-plug: cheap rescan every 2 s (same cadence as the camera picker)
    if (now - gMidiRescanT > 2.0) {
        gMidiRescanT = now;
        gMidi.rescan();
    }

    for (const MidiEvent& e : gMidi.poll()) {
        if (omMidi(e, gMode == 3 && !gMini)) continue;      // on its page the keyboard plays OmniSynth
        if (magMidi(e)) continue;      // Magenta's faders, scenes and keys come first while it is on
        if (e.type == 0x90) {
            int n = e.a;
            float vel = velCurve(e.b);
            if (n >= 36 && n <= 40) { // zone pads, bottom row
                int z = kMidiPadZone[n - 36];
                gMidiHeldNote[z] = n;
                gMidiSustained[z] = false;
                gMidiBaseVel[z] = vel;
                gMidiBaseHz[z] = gTuneHz[z];
                gTestPulse[z] = 0;
                midiStrikeZone(z, vel, gTuneHz[z]);
            } else if (n == 41) { // ALL SLAM: body triad, chokes everything sounding
                for (int z = 0; z < NZONES; z++) {
                    gMidiHeldNote[z] = -1;
                    gMidiSustained[z] = false;
                    midiStrikeZone(z, vel, gTuneHz[z]);
                    gTestPulse[z] = 0.55f;
                }
            } else if (n == 42 || n == 43) { // WAVE up / down the body
                gWaveT = 0;
                gWaveDir = (n == 42) ? 1 : -1;
                gWaveVel = vel;
            } else if (n == 44) { // STROBE — momentary while held
                gEngine.params.fxStrobe.store(1);
            } else if (n == 47) { // CHOKE — momentary while held
                gEngine.params.fxChoke.store(1);
            } else if (n >= 48 && n <= 67) { // second pad rows: 48-59 VFX, 60-67 TUNER VFX
                buildVfx();
                int vi = 0, ti = 0, target = -1;
                for (int i = 0; i < (int)gVfx.size(); i++) {
                    if (!gVfx[i].tuner) { if (n - 48 == vi) target = i; vi++; }
                    else { if (n >= 60 && n - 60 == ti) target = i; ti++; }
                }
                if (target >= 0) fireVfx(target);
            } else if (n != 45 && n != 46) {
                // chromatic fallback: any keyboard note → tuned band → zone,
                // so a piano is a body-glissando instrument (and a per-zone
                // frequency tuner) for free
                float hz = 440.0f * std::pow(2.0f, (n - 69) / 12.0f);
                hz = std::max(20.0f, std::min(120.0f, hz));
                int z = hz < 42.0f ? FEET : hz < 48.0f ? ROOT : hz < 56.0f ? BELLY
                        : hz < 70.0f ? HEART : HEAD;
                gMidiHeldNote[z] = n;
                gMidiSustained[z] = false;
                gMidiBaseVel[z] = vel;
                gMidiBaseHz[z] = hz;
                gTestPulse[z] = 0;
                midiStrikeZone(z, vel, hz);
            }
        } else if (e.type == 0x80) {
            int n = e.a;
            if (n == 44) gEngine.params.fxStrobe.store(0);
            else if (n == 47) gEngine.params.fxChoke.store(0);
            else
                for (int z = 0; z < NZONES; z++)
                    if (gMidiHeldNote[z] == n) {
                        gMidiHeldNote[z] = -1;
                        if (gMidiSustain) gMidiSustained[z] = true;
                        else if (!zoneHeldElsewhere(z)) gEngine.params.padGate[z].store(0);
                    }
        } else if (e.type == 0xB0) {
            if (gLearnSel >= 0) { // LEARN: the first knob moved binds to the armed cell
                int z = gLearnSel % NZONES, tgt = gLearnSel / NZONES;
                for (auto it = gCcMaps.begin(); it != gCcMaps.end();)
                    if ((it->cc == e.a && it->chan == e.channel) ||
                        (it->zone == z && it->target == tgt))
                        it = gCcMaps.erase(it);
                    else
                        ++it;
                gCcMaps.push_back({e.a, e.channel, z, tgt});
                gLearnSel = -1;
                gLearnArmed = false;
                saveTunerState();
                continue;
            }
            bool mapped = false;
            for (auto& m : gCcMaps)
                if (m.cc == e.a && m.chan == e.channel) {
                    mapped = true;
                    gCcFlashT[m.zone][m.target] = now;
                    if (m.target == 0) {
                        setZoneHz(m.zone, ccToHz(e.b));
                        gTunerDirtyT = now;
                    } else {
                        gZoneSlider[m.zone] = e.b / 127.0f;
                        gEngine.params.zoneLevel[m.zone].store(gZoneSlider[m.zone]);
                    }
                }
            if (mapped) continue; // a learned knob overrides the stock CC map
            if (e.a == 1) { // mod wheel → tremolo depth, rate fixed 5.5 Hz
                gEngine.params.fxTrem.store(e.b / 127.0f * 0.6f);
            } else if (e.a == 74 || e.a == 71) { // SWEEP: 74 cutoff (brightness), 71 resonance
                (e.a == 74 ? gEngine.params.sweepCutoff : gEngine.params.sweepReso).store(e.b / 127.0f);
                // turning the cutoff while the filter is off picks it up as LP
                if (e.a == 74 && gEngine.params.sweepMode.load() == 0) gEngine.params.sweepMode.store(1);
                gSweepDirty = true;
            } else if (e.a == 7) { // master trim
                gMasterVol = e.b / 127.0f;
                gEngine.params.masterVolume.store(gMasterVol);
            } else if (e.a == 64) { // sustain pedal
                gMidiSustain = e.b >= 64;
                if (!gMidiSustain)
                    for (int z = 0; z < NZONES; z++)
                        if (gMidiSustained[z]) {
                            gMidiSustained[z] = false;
                            if (!zoneHeldElsewhere(z))
                                gEngine.params.padGate[z].store(0);
                        }
            }
        } else if (e.type == 0xD0) { // aftertouch: lean in → held zones swell
            float at = e.a / 127.0f;
            for (int z = 0; z < NZONES; z++)
                if (gMidiHeldNote[z] >= 0) {
                    float v = gMidiBaseVel[z] * (1.0f + 0.6f * at);
                    gEngine.params.padVel[z].store(v);
                }
        } else if (e.type == 0xE0) { // pitch bend ±5 Hz — beating sweeps
            float bend = (((int)e.b << 7 | e.a) - 8192) / 8192.0f * 5.0f;
            for (int z = 0; z < NZONES; z++)
                if (gMidiHeldNote[z] >= 0 || gMidiSustained[z])
                    gEngine.params.padHz[z].store(
                        std::max(20.0f, gMidiBaseHz[z] + bend));
        }
    }
#endif

    advanceSequencer(now);

    // wave scheduler: 5 zone hits 60 ms apart — a pulse rolling up (or down)
    // the body in ~300 ms
    if (gWaveT >= 0.0f) {
        float prev = gWaveT;
        gWaveT += dt;
        for (int step = 0; step < NZONES; step++) {
            float fireAt = step * 0.06f;
            if (prev <= fireAt && gWaveT > fireAt) {
                int z = gWaveDir > 0 ? (NZONES - 1 - step) : step;
                midiStrikeZone(z, gWaveVel, gTuneHz[z]);
                gTestPulse[z] = 0.15f;
            }
        }
        if (gWaveT > NZONES * 0.06f + 0.2f) gWaveT = -1.0f;
    }

    // timed pulses (test buttons / slam / wave) release themselves
    for (int z = 0; z < NZONES; z++)
        if (gTestPulse[z] > 0.0f) {
            gTestPulse[z] -= dt;
            if (gTestPulse[z] <= 0.0f && !zoneHeldElsewhere(z))
                gEngine.params.padGate[z].store(0);
        }

    // debounced persistence of tuning + CC maps
    if (gTunerDirtyT > 0 && !getenv("AVA_PULL") && now - gTunerDirtyT > 1.0) {
        gTunerDirtyT = 0;
        saveTunerState();
    }
}

// ── TUNER panel ──
// drawn inline inside the ARTIFACT panel (TUNER sub-tab)
// ── the circle bed's tuner: four amp channels, four tones ──
// Each channel has its own frequency. Drag its orb along the ruler to tune it
// (the tone plays on that channel alone while you drag), press its part of the
// bed to feel it, HOLD keeps it sounding.
static float gCircTuneHz[4] = {60.0f, 45.0f, 45.0f, 60.0f};
static bool gCircTuneHold[4] = {false, false, false, false};
static bool gCircTuneLoaded = false;
static std::string appSupportFile(const char* name);
static void saveCircleTuner() {
    if (FILE* f = fopen(appSupportFile("circle_tuner.txt").c_str(), "w")) {
        fprintf(f, "%.3f %.3f %.3f %.3f\n", gCircTuneHz[0], gCircTuneHz[1], gCircTuneHz[2], gCircTuneHz[3]);
        fclose(f);
    }
}
static void drawCircleTuner(ImDrawList* dl, ImGuiIO& io, float x0, float cxm, float w) {
    auto W = [](float a) { return IM_COL32(255, 255, 255, (int)(255 * std::min(1.0f, std::max(0.0f, a)))); };
    if (!gCircTuneLoaded) {
        gCircTuneLoaded = true;
        if (FILE* f = fopen(appSupportFile("circle_tuner.txt").c_str(), "r")) {
            float h[4];
            if (fscanf(f, "%f %f %f %f", &h[0], &h[1], &h[2], &h[3]) == 4)
                for (int c = 0; c < 4; c++) gCircTuneHz[c] = std::max(kTuneMin, std::min(kTuneMax, h[c]));
            fclose(f);
        }
    }
    static const int slice0[4] = {4, 0, 1, 5};                       // a transducer on each channel
    static const char* place[4] = {"outer  ·  top + left", "inner  ·  top + left", "inner  ·  right + bottom", "outer  ·  right + bottom"};
    static int drag = -1; static float dragX0 = 0, dragHz0 = 0; static bool dragMoved = false;
    static int press = -1;                                            // a part of the bed held down
    const int nDev = gOut.running() ? gOut.activeChannels : 0;
    int devCh[4]; float lvl[4];
    for (int c = 0; c < 4; c++) {
        devCh[c] = gEngine.params.circChan[slice0[c]].load();
        if (devCh[c] >= nDev) devCh[c] = -1;
        lvl[c] = devCh[c] >= 0 ? std::min(1.0f, gOut.chanPeak[devCh[c]].load() * 1.4f) : 0.0f;
    }

    // ── the bed from above: two rings, each in two halves ──
    ImVec2 top = ImGui::GetCursorScreenPos();
    const float oR = 104.0f;
    ImVec2 oc(cxm, top.y + 14 + oR);
    const float rIn[2] = {0.20f, 0.60f}, rOut[2] = {0.52f, 0.96f};
    const float kPi = dsp::kPi;
    // half A = top + left: from the lower-left diagonal round to the upper-right one
    const float aA0 = 0.75f * kPi, aA1 = 1.75f * kPi, aB0 = -0.25f * kPi, aB1 = 0.75f * kPi, gapA = 0.035f;
    dl->AddCircle(oc, 1.10f * oR, W(0.10f), 96, 1.0f);
    for (int k = 0; k < 8; k++) {
        float a = k * kPi / 4;
        dl->AddLine(ImVec2(oc.x + 1.10f * oR * std::cos(a), oc.y + 1.10f * oR * std::sin(a)),
                    ImVec2(oc.x + 1.16f * oR * std::cos(a), oc.y + 1.16f * oR * std::sin(a)), W(0.28f), 1.0f);
    }
    // which part is under the mouse
    int hoverPart = -1;
    {
        float dx = io.MousePos.x - oc.x, dy = io.MousePos.y - oc.y, d = std::sqrt(dx * dx + dy * dy) / oR;
        int ring = (d >= rIn[0] && d <= rOut[0]) ? 0 : (d >= rIn[1] && d <= rOut[1]) ? 1 : -1;
        if (ring >= 0 && drag < 0 && ImGui::IsWindowHovered()) {
            const bool halfA = dx + dy < 0;                           // above the falling diagonal: top + left
            hoverPart = ring == 1 ? (halfA ? 0 : 3) : (halfA ? 1 : 2);
        }
    }
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    for (int c = 0; c < 4; c++) {
        const int ring = (c == 0 || c == 3) ? 1 : 0; const bool halfA = c < 2;
        const float r0 = rIn[ring] * oR, r1 = rOut[ring] * oR, rm = 0.5f * (r0 + r1);
        const float a0 = (halfA ? aA0 : aB0) + gapA / (rm / oR), a1 = (halfA ? aA1 : aB1) - gapA / (rm / oR);
        const bool hot = hoverPart == c || drag == c || press == c, held = gCircTuneHold[c];
        float al = 0.10f + 0.60f * lvl[c] + (held ? 0.22f : 0.0f) + (hot ? 0.14f : 0.0f);
        if (devCh[c] < 0) al = 0.04f;
        dl->PathArcTo(oc, rm, a0, a1, 64);
        dl->PathStroke(W(al), 0, r1 - r0);
        dl->PathArcTo(oc, r1, a0, a1, 64); dl->PathStroke(W(hot ? 0.40f : 0.08f), 0, 1.0f);
        dl->PathArcTo(oc, r0, a0, a1, 64); dl->PathStroke(W(hot ? 0.25f : 0.05f), 0, 1.0f);
        char b[4]; snprintf(b, sizeof b, "%d", c + 1);
        const float am = 0.5f * (a0 + a1);
        ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddText(ImVec2(oc.x + rm * std::cos(am) - ts.x / 2, oc.y + rm * std::sin(am) - ts.y / 2), al > 0.55f ? IM_COL32(0, 0, 0, 220) : W(0.75f), b);
    }
    if (gFontSmall) ImGui::PopFont();
    if (hoverPart >= 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (devCh[hoverPart] >= 0) ImGui::SetTooltip("Channel %d  ·  %s  ·  %.1f Hz\npress to feel it", hoverPart + 1, place[hoverPart], gCircTuneHz[hoverPart]);
        else ImGui::SetTooltip("Channel %d is not wired (Settings > CHANNELS)", hoverPart + 1);
        if (ImGui::IsMouseClicked(0)) press = hoverPart;
    }
    if (press >= 0 && !ImGui::IsMouseDown(0)) press = -1;

    // ── the ruler: one orb per channel, outer ring's on the upper line ──
    ImGui::SetCursorScreenPos(ImVec2(x0, oc.y + oR * 1.16f + 4));
    ImVec2 o = ImGui::GetCursorScreenPos();
    const float canvasH = 150.0f;
    ImGui::InvisibleButton("##circruler", ImVec2(w, canvasH));
    const bool canvasHover = ImGui::IsItemHovered();
    const float rulerW = std::min(w - 52.0f, 760.0f);
    const float rx0 = cxm - rulerW / 2, rx1 = cxm + rulerW / 2, rw = rx1 - rx0;
    const float lnRange = std::log(kTuneMax / kTuneMin);
    auto hzX = [&](float hz) { return rx0 + rw * std::log(hz / kTuneMin) / lnRange; };
    const float ry = o.y + 30.0f, orbR = 14.0f;
    dl->AddLine(ImVec2(rx0, ry), ImVec2(rx1, ry), W(0.22f), 1.0f);
    static const int ticks[] = {10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80};
    static const int labels[] = {10, 15, 20, 30, 40, 50, 60, 80};
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    for (int t : ticks) {
        bool lab = false; for (int l : labels) lab |= (l == t);
        float x = hzX((float)t);
        dl->AddLine(ImVec2(x, ry), ImVec2(x, ry + (lab ? 8.0f : 4.0f)), W(lab ? 0.5f : 0.22f), 1.0f);
        if (lab) { char b[8]; snprintf(b, sizeof b, "%d", t); ImVec2 ts = ImGui::CalcTextSize(b); dl->AddText(ImVec2(x - ts.x / 2, ry + 11), W(0.42f), b); }
    }
    ImVec2 orb[4];
    for (int c = 0; c < 4; c++) {
        const bool outer = c == 0 || c == 3;
        orb[c] = ImVec2(hzX(gCircTuneHz[c]), ry + (outer ? 52.0f : 90.0f));
    }
    // two channels of one ring on the same pitch: part them so both can be taken
    if (std::fabs(orb[0].x - orb[3].x) < 2 * orbR + 2) { float m = 0.5f * (orb[0].x + orb[3].x); orb[0].x = m - orbR - 1; orb[3].x = m + orbR + 1; }
    if (std::fabs(orb[1].x - orb[2].x) < 2 * orbR + 2) { float m = 0.5f * (orb[1].x + orb[2].x); orb[1].x = m - orbR - 1; orb[2].x = m + orbR + 1; }
    int hoverOrb = -1;
    if (canvasHover && drag < 0) {
        float best = orbR + 6.0f;
        for (int c = 0; c < 4; c++) {
            float d = std::hypot(io.MousePos.x - orb[c].x, io.MousePos.y - orb[c].y);
            if (d < best) { best = d; hoverOrb = c; }
        }
    }
    if (hoverOrb >= 0 && ImGui::IsMouseClicked(0)) { drag = hoverOrb; dragX0 = io.MousePos.x; dragHz0 = gCircTuneHz[hoverOrb]; dragMoved = false; }
    if (drag >= 0) {
        if (ImGui::IsMouseDown(0)) {
            float dx = io.MousePos.x - dragX0;
            if (std::fabs(dx) > 2.0f) dragMoved = true;
            if (dragMoved) {
                float hz = dragHz0 * std::exp(lnRange * dx * (io.KeyShift ? 0.2f : 1.0f) / rw);
                gCircTuneHz[drag] = std::max(kTuneMin, std::min(kTuneMax, hz));
            }
        } else {
            if (!dragMoved) gCircTuneHold[drag] = !gCircTuneHold[drag];   // a click, not a drag: HOLD on / off
            else saveCircleTuner();
            drag = -1;
        }
    }
    if (hoverOrb >= 0 || drag >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    for (int c = 0; c < 4; c++) {
        const bool hot = hoverOrb == c || drag == c, held = gCircTuneHold[c];
        dl->AddLine(ImVec2(orb[c].x, ry), ImVec2(orb[c].x, orb[c].y - orbR), W(hot ? 0.45f : 0.14f), 1.0f);
        if (held || drag == c) dl->AddCircleFilled(orb[c], orbR, W(0.92f), 32);
        else { dl->AddCircleFilled(orb[c], orbR, IM_COL32(16, 16, 18, 255), 32); dl->AddCircle(orb[c], orbR, W(hot ? 0.9f : 0.45f + 0.5f * lvl[c]), 32, 1.4f); }
        char b[4]; snprintf(b, sizeof b, "%d", c + 1);
        ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddText(ImVec2(orb[c].x - ts.x / 2, orb[c].y - ts.y / 2), (held || drag == c) ? IM_COL32(0, 0, 0, 230) : W(0.85f), b);
        if (hot) {
            char hzs[24]; snprintf(hzs, sizeof hzs, "%.1f Hz", gCircTuneHz[c]);
            ImVec2 hs = ImGui::CalcTextSize(hzs);
            dl->AddText(ImVec2(orb[c].x - hs.x / 2, orb[c].y + orbR + 3), W(0.8f), hzs);
        }
    }
    if (hoverOrb >= 0 && drag < 0) ImGui::SetTooltip("Channel %d  ·  %s\ndrag to tune (Shift = fine)  ·  click to hold", hoverOrb + 1, place[hoverOrb]);
    if (gFontSmall) ImGui::PopFont();

    // ── sound: a channel being dragged, pressed or held plays its own tone ──
    for (int c = 0; c < 4; c++)
        if (devCh[c] >= 0 && (drag == c || press == c || gCircTuneHold[c])) gOut.tone(devCh[c], 0.35f, gCircTuneHz[c]);

    // ── the four channels, named ──
    ImGui::SetCursorScreenPos(ImVec2(x0, o.y + canvasH + 6));
    const float colW = (w - 3 * 10.0f) / 4.0f;
    ImVec2 base = ImGui::GetCursorScreenPos();
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    for (int c = 0; c < 4; c++) {
        ImVec2 p0(base.x + c * (colW + 10.0f), base.y), p1(p0.x + colW, p0.y + 86.0f);
        dl->AddRectFilled(p0, p1, IM_COL32(8, 8, 9, 255), 10);
        dl->AddRect(p0, p1, W(gCircTuneHold[c] ? 0.35f : 0.06f), 10);
        char t[32]; snprintf(t, sizeof t, "CHANNEL %d", c + 1);
        dl->AddText(ImVec2(p0.x + 12, p0.y + 9), W(0.85f), t);
        dl->AddText(ImVec2(p0.x + 12, p0.y + 26), W(0.32f), place[c]);
        char hzs[24]; snprintf(hzs, sizeof hzs, "%.1f Hz", gCircTuneHz[c]);
        dl->AddText(ImVec2(p0.x + 12, p0.y + 46), W(0.70f), hzs);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + colW - 64, p0.y + 52));
        char id[24]; snprintf(id, sizeof id, "HOLD##ch%d", c);
        const bool on = gCircTuneHold[c];
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::Button(id, ImVec2(52, 0))) gCircTuneHold[c] = !gCircTuneHold[c];
        if (on) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(devCh[c] >= 0 ? "keep this channel's tone sounding" : "this channel is not wired (Settings > CHANNELS)");
        // live output of the channel along the card's floor
        if (lvl[c] > 0.005f) dl->AddLine(ImVec2(p0.x + 10, p1.y - 3), ImVec2(p0.x + 10 + (colW - 20) * lvl[c], p1.y - 3), W(0.75f), 2.0f);
    }
    if (gFontSmall) ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(x0, base.y + 96));
    ImGui::Dummy(ImVec2(w, 1));
}

// ── the engine modes as the bed shows them. The octagon offers four, in this
// order: SPATIAL · SYNTH · STEREO · MONO, where STEREO is engine mode 1 (each
// ring follows its own layer of the song; it was labelled SPLIT). The circle
// bed plays the music itself: MONO · STEREO · SPATIAL, and its STEREO is the
// left/right engine (mode 3), which the octagon no longer lists.
static const char* kModeLabel[5] = {"SYNTH", "STEREO", "MONO", "STEREO", "SPATIAL"};
static const int kModeOrderOct[4] = {4, 0, 1, 2};
static const int kModeOrderCirc[3] = {2, 3, 4};
// the modes on offer for the bed in use; an engine mode that is not on offer
// is moved to the nearest one that is
static int engineModesOnOffer(const int** order) {
    int em = gEngine.params.engineMode.load();
    if (gCircleBed) { if (em < 2) gEngine.params.engineMode.store(4); *order = kModeOrderCirc; return 3; }
    if (em == 3) gEngine.params.engineMode.store(1);
    *order = kModeOrderOct; return 4;
}

static int gTuneHotPrev = -1;   // last frame's hot zone (the readouts are drawn last)
static int gTuneRowHot = -1;    // the readout row under the mouse, when the readouts sit in their own card
// part 0: the whole tuner in one column. part 1: the dial, the ruler and the
// orbs. part 2: the five readouts as rows (the two side cards of the frame).
static void drawTunerBody(int part = 0) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    double now = glfwGetTime();
    bool anyDrone = false;
    for (int z = 0; z < NZONES; z++) anyDrone |= gTuneDrone[z];
    const float w = ImGui::GetContentRegionAvail().x;
    const float x0 = ImGui::GetCursorScreenPos().x;
    const float cxm = x0 + w / 2;                     // everything hangs off this centre line

    if (part == 2) {
        // ── the output, then one row a ring, head to feet: name and number, the pitch, what it feels like, the note, and Hold ──
        {
            static const char* nm[5] = {"Synth", "Stereo", "Mono", "Stereo", "Spatial"};
            static const char* tip[5] = {"AVA's own tones, from what the music is doing", "each ring follows one layer of the song", "the song's own low end, the same on every ring", "", "side from the stereo image, height from the layer: voice at the head, sub in the feet"};
            artHead("Output"); const int* order; const int n = engineModesOnOffer(&order); const ImVec2 p = ImGui::GetCursorScreenPos(); const float g = 8, cw = (w - g * (n - 1)) / n;
            for (int i = 0; i < n; i++) { char id[16]; snprintf(id, sizeof id, "##tm%d", i); const int m = order[n - 1 - i]; const float xa = std::round(p.x + i * (cw + g)), xb = std::round(p.x + i * (cw + g) + cw); if (artPill(id, nm[m], ImVec2(xa, p.y), ImVec2(xb - xa, 34), gEngine.params.engineMode.load() == m)) gEngine.params.engineMode.store(m); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip[m]); }
            ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, 34 + 10));
            {
        const int em = gEngine.params.engineMode.load();
        if (em == 1 || em == 4) { float v = gEngine.params.lift.load(); char b[12]; snprintf(b, sizeof b, "%.0f", v * 100); if (artSlide("Lift", b, &v)) gEngine.params.lift.store(v); if (ImGui::IsItemHovered()) ImGui::SetTooltip("quiet sustained instruments come up to be felt; loud passages are left alone"); }
        else if (em == 0) { const ImVec2 p = ImGui::GetCursorScreenPos(); const bool e = gEngine.params.entrainment.load() != 0; if (artPill("##ent", "Entrainment", p, ImVec2(112, 32), e)) gEngine.params.entrainment.store(e ? 0 : 1); ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, 34)); }
        else ImGui::Dummy(ImVec2(w, 34));
            }
            ImGui::Dummy(ImVec2(w, 4)); artHead("Rings", "Hold keeps a ring on its note");
        }
        const ImVec2 r0 = ImGui::GetCursorScreenPos();
        const float gap = 0, rowH = std::max(76.0f, std::min(100.0f, (ImGui::GetContentRegionAvail().y - 28) / NZONES));
        const int hotZ = gTuneDrag >= 0 ? gTuneDrag : gTuneHotPrev;
        int rowHot = -1;
        for (int i = 0; i < NZONES; i++) {
            const int z = kTuneOrder[NZONES - 1 - i];
            const ImVec2 a(r0.x, r0.y + i * (rowH + gap)), b(r0.x + w, a.y + rowH);
            if (ImGui::IsMouseHoveringRect(a, b)) rowHot = z;
            if (i) dl->AddLine(a, ImVec2(b.x, a.y), W(0.06f), 1.0f);
            const float xa = a.x, xb = a.x + 112, my = a.y + rowH / 2;
            char buf[48];
            const bool hzFlash = now - gCcFlashT[z][0] < 0.15, lvFlash = now - gCcFlashT[z][1] < 0.15;
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            snprintf(buf, sizeof(buf), "%s  %d", kArtZone[z], NZONES - i);
            dl->AddText(ImVec2(xa, my - 22), hotZ == z ? artBlue() : W(0.62f), buf);      // the ring that is lit in the picture
            if (gFontSmall) ImGui::PopFont();
            snprintf(buf, sizeof(buf), "%.2f", gTuneHz[z]);
            const ImVec2 hs = ImGui::CalcTextSize(buf);
            dl->AddText(ImVec2(xa, my - 2), W(hzFlash ? 1.0f : 0.92f), buf);
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            dl->AddText(ImVec2(xa + hs.x + 6, my + 2), W(0.35f), "Hz");
            dl->PushClipRect(ImVec2(xb, a.y), ImVec2(b.x - 86, b.y), true);
            dl->AddText(ImVec2(xb, my - 22), W(0.62f), hzFeel(gTuneHz[z]));
            hzToNoteWords(gTuneHz[z], buf, sizeof(buf));
            dl->AddText(ImVec2(xb, my - 4), W(0.45f), buf);
            int ccHz = -1, ccLv = -1;
            for (auto& m : gCcMaps)
                if (m.zone == z) (m.target == 0 ? ccHz : ccLv) = m.cc;
            if (!gLearnArmed) {
                // the controller knobs tied to this ring, in words
                float cx2 = xb;
                if (ccHz >= 0) { snprintf(buf, sizeof(buf), "pitch: knob %d", ccHz); dl->AddText(ImVec2(cx2, my + 10), W(hzFlash ? 0.95f : 0.40f), buf); cx2 += ImGui::CalcTextSize(buf).x + 12; }
                if (ccLv >= 0) { snprintf(buf, sizeof(buf), "level: knob %d", ccLv); dl->AddText(ImVec2(cx2, my + 10), W(lvFlash ? 0.95f : 0.40f), buf); }
            }
            dl->PopClipRect();
            ImGui::PushID(z);
            if (gLearnArmed) {
                // LEARN: the two cells arm a knob for this ring's pitch or level
                ImGui::SetCursorScreenPos(ImVec2(xb, my + 8));
                const bool armHz = gLearnSel == z, armLv = gLearnSel == z + NZONES;
                if (armHz) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.3f));
                if (ImGui::SmallButton("HZ")) gLearnSel = z;
                if (armHz) ImGui::PopStyleColor();
                ImGui::SameLine(0, 3);
                if (armLv) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.3f));
                if (ImGui::SmallButton("LVL")) gLearnSel = z + NZONES;
                if (armLv) ImGui::PopStyleColor();
            }
            if (gFontSmall) ImGui::PopFont();
            if (artPill("##hold", "Hold", ImVec2(b.x - 64, my - 16), ImVec2(64, 32), gTuneDrone[z])) setDrone(z, !gTuneDrone[z]);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("hold this ring on its note until you let go");
            ImGui::PopID();
        }
        gTuneRowHot = rowHot;
        ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + NZONES * (rowH + gap) + 4));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.35f), "right-click a number holds it too  ·  esc lets go of all");
        if (gFontSmall) ImGui::PopFont();
        return;
    }

    if (part == 1) {
        artHead("Tune", "drag a number along the line");
        const int em = gEngine.params.engineMode.load();
        if (em == 1 || em == 4) { float v = gEngine.params.lift.load(); char b[12]; snprintf(b, sizeof b, "%.0f", v * 100); if (artSlide("Lift", b, &v)) gEngine.params.lift.store(v); if (ImGui::IsItemHovered()) ImGui::SetTooltip("quiet sustained instruments come up to be felt; loud passages are left alone"); }
        else if (em == 0) { const ImVec2 p = ImGui::GetCursorScreenPos(); const bool e = gEngine.params.entrainment.load() != 0; if (artPill("##ent", "Entrainment", p, ImVec2(112, 32), e)) gEngine.params.entrainment.store(e ? 0 : 1); ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, 34)); }
        else ImGui::Dummy(ImVec2(w, 34));
    }
    // ── the engine, centred: SPATIAL · SYNTH · STEREO · MONO,
    //    and the one or two settings each mode has ──
    if (part != 1 || gEngine.params.engineMode.load() == 3) {
        static const char* tips[5] = {
            "SYNTH: AVA's own tones from the music's analysis, every ring a mix of one root",
            "STEREO: each ring follows one layer of the song - sub, bass line, drums, voice, air",
            "MONO: the song's own low end (18-160 Hz) to every ring, bass x2",
            "",
            "SPATIAL: side from the stereo image, height from the layer - voice up top, bass low, sub in the feet"};
        // the circle bed has two layers (inner, outer) and two halves (top + left,
        // right + bottom): what each mode means there
        static const char* tipsCirc[5] = {
            "", "",
            "MONO: the song's own low end (18-160 Hz) on all four channels",
            "STEREO: the song's left on the top + left half, its right on the right + bottom half",
            "SPATIAL: layers by depth (bass inside, voice outside) and the halves follow where the music leans in the stereo image"};
        const int* order; const int nm = engineModesOnOffer(&order);
        int em = gEngine.params.engineMode.load();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));   // the same pills as the row above the octagon
        const float padX = ImGui::GetStyle().FramePadding.x * 2, sp = ImGui::GetStyle().ItemSpacing.x;
        float total = 0;
        for (int i = 0; i < nm; i++) total += ImGui::CalcTextSize(kModeLabel[order[i]]).x + padX + (i > 0 ? sp : 0);
        ImGui::Dummy(ImVec2(0, 2));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - total) / 2));
        for (int i = 0; i < nm && part != 1; i++) {      // in the side card the row above the bed is the one row of modes
            const int m = order[i];
            if (i > 0) ImGui::SameLine();
            bool on = em == m;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button(kModeLabel[m])) gEngine.params.engineMode.store(m);
            if (on) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", gCircleBed ? tipsCirc[m] : tips[m]);
        }
        ImGui::PopStyleVar();
        ImGui::Dummy(ImVec2(0, 2));
        // the mode's own settings, centred under it
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        if (em == 3) {
            int sc = gEngine.params.stereoCenter.load();
            float tw = ImGui::CalcTextSize("centre").x + sp + ImGui::CalcTextSize("LEFT").x + ImGui::CalcTextSize("RIGHT").x + 2 * padX + sp;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - tw) / 2));
            ImGui::TextDisabled("centre"); ImGui::SameLine();
            if (sc == 0) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button("LEFT")) gEngine.params.stereoCenter.store(0);
            if (sc == 0) ImGui::PopStyleColor();
            ImGui::SameLine();
            if (sc == 1) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button("RIGHT")) gEngine.params.stereoCenter.store(1);
            if (sc == 1) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("which side of the image the centre pad follows");
        } else if (em == 1 || em == 4) {
            float lift = gEngine.params.lift.load();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - 260) / 2));
            ImGui::TextDisabled("lift"); ImGui::SameLine();
            ImGui::SetNextItemWidth(220);
            if (ImGui::SliderFloat("##lift", &lift, 0.0f, 1.0f, "%.2f")) gEngine.params.lift.store(lift);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("quiet sustained instruments come up to be felt; loud passages are left alone");
        } else if (em == 0) {
            int ent = gEngine.params.entrainment.load();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - 140) / 2));
            bool e = ent != 0;
            if (ImGui::Checkbox("entrainment", &e)) gEngine.params.entrainment.store(e ? 1 : 0);
        } else {
            ImGui::Dummy(ImVec2(0, ImGui::GetFrameHeight()));
        }
        if (gFontSmall) ImGui::PopFont();
    }

    // the circle bed has four amp channels: its own tuner, one tone per channel
    if (gCircleBed) { drawCircleTuner(dl, io, x0, cxm, w); return; }

    // ── the body, top and centre: the octagon, each ring numbered like its
    //    orb, lit as it moves, with a hairline dial of ticks around it ──
    ImVec2 top = ImGui::GetCursorScreenPos();
    const float oR = part == 1 ? std::max(90.0f, std::min((w - 4) / 2.32f, (ImGui::GetContentRegionAvail().y - 190) / 2.16f)) : 104.0f;      // as large as the card allows
    ImVec2 oc(cxm, top.y + 14 + oR);
    const int ringZone[4] = {ROOT, BELLY, HEART, HEAD};
    // each zone's outer edge, centre outwards. On the circle bed the first three
    // lie on the inner disc and the last two on the outer ring.
    static const float boundsOct[5] = {0.36f, 0.50f, 0.65f, 0.80f, 0.96f};
    static const float boundsCirc[5] = {0.22f, 0.40f, 0.565f, 0.78f, 0.96f};
    const float* bounds = gCircleBed ? boundsCirc : boundsOct;
    // which zone is "hot": hovered, dragged, or the column under the mouse
    int hotZ = gTuneDrag >= 0 ? gTuneDrag : gTuneHotPrev;
    int hotNow = -1;
    if (gCircleBed) {
        // the circle bed from above: five round bands, the inner disc (1-3) and
        // the outer ring (4-5) parted by the gap between them, and the two cuts
        // that make the quarters
        static const int zs[5] = {FEET, ROOT, BELLY, HEART, HEAD};
        static const float rin[5] = {0.0f, 0.22f, 0.40f, 0.615f, 0.78f};
        dl->AddCircle(oc, 1.10f * oR, W(0.10f), 96, 1.0f);
        for (int k = 0; k < 8; k++) {
            float a = k * dsp::kPi / 4;
            dl->AddLine(ImVec2(oc.x + 1.10f * oR * std::cos(a), oc.y + 1.10f * oR * std::sin(a)),
                        ImVec2(oc.x + 1.16f * oR * std::cos(a), oc.y + 1.16f * oR * std::sin(a)), W(0.28f), 1.0f);
        }
        for (int i = 4; i >= 0; i--) {
            int z = zs[i];
            float lvl = gEngine.meter[2 + z].load();
            float al = (i ? 0.10f : 0.25f) + (i ? 0.55f : 0.60f) * lvl + (gTuneDrone[z] ? (i ? 0.25f : 0.15f) : 0.0f) + (hotZ == z ? 0.14f : 0.0f);
            float r0 = rin[i] * oR + (i ? 0.75f : 0.0f), r1 = boundsCirc[i] * oR - 0.75f;
            if (i == 0) dl->AddCircleFilled(oc, r1, W(std::min(1.0f, al)), 64);
            else dl->AddCircle(oc, 0.5f * (r0 + r1), W(std::min(1.0f, al)), 96, r1 - r0);
            dl->AddCircle(oc, r1, W(hotZ == z ? 0.35f : 0.06f), 96, 1.0f);
        }
        for (int k = 0; k < 4; k++) {                 // the cuts: four spokes on the diagonals, clear of the centre
            float a = dsp::kPi / 4 + k * dsp::kPi / 2;
            dl->AddLine(ImVec2(oc.x + 0.235f * oR * std::cos(a), oc.y + 0.235f * oR * std::sin(a)),
                        ImVec2(oc.x + 0.975f * oR * std::cos(a), oc.y + 0.975f * oR * std::sin(a)), IM_COL32(8, 8, 9, 255), 3.0f);
        }
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        for (int i = 0; i < 5; i++) {
            int z = zs[i];
            float lvl = gEngine.meter[2 + z].load();
            int num = 0;
            for (int j = 0; j < NZONES; j++) if (kTuneOrder[j] == z) num = j + 1;
            char b[4]; snprintf(b, sizeof b, "%d", num);
            ImVec2 ts = ImGui::CalcTextSize(b);
            float rmid = i ? 0.5f * (rin[i] + boundsCirc[i]) : 0.0f;
            dl->AddText(ImVec2(oc.x - ts.x / 2, oc.y - rmid * oR - ts.y / 2), (i == 0 || lvl > 0.4f) ? IM_COL32(0, 0, 0, 220) : W(0.7f), b);
        }
        if (gFontSmall) ImGui::PopFont();
    } else {
        auto vert = [&](float r, int k) {
            float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4;
            return ImVec2(oc.x + r * oR * std::cos(a), oc.y + r * oR * std::sin(a));
        };
        // dial: a faint outer octagon and 8 ticks at its vertices
        {
            ImVec2 hair[8];
            for (int k = 0; k < 8; k++) hair[k] = vert(1.10f, k);
            dl->AddPolyline(hair, 8, W(0.10f), ImDrawFlags_Closed, 1.0f);
            for (int k = 0; k < 8; k++) {
                ImVec2 a = vert(1.10f, k), b = vert(1.16f, k);
                dl->AddLine(a, b, W(0.28f), 1.0f);
            }
        }
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        for (int ring = 3; ring >= 0; ring--) {
            int z = ringZone[ring];
            float lvl = gEngine.meter[2 + z].load();
            ImVec2 outer[8], inner[8];
            for (int k = 0; k < 8; k++) { outer[k] = vert(bounds[ring + 1], k); inner[k] = vert(bounds[ring], k); }
            dl->AddConvexPolyFilled(outer, 8, W(0.10f + 0.55f * lvl + (gTuneDrone[z] ? 0.25f : 0.0f) + (hotZ == z ? 0.14f : 0.0f)));
            dl->AddConvexPolyFilled(inner, 8, IM_COL32(16, 16, 18, 255));
            dl->AddPolyline(outer, 8, W(hotZ == z ? 0.35f : 0.06f), ImDrawFlags_Closed, 1.0f);
            int num = 0;
            for (int i = 0; i < NZONES; i++) if (kTuneOrder[i] == z) num = i + 1;
            char b[4]; snprintf(b, sizeof b, "%d", num);
            float rmid = (bounds[ring] + bounds[ring + 1]) / 2;
            ImVec2 np(oc.x, oc.y - rmid * oR);
            ImVec2 ts = ImGui::CalcTextSize(b);
            dl->AddText(ImVec2(np.x - ts.x / 2, np.y - ts.y / 2), lvl > 0.4f ? IM_COL32(0, 0, 0, 220) : W(0.7f), b);
        }
        {
            float lvl = gEngine.meter[2 + FEET].load();
            ImVec2 pts[8];
            for (int k = 0; k < 8; k++) pts[k] = vert(bounds[0], k);
            dl->AddConvexPolyFilled(pts, 8, W(0.25f + 0.6f * lvl + (gTuneDrone[FEET] ? 0.15f : 0.0f) + (hotZ == FEET ? 0.14f : 0.0f)));
            ImVec2 ts = ImGui::CalcTextSize("1");
            dl->AddText(ImVec2(oc.x - ts.x / 2, oc.y - ts.y / 2), lvl > 0.35f ? IM_COL32(0, 0, 0, 220) : W(0.85f), "1");
        }
        if (gFontSmall) ImGui::PopFont();
    }

    // ── ruler canvas under the body ──
    ImGui::SetCursorScreenPos(ImVec2(x0, oc.y + oR * 1.16f + 4));
    ImVec2 o = ImGui::GetCursorScreenPos();
    const float canvasH = 150.0f;
    ImGui::InvisibleButton("##ruler", ImVec2(w, canvasH));
    bool canvasHover = ImGui::IsItemHovered();
    const float rulerW = std::min(w - 52.0f, 760.0f);
    float rx0 = cxm - rulerW / 2, rx1 = cxm + rulerW / 2, rw = rx1 - rx0;
    const float lnRange = std::log(kTuneMax / kTuneMin);
    auto hzX = [&](float hz) { return rx0 + rw * std::log(hz / kTuneMin) / lnRange; };
    auto xHz = [&](float x) { return kTuneMin * std::exp(lnRange * (x - rx0) / rw); };
    float ry = o.y + 46.0f;   // ruler line
    float oy = ry + 56.0f;    // orb centre line
    const float orbR = 15.0f;

    // live energy: a bump at each zone's frequency, height = its meter
    {
        const int P = 140;
        ImVec2 pts[P];
        for (int i = 0; i < P; i++) {
            float x = rx0 + rw * i / (P - 1);
            float e = 0;
            for (int z = 0; z < NZONES; z++) {
                float d = (x - hzX(gTuneHz[z])) / 15.0f;
                e += gEngine.meter[2 + z].load() * std::exp(-d * d);
            }
            pts[i] = ImVec2(x, ry - 7.0f - 40.0f * std::min(1.0f, e));
        }
        dl->AddPolyline(pts, P, W(0.32f), 0, 1.2f);
    }

    // ruler + ticks (log scale, labels on the round numbers)
    dl->AddLine(ImVec2(rx0, ry), ImVec2(rx1, ry), W(0.22f), 1.0f);
    static const int ticks[] = {10, 12, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80};
    static const int labels[] = {10, 15, 20, 30, 40, 50, 60, 80};
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    for (int t : ticks) {
        bool lab = false;
        for (int l : labels) lab |= (l == t);
        float x = hzX((float)t);
        dl->AddLine(ImVec2(x, ry), ImVec2(x, ry + (lab ? 8.0f : 4.0f)), W(lab ? 0.5f : 0.22f), 1.0f);
        if (lab) {
            char b[8];
            snprintf(b, sizeof(b), "%d", t);
            ImVec2 ts = ImGui::CalcTextSize(b);
            dl->AddText(ImVec2(x - ts.x / 2, ry + 11), W(0.42f), b);
        }
    }
    if (gFontSmall) ImGui::PopFont();

    // hover: nearest orb within reach (only while nothing else is being dragged)
    int hoverZ = -1;
    if (canvasHover && gTuneDrag < 0) {
        float best = 20.0f;
        for (int z = 0; z < NZONES; z++) {
            float dx = io.MousePos.x - hzX(gTuneHz[z]), dy = io.MousePos.y - oy;
            float d = std::sqrt(dx * dx + dy * dy);
            if (d < best) { best = d; hoverZ = z; }
        }
    }
    if (hoverZ >= 0) { hotZ = hoverZ; hotNow = hoverZ; }
    if (gTuneDrag >= 0) hotNow = gTuneDrag;
    if (hoverZ >= 0 || gTuneDrag >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (hoverZ >= 0 && ImGui::IsMouseClicked(0)) {
        gTuneDrag = hoverZ;
        gTuneDragHz0 = gTuneHz[hoverZ];
        gTuneDragX0 = io.MousePos.x;
        gTuneDragShift = io.KeyShift;
        if (gLearnArmed) gLearnSel = hoverZ;
        if (!gTuneDrone[hoverZ]) { // audition while held
            gTuneAudition = true;
            armZoneVoice(hoverZ, PAD_PURE);
            gEngine.params.padHz[hoverZ].store(gTuneHz[hoverZ]);
            gEngine.params.padVel[hoverZ].store(0.9f);
            gEngine.params.padGate[hoverZ].store(1);
        }
    }
    if (hoverZ >= 0 && ImGui::IsMouseClicked(1)) setDrone(hoverZ, !gTuneDrone[hoverZ]);
    if (gTuneDrag >= 0) {
        if (ImGui::IsMouseDown(0)) {
            if (io.KeyShift != gTuneDragShift) { // re-anchor when shift toggles mid-drag
                gTuneDragShift = io.KeyShift;
                gTuneDragHz0 = gTuneHz[gTuneDrag];
                gTuneDragX0 = io.MousePos.x;
            }
            float hz = io.KeyShift
                ? gTuneDragHz0 * std::exp(lnRange * (io.MousePos.x - gTuneDragX0) / rw * 0.08f)
                : xHz(io.MousePos.x);
            setZoneHz(gTuneDrag, hz);
        } else {
            int z = gTuneDrag;
            gTuneDrag = -1;
            if (gTuneAudition && !zoneHeldElsewhere(z)) gEngine.params.padGate[z].store(0);
            gTuneAudition = false;
            gTunerDirtyT = now;
        }
    }

    // beat readouts between frequency-neighbours: the throb rate you feel
    // where two zones overlap on the body
    {
        int ord[NZONES];
        for (int i = 0; i < NZONES; i++) ord[i] = i;
        std::sort(ord, ord + NZONES, [](int a, int b) { return gTuneHz[a] < gTuneHz[b]; });
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        for (int i = 0; i + 1 < NZONES; i++) {
            float a = gTuneHz[ord[i]], b = gTuneHz[ord[i + 1]];
            float d = b - a;
            if (d < 0.05f || d > 24.0f) continue;
            char t[16];
            snprintf(t, sizeof(t), "%.1f", d);
            ImVec2 ts = ImGui::CalcTextSize(t);
            float mx = (hzX(a) + hzX(b)) / 2;
            dl->AddText(ImVec2(mx - ts.x / 2, oy + orbR + 10), W(0.45f), t);
        }
        if (gFontSmall) ImGui::PopFont();
    }

    // strings: each orb is tied to its ring on the body above, so pitch,
    // ring and readout read as one instrument
    const float tableW = std::min(w, 5 * 150.0f), colW = tableW / NZONES;
    ImVec2 t0(cxm - tableW / 2, o.y + canvasH + 4);
    for (int i = 0; i < NZONES; i++) {
        int z = kTuneOrder[i];
        float x = hzX(gTuneHz[z]);
        float lvl = gEngine.meter[2 + z].load();
        bool hot = hotZ == z || gTuneDrone[z];
        // where the string leaves the body: on this ring's outer edge, on the
        // side facing the orb (the centre pad hangs from its own bottom edge)
        float rb = z == FEET ? bounds[0] : bounds[1 + (z == ROOT ? 0 : z == BELLY ? 1 : z == HEART ? 2 : 3)];
        ImVec2 dir(x - oc.x, oy - oc.y);
        float dn = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        dir.x /= dn; dir.y /= dn;
        // octagon edge distance along dir (flat sides), not a circle
        float ang = std::atan2(dir.y, dir.x) + dsp::kPi / 2 - dsp::kPi / 8;
        ang -= std::floor(ang / (dsp::kPi / 4)) * (dsp::kPi / 4);
        float edge = gCircleBed ? rb * oR : rb * oR * std::cos(dsp::kPi / 8) / std::cos(ang - dsp::kPi / 8);
        ImVec2 a(oc.x + dir.x * edge, oc.y + dir.y * edge);
        ImVec2 b(x, oy - orbR - 2);
        ImVec2 c1(a.x, a.y + (b.y - a.y) * 0.45f), c2(b.x, b.y - (b.y - a.y) * 0.45f);
        float al = hot ? 0.55f : 0.10f + 0.35f * lvl;
        dl->AddBezierCubic(a, c1, c2, b, W(al), hot ? 1.4f : 1.0f);
        // and down to its readout column
        if (part != 1) {
            float cx = t0.x + colW * i + colW / 2;
            ImVec2 d(x, oy + orbR + 2), e(cx, t0.y + 2);
            ImVec2 d1(d.x, d.y + (e.y - d.y) * 0.5f), d2(e.x, e.y - (e.y - d.y) * 0.5f);
            dl->AddBezierCubic(d, d1, d2, e, W(hot ? 0.45f : 0.10f), hot ? 1.4f : 1.0f);
        }
    }

    // orbs on stems, FEET drawn first (1) … HEAD last (5)
    for (int i = 0; i < NZONES; i++) {
        int z = kTuneOrder[i];
        float x = hzX(gTuneHz[z]);
        float lvl = gEngine.meter[2 + z].load();
        bool drone = gTuneDrone[z], hov = hotZ == z;
        dl->AddLine(ImVec2(x, ry), ImVec2(x, oy - orbR), W(0.22f + 0.5f * lvl), 1.0f);
        if (lvl > 0.04f) dl->AddCircleFilled(ImVec2(x, oy), orbR + 4 + 10 * lvl, W(0.16f * lvl));
        float a = drone ? 0.95f : 0.30f + 0.55f * lvl;
        if (hov) a = std::min(1.0f, a + 0.18f);
        dl->AddCircleFilled(ImVec2(x, oy), orbR, W(a));
        if (drone) dl->AddCircle(ImVec2(x, oy), orbR + 4.0f, W(0.85f), 0, 1.6f);
        if (gLearnSel >= 0 && gLearnSel % NZONES == z) {
            float pulse = 0.5f + 0.5f * std::sin((float)now * 6.0f);
            dl->AddCircle(ImVec2(x, oy), orbR + 8.0f, W(0.25f + 0.5f * pulse), 0, 2.0f);
        }
        char num[4];
        snprintf(num, sizeof(num), "%d", i + 1);
        ImVec2 ts = ImGui::CalcTextSize(num);
        dl->AddText(ImVec2(x - ts.x / 2, oy - ts.y / 2),
                    a > 0.55f ? IM_COL32(0, 0, 0, 225) : W(0.92f), num);
    }

    if (part == 1) {
        // the readouts are in the other card: its hovered row lights this ring
        gTuneHotPrev = hotNow >= 0 ? hotNow : gTuneRowHot;
        ImGui::SetCursorScreenPos(ImVec2(x0, o.y + canvasH)); ImGui::Dummy(ImVec2(0, 4));
        return;
    }
    // ── readouts, centred: five columns, each centred on its own axis ──
    const float tableH = 138.0f;
    t0.y += 8;
    auto centred = [&](const char* s, float cx, float y, ImU32 col) {
        ImVec2 ts = ImGui::CalcTextSize(s);
        dl->AddText(ImVec2(cx - ts.x / 2, y), col, s);
        return ts;
    };
    for (int i = 0; i < NZONES; i++) {
        int z = kTuneOrder[i];
        float cl = t0.x + colW * i, cx = cl + colW / 2;
        bool colHot = ImGui::IsMouseHoveringRect(ImVec2(cl, t0.y), ImVec2(cl + colW, t0.y + tableH));
        if (colHot && hotNow < 0) hotNow = z;                      // lights ring + strings next frame
        // each readout is its own rounded card
        dl->AddRectFilled(ImVec2(cl + 3, t0.y - 8), ImVec2(cl + colW - 3, t0.y + tableH - 2), W(hotZ == z ? 0.06f : 0.035f), 12);
        char buf[48];
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        snprintf(buf, sizeof(buf), "%d  %s", i + 1, kZoneNames[z]);
        centred(buf, cx, t0.y, W(0.38f));
        if (gFontSmall) ImGui::PopFont();
        bool hzFlash = now - gCcFlashT[z][0] < 0.15;
        snprintf(buf, sizeof(buf), "%.2f", gTuneHz[z]);
        ImVec2 hs = ImGui::CalcTextSize(buf);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 us = ImGui::CalcTextSize("Hz");
        if (gFontSmall) ImGui::PopFont();
        float hx = cx - (hs.x + 6 + us.x) / 2;
        dl->AddText(ImVec2(hx, t0.y + 16), W(hzFlash ? 1.0f : 0.92f), buf);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(hx + hs.x + 6, t0.y + 20), W(0.35f), "Hz");
        // in words: what it feels like, then the note said simply
        centred(hzFeel(gTuneHz[z]), cx, t0.y + 38, W(0.62f));
        hzToNoteWords(gTuneHz[z], buf, sizeof(buf));
        centred(buf, cx, t0.y + 54, W(0.32f));
        if (gFontSmall) ImGui::PopFont();

        // DRONE toggle, centred
        ImGui::PushID(z);
        const float padX = ImGui::GetStyle().FramePadding.x * 2;
        float bw = ImGui::CalcTextSize("DRONE").x + padX;
        ImGui::SetCursorScreenPos(ImVec2(cx - bw / 2, t0.y + 74));
        bool litD = gTuneDrone[z];
        if (litD) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::Button("DRONE")) setDrone(z, !gTuneDrone[z]);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("hold this ring on its note until you let go");
        if (litD) ImGui::PopStyleColor();

        // CC cells under it: in LEARN mode they arm, otherwise they show the binding
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        int ccHz = -1, ccLv = -1;
        for (auto& m : gCcMaps)
            if (m.zone == z) (m.target == 0 ? ccHz : ccLv) = m.cc;
        if (gLearnArmed) {
            float bw2 = ImGui::CalcTextSize("HZ").x + ImGui::CalcTextSize("LVL").x + 2 * padX + 3;
            ImGui::SetCursorScreenPos(ImVec2(cx - bw2 / 2, t0.y + 104));
            bool armHz = gLearnSel == z, armLv = gLearnSel == z + NZONES;
            if (armHz) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.3f));
            if (ImGui::SmallButton("HZ")) gLearnSel = z;
            if (armHz) ImGui::PopStyleColor();
            ImGui::SameLine(0, 3);
            if (armLv) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.3f));
            if (ImGui::SmallButton("LVL")) gLearnSel = z + NZONES;
            if (armLv) ImGui::PopStyleColor();
        } else {
            bool lvFlash = now - gCcFlashT[z][1] < 0.15;
            // the controller knobs tied to this ring, in words
            if (ccHz >= 0) { snprintf(buf, sizeof(buf), "pitch: knob %d", ccHz); centred(buf, cx, t0.y + 108, W(hzFlash ? 0.95f : 0.40f)); }
            if (ccLv >= 0) { snprintf(buf, sizeof(buf), "level: knob %d", ccLv); centred(buf, cx, t0.y + 121, W(lvFlash ? 0.95f : 0.40f)); }
        }
        if (gFontSmall) ImGui::PopFont();
        ImGui::PopID();
    }
    gTuneHotPrev = hotNow;
    ImGui::SetCursorScreenPos(ImVec2(x0, t0.y + tableH + 6));

    if (gFontSmall) ImGui::PushFont(gFontSmall);
    centred("drag an orb to tune  ·  right-click holds it  ·  esc lets go", cxm, ImGui::GetCursorScreenPos().y, W(0.35f));
    if (gFontSmall) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 16));
}

// drawn inline inside the ARTIFACT panel (MIDI sub-tab): controller in, octagon out
static void drawMidiBody() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    double now = glfwGetTime();
    float w = ImGui::GetContentRegionAvail().x;
    auto light = [&](ImU32 col) {
        ImVec2 cp = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(cp.x + 5, cp.y + 10), 4.0f, col);
        ImGui::Dummy(ImVec2(14, 0));
        ImGui::SameLine();
    };
    // ── IN: the controller ──
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    ImGui::TextDisabled("IN");
    if (gFontSmall) ImGui::PopFont();
#ifdef __APPLE__
    {
        bool en = gMidi.enabled();
        bool conn = gMidi.connected();
        bool flash = now - gMidiActFlashT < 0.12;
        light(flash && en ? IM_COL32(255, 255, 255, 255) : conn ? IM_COL32(80, 220, 120, 200) : W(0.15f));
        ImGui::PushID("midiin");
        if (en) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::SmallButton(en ? "ON" : "OFF")) {
            if (en) midiReleaseAll();
            gMidi.setEnabled(!en);
            saveMidiPrefs();
        }
        if (en) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("OFF = AVA ignores every MIDI controller\n(leave them to Ableton)");
        ImGui::SameLine(0, 14);
        if (!en) ImGui::TextDisabled("MIDI in off");
        else if (conn) ImGui::Text("%s", gMidi.deviceName().c_str());
        else ImGui::TextDisabled("no controller");
        // every device on the system, each with its own switch
        auto srcs = gMidi.sources();
        if (en && !srcs.empty()) {
            ImGui::Dummy(ImVec2(0, 2));
            for (int i = 0; i < (int)srcs.size(); i++) {
                ImGui::PushID(i);
                bool on = srcs[i].on;
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.18f));
                if (ImGui::SmallButton(on ? "ON " : "OFF")) {
                    gMidi.setBlocked(srcs[i].name, on);
                    if (on) midiReleaseAll();
                    saveMidiPrefs();
                }
                if (on) ImGui::PopStyleColor();
                ImGui::SameLine(0, 10);
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                if (on) ImGui::Text("%s", srcs[i].name.c_str());
                else ImGui::TextDisabled("%s", srcs[i].name.c_str());
                if (gFontSmall) ImGui::PopFont();
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
#else
    ImGui::TextDisabled("macOS only in this build");
#endif
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    ImGui::TextDisabled("pads 36-40 play the rings  ·  48-59 VFX  ·  60-67 tuner VFX");
    if (gFontSmall) ImGui::PopFont();
    if (!gCcMaps.empty()) {
        ImGui::Dummy(ImVec2(0, 2));
        for (auto& m : gCcMaps) {
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            ImGui::TextDisabled("CC %d  ->  %s %s", m.cc, kZoneNames[m.zone], m.target == 0 ? "Hz" : "level");
            if (gFontSmall) ImGui::PopFont();
        }
        if (ImGui::SmallButton("CLEAR MAPS")) { gCcMaps.clear(); saveTunerState(); }
    }

    // ── OUT: the octagon as a controller ──
    ImGui::Dummy(ImVec2(0, 16));
    {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(sp.x, sp.y), ImVec2(sp.x + w, sp.y), W(0.08f), 1.0f);
    }
    ImGui::Dummy(ImVec2(0, 10));
#ifdef __APPLE__
    bool portOk = gMidiOut.running();
#else
    bool portOk = false;
#endif
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    ImGui::TextDisabled("OUT   ·   \"AVA OS Octagon\"%s", portOk ? "" : gOutOn ? "   ·   port unavailable" : "   ·   off");
    if (gFontSmall) ImGui::PopFont();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("rings = octaves, slices = scale steps, rim = velocity, angle = bend, hold = pressure\nzone sliders CC 20-24 · orbs CC 40-44 · Intensity..Void CC 30-38 · master CC 7");
    ImGui::PushID("midiout");
    {
        bool oflash = now - gOutFlashT < 0.12;
        light(oflash ? IM_COL32(255, 255, 255, 255) : (gOutOn && portOk ? IM_COL32(80, 220, 120, 200) : W(0.15f)));
    }
    bool litO = gOutOn;
    if (litO) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
    if (ImGui::SmallButton(gOutOn ? "ON" : "OFF")) {
#ifdef __APPLE__
        setMidiOut(!gOutOn);
        saveMidiPrefs();
#else
        gOutOn = !gOutOn;
#endif
    }
    if (litO) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("OFF removes the \"AVA OS Octagon\" port, so Ableton never sees it");
    ImGui::SameLine(0, 14);
    if (ImGui::SmallButton("-")) { outNoteOff(); gOutRoot = std::max(12, gOutRoot - 1); }
    ImGui::SameLine(0, 4);
    ImGui::Text("root %s%d", kKeyNames[gOutRoot % 12], gOutRoot / 12 - 1);
    ImGui::SameLine(0, 4);
    if (ImGui::SmallButton("+")) { outNoteOff(); gOutRoot = std::min(72, gOutRoot + 1); }
    ImGui::SameLine(0, 14);
    if (ImGui::SmallButton(gOutMinor ? "MINOR" : "MAJOR")) { outNoteOff(); gOutMinor = !gOutMinor; }
    ImGui::SameLine(0, 14);
    if (ImGui::SmallButton(gOutZoneCh ? "ZONE CHANNELS" : "CHANNEL 1")) { outNoteOff(); gOutZoneCh = !gOutZoneCh; }
    ImGui::PopID();
    if (gOutLast[0]) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%s", gOutLast);
        if (gFontSmall) ImGui::PopFont();
    }
}

// VISUAL panel: shader library, its parameters, and the projector output
// ── secondary selector, centred: plain words with an underline, the same
// rhythm under every mode (Audio presets, Visual, Artifact) ──
static void subNav(const char* const* names, int n, int* sel, float w) {
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    ImVec2 s0 = ImGui::GetCursorScreenPos();
    const float gap = 26, sh = 22;
    float total = 0;
    for (int t = 0; t < n; t++) total += ImGui::CalcTextSize(names[t]).x + (t ? gap : 0);
    float x = s0.x + (w - total) / 2;
    for (int t = 0; t < n; t++) {
        ImVec2 ts = ImGui::CalcTextSize(names[t]);
        ImVec2 b0(x, s0.y), b1(x + ts.x, s0.y + sh);
        ImGui::SetCursorScreenPos(b0);
        char id[24]; snprintf(id, sizeof(id), "##sub%s", names[t]);
        if (ImGui::InvisibleButton(id, ImVec2(ts.x, sh))) *sel = t;
        bool active = t == *sel;
        cdl->AddText(b0, W(active ? 0.95f : (ImGui::IsItemHovered() ? 0.7f : 0.38f)), names[t]);
        if (active) cdl->AddLine(ImVec2(b0.x, b1.y + 2), ImVec2(b1.x, b1.y + 2), W(0.9f), 1.5f);
        x += ts.x + gap;
    }
    ImGui::SetCursorScreenPos(ImVec2(s0.x, s0.y + sh + 18));
}

// The circle bed's visual: the shader seen through a round glass lens. The
// picture is masked to a disc and bulged like a fisheye (the middle magnified,
// the edge squeezed and falling into shadow), inside a glass rim.
static ImVec2 gLensC(0, 0); static float gLensR = 0;   // where the lens was last drawn, for the pointer
static void drawShaderLens(ImDrawList* dl, ImVec2 c, float R, GLuint tex) {
    const float Rl = R * 0.985f;
    gLensC = c; gLensR = Rl;
    const float aspect = gShaders.renderH > 0 ? (float)gShaders.renderH / (float)gShaders.renderW : 0.5625f;
    const int NR = 24, NS = 96;
    auto sstep = [](float e0, float e1, float x) { float t = std::min(1.0f, std::max(0.0f, (x - e0) / (e1 - e0))); return t * t * (3.0f - 2.0f * t); };
    if (!tex) dl->AddCircleFilled(c, Rl, IM_COL32(5, 6, 8, 255), 128);     // no picture yet: empty glass
    if (tex) {
    dl->PushTextureID((ImTextureID)(intptr_t)tex);
    dl->PrimReserve(NR * NS * 6, (NR + 1) * (NS + 1));
    unsigned base = dl->_VtxCurrentIdx;
    for (int i = 0; i <= NR; i++) {
        float rn = (float)i / NR;
        // fisheye: where on the picture this ring of the lens looks
        float ru = 0.18f * rn + 0.82f * std::asin(rn) / 1.5707963f;
        // the glass darkens toward its rim
        int g = (int)(255 * (1.0f - 0.82f * sstep(0.74f, 1.0f, rn)));
        for (int j = 0; j <= NS; j++) {
            float a = j * 6.2831853f / NS, ca = std::cos(a), sa = std::sin(a);
            dl->PrimWriteVtx(ImVec2(c.x + Rl * rn * ca, c.y + Rl * rn * sa),
                             ImVec2(0.5f + 0.5f * ru * ca * aspect, 0.5f - 0.5f * ru * sa), IM_COL32(g, g, g, 255));
        }
    }
    for (int i = 0; i < NR; i++)
        for (int j = 0; j < NS; j++) {
            unsigned p = base + i * (NS + 1) + j;
            dl->PrimWriteIdx((ImDrawIdx)p); dl->PrimWriteIdx((ImDrawIdx)(p + NS + 1)); dl->PrimWriteIdx((ImDrawIdx)(p + NS + 2));
            dl->PrimWriteIdx((ImDrawIdx)p); dl->PrimWriteIdx((ImDrawIdx)(p + NS + 2)); dl->PrimWriteIdx((ImDrawIdx)(p + 1));
        }
    dl->PopTextureID();
    }
    // the frame: a clear glass bubble. A fine bright rim with a second line
    // just inside it, and the room reflected in the glass as two soft
    // crescents, a broad one down the left and a fainter one low on the right.
    ImVec2 wuv = dl->_Data->TexUvWhitePixel;
    auto crescent = [&](float ctr, float hw, float rMid, float rHalf, float peak) {
        const int NA = 48, NV = 8;
        dl->PrimReserve(NA * NV * 6, (NA + 1) * (NV + 1));
        unsigned b0 = dl->_VtxCurrentIdx;
        for (int i = 0; i <= NA; i++) {
            float u = (float)i / NA, su = std::sin(3.14159265f * u), ang = ctr + (u * 2 - 1) * hw;
            for (int j = 0; j <= NV; j++) {
                float v = (float)j / NV;
                float r = rMid + (v * 2 - 1) * rHalf * std::sqrt(su);          // tapers to a point at each end
                // soft on the inside, crisp on the outside, like a reflection on a curve
                float prof = v < 0.82f ? (v / 0.82f) * (v / 0.82f) : (1.0f - v) / 0.18f;
                dl->PrimWriteVtx(ImVec2(c.x + r * std::cos(ang), c.y + r * std::sin(ang)), wuv,
                                 IM_COL32(255, 255, 255, (int)(peak * std::pow(su, 1.3f) * prof)));
            }
        }
        for (int i = 0; i < NA; i++)
            for (int j = 0; j < NV; j++) {
                unsigned q = b0 + i * (NV + 1) + j;
                dl->PrimWriteIdx((ImDrawIdx)q); dl->PrimWriteIdx((ImDrawIdx)(q + NV + 1)); dl->PrimWriteIdx((ImDrawIdx)(q + NV + 2));
                dl->PrimWriteIdx((ImDrawIdx)q); dl->PrimWriteIdx((ImDrawIdx)(q + NV + 2)); dl->PrimWriteIdx((ImDrawIdx)(q + 1));
            }
    };
    crescent(3.30f, 1.25f, Rl * 0.800f, Rl * 0.125f, 120.0f);     // left, broad
    crescent(0.42f, 0.95f, Rl * 0.790f, Rl * 0.095f, 62.0f);      // lower right, fainter
    crescent(4.45f, 0.55f, Rl * 0.900f, Rl * 0.030f, 70.0f);      // a thin streak up top
    dl->AddCircle(c, Rl, IM_COL32(0, 0, 0, 200), 128, std::max(3.0f, R * 0.014f));
    auto ring = [&](float rad, float thick, int mode) {     // 0 lit rim · 1 colour fringe · 2 inner line
        int v0 = dl->VtxBuffer.Size;
        dl->AddCircle(c, rad, IM_COL32(255, 255, 255, 255), 128, thick);
        float t = (float)ImGui::GetTime();
        for (int i = v0; i < dl->VtxBuffer.Size; i++) {
            ImDrawVert& v = dl->VtxBuffer[i];
            float dx = v.pos.x - c.x, dy = v.pos.y - c.y, d = std::sqrt(dx * dx + dy * dy) + 1e-4f;
            float lit = 0.5f + 0.5f * (-0.6f * dx - 0.8f * dy) / d;
            float far4 = (1.0f - lit) * (1.0f - lit); far4 *= far4;
            float k = mode == 0 ? 0.42f + 0.58f * lit * lit + 0.40f * far4
                    : mode == 1 ? 0.22f * (0.35f + 0.65f * lit)
                                : 0.10f + 0.26f * lit;
            unsigned al = (unsigned)((v.col >> IM_COL32_A_SHIFT) * std::min(1.0f, k));
            if (mode == 1) {
                float h = std::atan2(dy, dx) * 0.3183f + t * 0.02f; h -= std::floor(h);
                float r = std::min(1.0f, std::max(0.0f, std::fabs(h * 6.0f - 3.0f) - 1.0f));
                float g = std::min(1.0f, std::max(0.0f, 2.0f - std::fabs(h * 6.0f - 2.0f)));
                float b = std::min(1.0f, std::max(0.0f, 2.0f - std::fabs(h * 6.0f - 4.0f)));
                v.col = IM_COL32((int)(255 * (0.45f + 0.55f * r)), (int)(255 * (0.45f + 0.55f * g)), (int)(255 * (0.45f + 0.55f * b)), al);
            } else v.col = (v.col & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
        }
    };
    ring(Rl - R * 0.016f, std::max(2.0f, R * 0.010f), 1);   // a fine band of split colour just inside the rim
    ring(Rl - R * 0.034f, 1.0f, 2);                          // the glass's inner surface
    ring(Rl, 1.4f, 0);
}

// the shader, masked to the octagon: a textured 8-gon over the square crop of
// the shader's output. Drawn under the glass slices so the body glows.
static void drawShaderOctagon(ImDrawList* dl, ImVec2 c, float R, float rFrac = 0.985f) {
    if (gCircleBed) {
        // the circle: the glass frame is always there in Visual, with or without a picture
        GLuint lt = gShaders.active() ? gShaders.outputTexture() : 0;
        if (lt || gMode == 1) drawShaderLens(dl, c, R, lt);
        return;
    }
    if (!gShaders.active()) return;
    GLuint tex = gShaders.outputTexture();
    if (!tex) return;
    float aspect = gShaders.renderH > 0 ? (float)gShaders.renderH / (float)gShaders.renderW : 0.5625f;
    ImVec2 pos[8], uv[8];
    for (int k = 0; k < 8; k++) {
        float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4;
        float px = R * rFrac * std::cos(a), py = R * rFrac * std::sin(a);
        pos[k] = ImVec2(c.x + px, c.y + py);
        // square crop of the 16:9 texture, GL bottom-up → flip v
        uv[k] = ImVec2(0.5f + (px / (2 * R * rFrac)) * aspect, 0.5f - py / (2 * R * rFrac));
    }
    dl->PushTextureID((ImTextureID)(intptr_t)tex);
    dl->PrimReserve(18, 8);
    unsigned base = dl->_VtxCurrentIdx;
    for (int i = 0; i < 6; i++) {
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + i + 1));
        dl->PrimWriteIdx((ImDrawIdx)(base + i + 2));
    }
    for (int k = 0; k < 8; k++) dl->PrimWriteVtx(pos[k], uv[k], IM_COL32_WHITE);
    dl->PopTextureID();
    // soft rim so the mask edge reads as a shape, not a cut
    dl->AddPolyline(pos, 8, IM_COL32(0, 0, 0, 90), ImDrawFlags_Closed, 3.0f);
}

// small live image of the shader output (16:9), for the previewers
static void drawShaderPreview(ImDrawList* dl, ImVec2 p0, float w) {
    float h = w * 9.0f / 16.0f;
    ImVec2 p1(p0.x + w, p0.y + h);
    dl->AddRectFilled(p0, p1, IM_COL32(0, 0, 0, 255), 10);
    if (gShaders.active() && gShaders.outputTexture()) {
        dl->AddImageRounded((ImTextureID)(intptr_t)gShaders.outputTexture(), p0, p1, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 10);
    } else {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 ts = ImGui::CalcTextSize("no shader");
        dl->AddText(ImVec2(p0.x + (w - ts.x) / 2, p0.y + (h - ts.y) / 2), W(0.3f), "no shader");
        if (gFontSmall) ImGui::PopFont();
    }
    dl->AddRect(p0, p1, W(0.08f), 10);
}

static int gVisualTab = 0;   // Visual: 0 Shaders · 1 Display
static int gMiniRestore[4] = {0, 0, 0, 0};
// The mini window is the same window, undecorated, floating over everything
// else, shrunk to the octagon: keep it in sight over Spotify / Ableton / the
// DJ software and play the bed from the keyboard or MIDI without leaving.
static void setMini(GLFWwindow* win, bool on) {
    if (on == gMini) return;
    gMini = on;
    if (on) {
        if (macWindowIsFullscreen(win)) macWindowExitFullscreen(win);
        glfwGetWindowPos(win, &gMiniRestore[0], &gMiniRestore[1]);
        glfwGetWindowSize(win, &gMiniRestore[2], &gMiniRestore[3]);
        glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_TRUE);
        const int mw = 340, mh = 400;
        glfwSetWindowSize(win, mw, mh);
        int ax = 0, ay = 0, aw = 1440, ah = 900;
        if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(mon, &ax, &ay, &aw, &ah);
        glfwSetWindowPos(win, ax + aw - mw - 24, ay + ah - mh - 24);
    } else {
        glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_FALSE);
        glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_TRUE);
        if (gMiniRestore[2] > 200 && gMiniRestore[3] > 200) {
            glfwSetWindowSize(win, gMiniRestore[2], gMiniRestore[3]);
            glfwSetWindowPos(win, gMiniRestore[0], gMiniRestore[1]);
        }
    }
}
static void drawOctagonLauncher(ImDrawList* dl, ImVec2 c, float R);
static void drawMiniFrame(GLFWwindow* win, ImDrawList* dl, ImGuiViewport* vp) {
    ImGuiIO& io = ImGui::GetIO();
    float W_ = vp->Size.x, H_ = vp->Size.y;
    ImVec2 c(W_ / 2, (H_ - 44) / 2 + 4);
    float R = std::min(W_, H_ - 44) * 0.47f;
    dl->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + W_, vp->Pos.y + H_), IM_COL32(4, 4, 5, 255), 18);
    dl->AddRect(vp->Pos, ImVec2(vp->Pos.x + W_, vp->Pos.y + H_), W(0.10f), 18);
    // drag the empty background to move the window (it has no title bar)
    {
        static bool dragging = false;
        static double ax0 = 0, ay0 = 0;
        static int wx0 = 0, wy0 = 0;
        bool overOct = false;
        { int k; float f; overOct = octagonPadAt(c, R, io.MousePos, &k, &f) >= 0; }
        if (!dragging && ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemHovered() && !overOct && io.MousePos.y < H_ - 44) {
            dragging = true;
            double cx, cy; glfwGetCursorPos(win, &cx, &cy);
            glfwGetWindowPos(win, &wx0, &wy0);
            ax0 = wx0 + cx; ay0 = wy0 + cy;
        }
        if (dragging) {
            if (!ImGui::IsMouseDown(0)) dragging = false;
            else {
                int wx, wy; glfwGetWindowPos(win, &wx, &wy);
                double cx, cy; glfwGetCursorPos(win, &cx, &cy);
                glfwSetWindowPos(win, wx0 + (int)(wx + cx - ax0), wy0 + (int)(wy + cy - ay0));
            }
        }
    }
    drawShaderOctagon(dl, c, R);
    drawOctagon(dl, c, R);
    // bottom row: signal dot · volume · expand
    {
        float by = H_ - 22;
        bool signal = gTap.running() && gTap.inputPeak.load() > 0.003f;
        dl->AddCircleFilled(ImVec2(24, by), 4.0f, signal ? IM_COL32(80, 220, 120, 255) : W(0.2f));
        float sx0 = 44, sx1 = W_ - 80;
        dl->AddRectFilled(ImVec2(sx0, by - 1.5f), ImVec2(sx1, by + 1.5f), W(0.12f), 2);
        dl->AddRectFilled(ImVec2(sx0, by - 1.5f), ImVec2(sx0 + (sx1 - sx0) * gMasterVol, by + 1.5f), W(0.85f), 2);
        dl->AddCircleFilled(ImVec2(sx0 + (sx1 - sx0) * gMasterVol, by), 6.5f, W(0.95f));
        ImGui::SetCursorScreenPos(ImVec2(sx0 - 8, by - 10));
        ImGui::InvisibleButton("##minivol", ImVec2(sx1 - sx0 + 16, 20));
        if (ImGui::IsItemActive()) {
            gMasterVol = std::max(0.0f, std::min(1.0f, (io.MousePos.x - sx0) / (sx1 - sx0)));
            gEngine.params.masterVolume.store(gMasterVol);
        }
        ImGui::SetCursorScreenPos(ImVec2(W_ - 70, by - 11));
        if (ImGui::InvisibleButton("##expand", ImVec2(58, 22))) setMini(win, false);
        bool h = ImGui::IsItemHovered();
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 ts = ImGui::CalcTextSize("expand");
        dl->AddText(ImVec2(W_ - 41 - ts.x / 2, by - ts.y / 2), W(h ? 0.95f : 0.5f), "expand");
        if (gFontSmall) ImGui::PopFont();
        if (h) ImGui::SetTooltip("back to the full window (esc)");
    }
}

// ── deleted shaders: hidden from the browser, remembered across launches ──
static std::set<int> gDeletedShaders;
static std::string appSupportFile(const char* name) {
#ifdef _WIN32
    return name;
#else
    const char* home = getenv("HOME");
    std::string dir = std::string(home ? home : ".") + "/Library/Application Support/AVA OS";
    mkdir(dir.c_str(), 0755);
    return dir + "/" + name;
#endif
}
// layer effects live outside the presets: saved the moment they move so a
// layer singled out tonight is still singled out tomorrow
static bool gLaneFx[NZONES] = {false, false, false, false, false};   // row open
static void saveLayerFx() {
    if (FILE* f = fopen(appSupportFile("layers.txt").c_str(), "w")) {
        for (int z = 0; z < NZONES; z++)
            fprintf(f, "%d %.3f %.3f %.3f\n", z, gEngine.params.zoneTone[z].load(),
                    gEngine.params.zoneDrive[z].load(), gEngine.params.zonePulse[z].load());
        fclose(f);
    }
}
static void loadLayerFx() {
    FILE* f = fopen(appSupportFile("layers.txt").c_str(), "r");
    if (!f) return;
    int z; float t, d, p;
    while (fscanf(f, "%d %f %f %f", &z, &t, &d, &p) == 4) {
        if (z < 0 || z >= NZONES) continue;
        gEngine.params.zoneTone[z].store(std::min(1.0f, std::max(0.0f, t)));
        gEngine.params.zoneDrive[z].store(std::min(1.0f, std::max(0.0f, d)));
        gEngine.params.zonePulse[z].store(std::min(1.0f, std::max(0.0f, p)));
    }
    fclose(f);
}
// SWEEP lives outside the presets too (sweep.txt: mode cutoff reso tilt)
static void saveSweep() {
    if (FILE* f = fopen(appSupportFile("sweep.txt").c_str(), "w")) {
        fprintf(f, "%d %.3f %.3f %.3f\n", gEngine.params.sweepMode.load(), gEngine.params.sweepCutoff.load(),
                gEngine.params.sweepReso.load(), gEngine.params.sweepTilt.load());
        fclose(f);
    }
    gSweepDirty = false;
}
static void loadSweep() {
    FILE* f = fopen(appSupportFile("sweep.txt").c_str(), "r");
    if (!f) return;
    int m; float c, r, t;
    if (fscanf(f, "%d %f %f %f", &m, &c, &r, &t) == 4) {
        gEngine.params.sweepMode.store(std::min(3, std::max(0, m)));
        gEngine.params.sweepCutoff.store(std::min(1.0f, std::max(0.0f, c)));
        gEngine.params.sweepReso.store(std::min(1.0f, std::max(0.0f, r)));
        gEngine.params.sweepTilt.store(std::min(1.0f, std::max(-1.0f, t)));
    }
    fclose(f);
}
// mic effects live outside the presets too (micfx.txt)
static void saveMicFx() {
    auto& M = gOut.micFx;
    if (FILE* f = fopen(appSupportFile("micfx.txt").c_str(), "w")) {
        fprintf(f, "%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %d ", M.lowCut.load(), M.comp.load(),
                M.echoMix.load(), M.echoTime.load(), M.echoFb.load(), M.revMix.load(), M.revSize.load(),
                M.bodyAmt.load(), M.bodySpeed.load(), M.bodyDir.load());
        fprintf(f, "%.3f lvl %.3f hc %.3f\n", gIn.limitCeil.load(), gOut.micLevel.load(), M.wetCut.load());
        fclose(f);
    }
}
static void loadMicFx() {
    FILE* f = fopen(appSupportFile("micfx.txt").c_str(), "r");
    if (!f) return;
    auto& M = gOut.micFx;
    float v[9]; int d;
    if (fscanf(f, "%f %f %f %f %f %f %f %f %f %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &d) == 10) {
        std::atomic<float>* dst[9] = {&M.lowCut, &M.comp, &M.echoMix, &M.echoTime, &M.echoFb,
                                      &M.revMix, &M.revSize, &M.bodyAmt, &M.bodySpeed};
        for (int i = 0; i < 9; i++) dst[i]->store(std::min(1.0f, std::max(0.0f, v[i])));
        M.bodyDir.store(d ? 1 : 0);
        float c;
        if (fscanf(f, "%f", &c) == 1) gIn.limitCeil.store(std::min(1.0f, std::max(0.25f, c)));
        if (fscanf(f, " lvl %f", &c) == 1) gOut.micLevel.store(std::min(2.0f, std::max(0.0f, c)));
        if (fscanf(f, " hc %f", &c) == 1) M.wetCut.store(std::min(1.0f, std::max(0.0f, c)));
    }
    fclose(f);
}
// under GAIN in the mic popup: LIMIT ceiling + how hard it's working, FIT,
// and the one kind of clipping software can't undo (the interface preamp)
static void drawInputLimit() {
    float cdb = 20.0f * std::log10(gIn.limitCeil.load());
    ImGui::TextDisabled("LIMIT"); ImGui::SameLine(0, 6);
    ImGui::SetNextItemWidth(110);
    if (ImGui::SliderFloat("##inlimit", &cdb, -12.0f, 0.0f, "%.0f dB")) gIn.limitCeil.store(std::pow(10.0f, cdb / 20.0f));
    if (ImGui::IsItemDeactivatedAfterEdit()) saveMicFx();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("the loudest the mic can ever get: peaks above this are\n"
                          "caught instantly instead of clipping. Lower = safer, flatter.");
    ImGui::SameLine(0, 10);
    float red = gIn.limitRed.load();
    if (red > 0.5f) ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "-%.0f dB", red);
    else ImGui::TextDisabled("  ok  ");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how much the limiter is holding back right now");
    ImGui::SameLine(0, 10);
    if (ImGui::SmallButton("FIT")) {
        // loudest peak of the last few seconds lands at -6 dB
        float hp = gIn.hotPeak.load();
        if (hp > 0.002f) gIn.gain.store(std::min(8.0f, std::max(0.05f, gIn.gain.load() * 0.5f / hp)));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("talk or play at your loudest for a few seconds, then\nclick: GAIN is set so that lands at -6 dB");
    // two separate faders: the mic, and the music channels
    {
        auto fader = [](const char* label, const char* id, float v, float mx) {
            char txt[24];
            if (v < 0.001f) snprintf(txt, sizeof txt, "off");
            else snprintf(txt, sizeof txt, "%+.0f dB", 20.0f * std::log10(v));
            ImGui::TextDisabled("%s", label); ImGui::SameLine(64);
            ImGui::SetNextItemWidth(170);
            ImGui::SliderFloat(id, &v, 0.0f, mx, txt);
            return v;
        };
        float ml = fader("MIC", "##miclvl", gOut.micLevel.load(), 2.0f);
        if (ImGui::IsItemEdited()) gOut.micLevel.store(ml);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { gOut.micLevel.store(1.0f); saveMicFx(); }
        if (ImGui::IsItemDeactivatedAfterEdit()) saveMicFx();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("mic level, heard and felt — the music is not touched\ndouble-click: 0 dB");
        float mg = fader("MUSIC", "##musiclvl", gEngine.params.musicGain.load(), 1.5f);
        if (ImGui::IsItemEdited()) gEngine.params.musicGain.store(mg);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) gEngine.params.musicGain.store(1.0f);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(gTakeOver ? "the music channels' level (same as Settings > Music > Level)\ndouble-click: 0 dB"
                                        : "AVA isn't playing the music while listening: your music\nplayer's own volume sets it (or switch to Take over)");
    }
    if (gIn.clipHold.load() > 0.0f) {
        ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), "INTERFACE CLIPPING");
        ImGui::TextDisabled("turn the GAIN knob on the interface down —\nit's distorting before AVA gets it");
    }
}
// the effects section of the mic popup: HEAR (the input itself, heard and
// felt) and FEEL (body echo on the zones)
static void drawMicFxPopup() {
    auto& M = gOut.micFx;
    bool changed = false;
    auto row = [&](const char* label, const char* id, std::atomic<float>& p, const char* fmt, float shown, const char* tip) {
        ImGui::TextDisabled("%s", label); ImGui::SameLine(64);
        float v = p.load();
        char txt[32]; snprintf(txt, sizeof txt, fmt, shown);
        ImGui::SetNextItemWidth(170);
        if (ImGui::SliderFloat(id, &v, 0.0f, 1.0f, txt)) p.store(v);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { p.store(0.0f); changed = true; }
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    };
    ImGui::Separator();
    ImGui::TextDisabled("HEAR");
    float lc = M.lowCut.load();
    row("LOW CUT", "##mfx_lc", M.lowCut, lc > 0.001f ? "%.0f Hz" : "off", MicFx::lowCutHz(lc),
        "removes rumble and handling noise below this\ndouble-click: off");
    row("COMP", "##mfx_cp", M.comp, M.comp.load() > 0.001f ? "%.0f%%" : "off", M.comp.load() * 100,
        "evens out whispers and loud voices\ndouble-click: off");
    row("REVERB", "##mfx_rm", M.revMix, M.revMix.load() > 0.001f ? "%.0f%%" : "off", M.revMix.load() * 100,
        "how much room you hear (and feel) around the voice\ndouble-click: off");
    row("  size", "##mfx_rs", M.revSize, "%.1f s", MicFx::revSec(M.revSize.load()), "small room → long hall");
    row("ECHO", "##mfx_em", M.echoMix, M.echoMix.load() > 0.001f ? "%.0f%%" : "off", M.echoMix.load() * 100,
        "repeats bouncing left/right\ndouble-click: off");
    row("  time", "##mfx_et", M.echoTime, "%.0f ms", MicFx::echoMs(M.echoTime.load()), "time between repeats");
    row("  repeats", "##mfx_ef", M.echoFb, "%.0f%%", M.echoFb.load() * 100, "how long the echo keeps going");
    row("HIGH CUT", "##mfx_hc", M.wetCut, "%.1f kHz", MicFx::wetCutHz(M.wetCut.load()) / 1000.0f,
        "darkens the reverb and echo (your dry voice is untouched)\nleft = warm and dark, right = bright");
    ImGui::Separator();
    ImGui::TextDisabled("FEEL");
    row("BODY ECHO", "##mfx_ba", M.bodyAmt, M.bodyAmt.load() > 0.001f ? "%.0f%%" : "off", M.bodyAmt.load() * 100,
        "what the bed plays repeats zone by zone along the body\n(acts on everything the bed plays, not only the mic)\ndouble-click: off");
    row("  speed", "##mfx_bs", M.bodySpeed, "%.0f ms/zone", MicFx::bodyMs(M.bodySpeed.load()), "time to travel to the next zone");
    ImGui::TextDisabled("  way"); ImGui::SameLine(64);
    int dir = M.bodyDir.load();
    if (ImGui::RadioButton("head → feet", dir == 0)) { M.bodyDir.store(0); changed = true; }
    ImGui::SameLine();
    if (ImGui::RadioButton("feet → head", dir == 1)) { M.bodyDir.store(1); changed = true; }
    if (changed) saveMicFx();
}
static float sweepHz(float v) { return 12.0f * std::pow(250.0f / 12.0f, v); }
static float sweepQ(float v) { return 0.6f * std::pow(10.0f, v); }

// SWEEP strip: mode chips · cutoff×resonance pad with the live response
// curve · TILT along the body. Returns the height used.
static float drawSweep(float x, float y, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    auto& P = gEngine.params;
    const int mode = P.sweepMode.load();
    dl->AddText(ImVec2(x, y), W(mode ? 0.75f : 0.35f), "Sweep");
    // mode chips, right of the label
    static const char* kModes[4] = {"OFF", "LP", "BP", "HP"};
    static const char* kTips[4] = {"filter bypassed", "low-pass: close it to keep only the deepest",
                                   "band-pass: a resonant hot spot you move through the body",
                                   "high-pass: thin the body out from the bottom"};
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    float cx = x + 64;
    for (int m = 0; m < 4; m++) {
        ImVec2 ts = ImGui::CalcTextSize(kModes[m]);
        float cw = ts.x + 16, ch = 18;
        ImVec2 a(cx, y - 1), b(cx + cw, y - 1 + ch);
        bool on = mode == m;
        dl->AddRect(a, b, on ? LB(0.85f) : W(0.16f), 9.0f, 0, 1.0f);
        if (on) dl->AddRectFilled(a, b, LB(0.14f), 9.0f);
        dl->AddText(ImVec2(cx + 8, y + 8 - ts.y / 2), on ? LB(0.95f) : W(0.45f), kModes[m]);
        ImGui::SetCursorScreenPos(a);
        char id[16]; snprintf(id, sizeof id, "##swm%d", m);
        if (ImGui::InvisibleButton(id, ImVec2(cw, ch))) { P.sweepMode.store(m); saveSweep(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTips[m]);
        cx += cw + 6;
    }
    char hz[48];
    snprintf(hz, sizeof hz, "%.0f Hz  ·  Q %.1f", sweepHz(P.sweepCutoff.load()), sweepQ(P.sweepReso.load()));
    ImVec2 hs = ImGui::CalcTextSize(hz);
    dl->AddText(ImVec2(x + w - hs.x, y + 1), W(mode ? 0.55f : 0.25f), hz);

    // pad: X = cutoff (12..250 Hz log), Y = resonance (up = more)
    const float padY = y + 26, padH = 84;
    const float x0 = x, x1 = x + w;
    dl->AddRectFilled(ImVec2(x0, padY), ImVec2(x1, padY + padH), W(0.03f), 6.0f);
    dl->AddRect(ImVec2(x0, padY), ImVec2(x1, padY + padH), W(0.08f), 6.0f);
    // felt-band guides: rings 10-80, centre to 200
    for (float g : {20.0f, 40.0f, 80.0f, 160.0f}) {
        float gx = x0 + (x1 - x0) * std::log(g / 12.0f) / std::log(250.0f / 12.0f);
        dl->AddLine(ImVec2(gx, padY + 4), ImVec2(gx, padY + padH - 4), W(0.05f), 1.0f);
        char gl[8]; snprintf(gl, sizeof gl, "%.0f", g);
        dl->AddText(ImVec2(gx + 3, padY + padH - 14), W(0.18f), gl);
    }
    // magnitude response (2nd order, same gain compensation as the engine)
    {
        const float fc = sweepHz(P.sweepCutoff.load()), q = sweepQ(P.sweepReso.load());
        const float comp = (mode == 2) ? 1.0f : 1.0f / std::sqrt(std::max(1.0f, q));
        const int N = 96;
        ImVec2 pts[N];
        for (int i = 0; i < N; i++) {
            float t = i / (float)(N - 1);
            float f = 12.0f * std::pow(250.0f / 12.0f, t), r = f / fc;
            float den = std::sqrt((1 - r * r) * (1 - r * r) + (r / q) * (r / q));
            float mag = mode == 0 ? 1.0f : mode == 1 ? comp / den : mode == 2 ? (r / q) / den : comp * r * r / den;
            float db = 20.0f * std::log10(std::max(mag, 1e-4f));          // -30 .. +12 dB
            float yy = padY + padH - 6 - (padH - 12) * (std::min(12.0f, std::max(-30.0f, db)) + 30.0f) / 42.0f;
            pts[i] = ImVec2(x0 + (x1 - x0) * t, yy);
        }
        dl->AddPolyline(pts, N, mode ? LB(0.18f) : W(0.06f), 0, 4.0f);
        dl->AddPolyline(pts, N, mode ? LB(0.85f) : W(0.18f), 0, 1.4f);
    }
    float hx = x0 + (x1 - x0) * P.sweepCutoff.load();
    float hy = padY + padH - 8 - (padH - 16) * P.sweepReso.load();
    dl->AddCircleFilled(ImVec2(hx, hy), 6.0f, mode ? W(0.95f) : W(0.35f));
    ImGui::SetCursorScreenPos(ImVec2(x0, padY));
    ImGui::InvisibleButton("##swpad", ImVec2(x1 - x0, padH));
    if (ImGui::IsItemActive()) {
        P.sweepCutoff.store(std::max(0.0f, std::min(1.0f, (io.MousePos.x - x0) / (x1 - x0))));
        P.sweepReso.store(std::max(0.0f, std::min(1.0f, (padY + padH - 8 - io.MousePos.y) / (padH - 16))));
        if (P.sweepMode.load() == 0) P.sweepMode.store(1);   // grabbing the pad wakes it as LP
    }
    if (ImGui::IsItemDeactivated()) saveSweep();
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
        ImGui::SetTooltip("drag: left/right = cutoff, up = resonance\nMIDI CC 74 cutoff · CC 71 resonance");

    // TILT: -1 feet open first .. +1 head opens first; double-click centres
    const float ty = padY + padH + 14;
    dl->AddText(ImVec2(x0, ty - 6), W(0.35f), "TILT");
    const float sx0 = x0 + 44, sx1 = x1 - 44;
    float tv = P.sweepTilt.load();
    float mx = (sx0 + sx1) * 0.5f, kx = mx + (sx1 - sx0) * 0.5f * tv;
    dl->AddRectFilled(ImVec2(sx0, ty - 1.5f), ImVec2(sx1, ty + 1.5f), W(0.10f), 2);
    dl->AddRectFilled(ImVec2(std::min(mx, kx), ty - 1.5f), ImVec2(std::max(mx, kx), ty + 1.5f), W(0.6f), 2);
    dl->AddLine(ImVec2(mx, ty - 5), ImVec2(mx, ty + 5), W(0.25f), 1.0f);
    dl->AddCircleFilled(ImVec2(kx, ty), 5.5f, W(0.95f));
    dl->AddText(ImVec2(sx0, ty + 6), W(0.22f), "feet");
    ImVec2 hs2 = ImGui::CalcTextSize("head");
    dl->AddText(ImVec2(sx1 - hs2.x, ty + 6), W(0.22f), "head");
    ImGui::SetCursorScreenPos(ImVec2(sx0 - 6, ty - 9));
    ImGui::InvisibleButton("##swtilt", ImVec2(sx1 - sx0 + 12, 18));
    if (ImGui::IsItemActive())
        P.sweepTilt.store(std::max(-1.0f, std::min(1.0f, (io.MousePos.x - mx) / ((sx1 - sx0) * 0.5f))));
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) P.sweepTilt.store(0.0f);
    if (ImGui::IsItemDeactivated() || (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))) saveSweep();
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
        ImGui::SetTooltip("offsets the cutoff along the body (±1.5 oct)\nright = head opens first, left = feet first\ndouble-click to centre");
    if (gFontSmall) ImGui::PopFont();
    // MIDI moved it: write at most twice a second while a knob is turning
    static double lastSave = 0;
    if (gSweepDirty && ImGui::GetTime() - lastSave > 0.5) { saveSweep(); lastSave = ImGui::GetTime(); }
    return ty + 24 - y;
}

static bool layerFxActive(int z) {
    return gEngine.params.zoneTone[z].load() < 0.995f || gEngine.params.zoneDrive[z].load() > 0.001f ||
           gEngine.params.zonePulse[z].load() > 0.001f;
}

static void loadDeletedShaders() {
    gDeletedShaders.clear();
    if (FILE* f = fopen(appSupportFile("deleted_shaders.txt").c_str(), "r")) {
        int id;
        while (fscanf(f, "%d", &id) == 1) gDeletedShaders.insert(id);
        fclose(f);
    }
}
static void saveDeletedShaders() {
    if (FILE* f = fopen(appSupportFile("deleted_shaders.txt").c_str(), "w")) {
        for (int id : gDeletedShaders) fprintf(f, "%d\n", id);
        fclose(f);
    }
}

// the shader preview, centred in the column
// the lines visualiser: INPUT (the music coming in) and the five rings as
// strings, HEAD at the top — what the Visual card shows until a shader is chosen
static void drawLinesVisual(ImDrawList* dl, ImVec2 b0, ImVec2 b1) {
    float wx = b0.x + 58, ww = b1.x - b0.x - 72, wy = b0.y + 6, wh = b1.y - b0.y - 12;
    static float phase[NZONES] = {0};
    static float ampSm[NZONES] = {0};
    float dt = ImGui::GetIO().DeltaTime;
    const int P = 96;
    const float lane = wh / (float)(NZONES + 1);
    // INPUT
    {
        float ay = wy + lane * 0.5f;
        const int N = Engine::kScopeLen;
        int wi = gEngine.scopeW.load(std::memory_order_relaxed);
        int span = N / 2;
        int first = (wi - span + N) % N;
        float pk = 1e-3f;
        for (int i = 0; i < span; i++) pk = std::max(pk, std::fabs(gEngine.scope[(first + i) % N]));
        float gain = 0.9f / std::max(pk, 0.02f);
        float lvl = std::min(1.0f, gEngine.audioLevel.load() * 2.0f);
        static float inSm = 0; inSm += (lvl - inSm) * 0.1f;
        static ImVec2 ip[Engine::kScopeLen / 2];
        for (int i = 0; i < span; i++) {
            float t = (float)i / (span - 1);
            float v = gEngine.scope[(first + i) % N] * gain;
            float taper = std::sin(dsp::kPi * t);
            ip[i] = ImVec2(wx + ww * t, ay - taper * lane * 0.46f * std::max(-1.0f, std::min(1.0f, v)) * inSm);
        }
        dl->AddPolyline(ip, span, W(0.18f + 0.5f * inSm), 0, 1.0f + 1.0f * inSm);
        dl->AddCircleFilled(ImVec2(wx, ay), 2.0f, W(0.35f + 0.4f * inSm));
        dl->AddCircleFilled(ImVec2(wx + ww, ay), 2.0f, W(0.35f + 0.4f * inSm));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 ls = ImGui::CalcTextSize("INPUT");
        dl->AddText(ImVec2(wx - ls.x - 8, ay - ls.y / 2), W(0.22f + 0.4f * inSm), "INPUT");
        if (gFontSmall) ImGui::PopFont();
    }
    for (int z = 0; z < NZONES; z++) {
        float hz = gEngine.zoneHz[z].load();
        float lvl = gEngine.meter[2 + z].load();
        phase[z] += dt * hz * 0.35f;
        float ay = wy + lane * (z + 1.5f);
        float cycles = std::max(2.0f, std::min(9.0f, hz / 11.0f));
        float amp = 1.5f + (lane * 0.48f - 1.5f) * lvl;
        ampSm[z] += (amp - ampSm[z]) * 0.12f;
        ImVec2 pts[P];
        for (int i = 0; i < P; i++) {
            float t = (float)i / (P - 1);
            float taper = std::sin(dsp::kPi * t);
            float wv = std::sin(2 * dsp::kPi * (cycles * t - phase[z]));
            pts[i] = ImVec2(wx + ww * t, ay + taper * ampSm[z] * wv);
        }
        dl->AddPolyline(pts, P, W(0.18f + 0.5f * lvl), 0, 1.0f + 1.5f * lvl);
        dl->AddCircleFilled(ImVec2(wx, ay), 2.0f, W(0.35f + 0.4f * lvl));
        dl->AddCircleFilled(ImVec2(wx + ww, ay), 2.0f, W(0.35f + 0.4f * lvl));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 ls = ImGui::CalcTextSize(kZoneNames[z]);
        dl->AddText(ImVec2(wx - ls.x - 8, ay - ls.y / 2), W(0.22f + 0.4f * lvl), kZoneNames[z]);
        if (gFontSmall) ImGui::PopFont();
    }
}

// the same card as MASTER (172 tall, title inside), the shader filling its
// band edge to edge — cropped top and bottom, like a banner. With no shader
// chosen the band shows the lines visualiser.
static bool gGalleryOpen = true;   // Shaders: the gallery of stills, folded once a shader is chosen
static float drawShaderCard(ImDrawList* dl, ImVec2 o, float w, float y, bool galleryButton = false) {
    const float hh = 172, cy0 = y + 36, cy1 = y + hh - 8;
    dl->AddRectFilled(ImVec2(o.x, y), ImVec2(o.x + w, y + hh), IM_COL32(8, 8, 9, 255), 14);
    dl->AddRect(ImVec2(o.x, y), ImVec2(o.x + w, y + hh), W(0.06f), 14);
    dl->AddText(ImVec2(o.x + 16, y + 12), W(0.9f), "SHADER");
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    dl->AddText(ImVec2(o.x + 84, y + 14), W(0.32f), gShaders.active() ? gShaders.currentTitle() : "Lines  ·  pick a shader below");
    if (gFontSmall) ImGui::PopFont();
    if (galleryButton) {
        // GALLERY, top right of the card: opens / folds the stills below
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        float bw = ImGui::CalcTextSize("GALLERY").x + 24;
        ImGui::SetCursorScreenPos(ImVec2(o.x + w - 12 - bw, y + 7));
        const bool wasOpen = gGalleryOpen;       // the click flips it between the push and the pop
        if (wasOpen) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.22f));
        if (ImGui::Button("GALLERY", ImVec2(bw, 22))) gGalleryOpen = !gGalleryOpen;
        if (wasOpen) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(gGalleryOpen ? "fold the gallery away" : "open the gallery");
        if (gFontSmall) ImGui::PopFont();
    }
    ImVec2 b0(o.x + 12, cy0), b1(o.x + w - 12, cy1);
    dl->AddRectFilled(b0, b1, IM_COL32(0, 0, 0, 255), 8);
    if (gShaders.active() && gShaders.outputTexture()) {
        float bandA = (b1.x - b0.x) / (b1.y - b0.y), shA = 16.0f / 9.0f;
        float vis = std::min(1.0f, shA / bandA);         // the slice of the picture's height that fits
        dl->AddImageRounded((ImTextureID)(intptr_t)gShaders.outputTexture(), b0, b1,
                            ImVec2(0, 0.5f + vis / 2), ImVec2(1, 0.5f - vis / 2), IM_COL32_WHITE, 8);
    } else {
        drawLinesVisual(dl, b0, b1);
    }
    dl->AddRect(b0, b1, W(0.08f), 8);
    return hh;
}

static float drawShaderPreviewCentered(ImDrawList* dl, ImVec2 o, float w, float y, float maxW = 320.0f) {
    float pw = std::min(w, maxW);
    drawShaderPreview(dl, ImVec2(o.x + (w - pw) / 2, y), pw);
    return pw * 9.0f / 16.0f;
}

// ── WAVE: MASTER (input) and the five rings (output) as scopes ──
static float gScopeMs = 120.0f;   // time on screen (the buffer holds ~341 ms)
static float gScopeGain = 1.0f;
static bool  gScopeTrig = true;   // triggered sweep: start each trace on a rising zero crossing, so it stands still
static float gScopeRate = 12.0f;  // refreshes per second; low = calm, 60 = live
static float gScopeHold = 0.35f;  // frame blending 0..0.95: how much of the last picture stays
static bool  gScopeFreeze = false;
static bool gVecBig = false;      // vectorscope: small beside the wave, or large
static int  gVecMode = 4;         // 0 = input L/R · 1 = HEAD×FEET · 2 = HEART×BELLY · 3 = ROOT×FEET (ring Lissajous) · 4 = FLOATERS (the mark's animation) · 5 = FIGURE (one character warping through shapes)
static bool gShowSpectrum = false; // MASTER right side: the input wave (default) or the spectrum; click the label
static int  gAnimLoops = 0, gAnimLoopLen[8];   // the floaters frame on screen: its closed loops
static float gFigGate = 0.0f;                  // FIGURE: 1 = alive on the input, 0 = collapsed into the sphere
static const float kSphereR = 0.14f;            // the sphere's radius in scope units
static float gFigSwell = 0.8f;                 // the figure's current scale
// the floaters, drawn by a beam: the mark's own animation (12 s loop) with
// a slow turn, the music rippling along the outlines — small, in the header
static void drawFloatersMark(ImDrawList* dl, ImVec2 c, float r) {
    float tf = (float)glfwGetTime();
    float lvl = gEngine.audioLevel.load(), bass = gEngine.audioBass.load();
    float onset = gEngine.analyzer.out.onsetFlash.load();
    int frame = (int)std::fmod(tf * kAnimFps, (float)kAnimFrames);
    float spin = tf * (dsp::kTwoPi / 90.0f);
    float cs = std::cos(spin), sn = std::sin(spin);
    float scale = 0.94f + 0.06f * lvl + 0.04f * onset;
    static ImVec2 vp[1024];
    for (int li = kAnimLoopIdx[frame]; li < kAnimLoopIdx[frame + 1]; li++) {
        int n = kAnimLoopLen[li], o = kAnimLoopOff[li];
        if (n > 1024) break;
        for (int i = 0; i < n; i++) {
            int ip = (i - 1 + n) % n, in_ = (i + 1) % n;
            float x = kAnimXY[(o + i) * 2] / 32767.0f, y = kAnimXY[(o + i) * 2 + 1] / 32767.0f;
            float tx = (kAnimXY[(o + in_) * 2] - kAnimXY[(o + ip) * 2]) / 32767.0f;
            float ty = (kAnimXY[(o + in_) * 2 + 1] - kAnimXY[(o + ip) * 2 + 1]) / 32767.0f;
            float tl = std::sqrt(tx * tx + ty * ty) + 1e-6f;
            float u = i * dsp::kTwoPi / n;
            float wav = (0.004f + 0.035f * bass) * std::sin(u * 7.0f - tf * 3.0f + li)
                      + (0.002f + 0.020f * lvl) * std::sin(u * 13.0f + tf * 4.5f + li * 0.7f);
            x += -ty / tl * wav; y += tx / tl * wav;
            x *= scale; y *= scale;
            vp[i] = ImVec2(c.x + (x * cs - y * sn) * r, c.y - (x * sn + y * cs) * r);
        }
        dl->AddPolyline(vp, n, IM_COL32(255, 255, 255, 40), ImDrawFlags_Closed, 3.0f);
        dl->AddPolyline(vp, n, IM_COL32(255, 255, 255, 235), ImDrawFlags_Closed, 1.0f);
    }
}

// phosphor: the scope traces glow green on a graticule, like the instrument
static inline ImU32 PH(float a) { return IM_COL32(255, 255, 255, (int)(255 * std::min(1.0f, std::max(0.0f, a)))); }
// part 0: everything in one column. part 1: MASTER and the engine parameters.
// part 2: the rings (the two side cards of the frame).
static void drawWaveBody(float w, bool audio = false, int part = 0) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float y = o.y;
    auto label = [&](const char* t, float yy, float a = 0.35f) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(o.x, yy), W(a), t);
        if (gFontSmall) ImGui::PopFont();
    };
    int wi = gEngine.scopeW.load(std::memory_order_relaxed);
    const int N = Engine::kScopeLen;
    const float bufMs = N * 32.0f / 48000.0f * 1000.0f;   // scope decimation 32 at 48 k
    // how much of the buffer is on screen: the newest `span` samples
    int span = std::max(64, std::min(N - 8, (int)(N * gScopeMs / bufMs)));
    int newest = (wi - span + N) % N;
    // the scope refreshes at its own rate, not every frame: between refreshes
    // the picture holds, which is what makes a scope readable
    static double lastRefresh = 0;
    static int refreshFrame = -1;                 // decided once a frame: both side cards draw from it
    static bool refreshNow = false;
    double now = glfwGetTime();
    if (refreshFrame != ImGui::GetFrameCount()) {
        refreshFrame = ImGui::GetFrameCount();
        refreshNow = !gScopeFreeze && now - lastRefresh >= 1.0 / std::max(1.0f, gScopeRate);
        if (refreshNow) lastRefresh = now;
    }
    const bool refresh = refreshNow;
    // triggered sweep: walk back from the newest window to the last rising
    // zero crossing so every refresh starts at the same phase
    auto trigStart = [&](const float* buf) {
        if (!gScopeTrig) return newest;
        int search = std::min(N - span - 2, N / 2);
        for (int back = 0; back < search; back++) {
            int i = (newest - back + N) % N, ip = (i - 1 + N) % N;
            if (buf[ip] < 0.0f && buf[i] >= 0.0f) return i;
        }
        return newest;
    };
    // a 3-tap smooth so the traces read as waves, not needles
    auto sampleAt = [&](const float* buf, int first, int i) {
        int a = (first + i - 1 + N) % N, b = (first + i) % N, c = (first + i + 1) % N;
        return 0.25f * buf[a] + 0.5f * buf[b] + 0.25f * buf[c];
    };
    // one picture per trace (0 = master, 1.. = rings), kept between refreshes
    // and blended with the last one by HOLD
    static float shape[NZONES + 1][Engine::kScopeLen];
    static int shapeN[NZONES + 1] = {0};
    static ImVec2 pts[Engine::kScopeLen];
    auto trace = [&](int id, const float* buf, float x0, float x1, float mid, float amp, float gain) {
        int P = std::min(span, N);
        if (refresh || shapeN[id] != P) {
            int first = trigStart(buf);
            bool blend = shapeN[id] == P && gScopeHold > 0.0f;
            for (int i = 0; i < P; i++) {
                float v = std::max(-1.0f, std::min(1.0f, sampleAt(buf, first, i) * gain));
                shape[id][i] = blend ? shape[id][i] * gScopeHold + v * (1.0f - gScopeHold) : v;
            }
            shapeN[id] = P;
        }
        for (int i = 0; i < P; i++)
            pts[i] = ImVec2(x0 + (x1 - x0) * i / (float)(P - 1), mid - amp * shape[id][i]);
        dl->AddPolyline(pts, P, PH(0.10f), 0, 7.0f);
        dl->AddPolyline(pts, P, PH(0.28f), 0, 3.0f);
        dl->AddPolyline(pts, P, PH(0.95f), 0, 1.2f);
    };
    // the peak of the newest window, for auto-scale
    auto peakOf = [&](const float* buf) {
        float pk = 1e-3f;
        for (int i = 0; i < span; i++) pk = std::max(pk, std::fabs(buf[(newest + i) % N]));
        return pk;
    };
    // graticule: a dotted grid — a dot at every crossing of a fine lattice,
    // brighter where the major divisions cross, no lines
    auto graticule = [&](float gx0, float gy0, float gx1, float gy1) {
        dl->AddRectFilled(ImVec2(gx0, gy0), ImVec2(gx1, gy1), IM_COL32(4, 4, 5, 255), 6);
        float gw = gx1 - gx0, gh = gy1 - gy0;
        int nx = std::max(4, (int)(gw / 40)), ny = std::max(2, (int)(gh / 40));
        const int sub = 4;
        for (int i = 0; i <= nx * sub; i++) {
            float x = gx0 + gw * i / (nx * sub);
            bool mx = i % sub == 0;
            for (int j = 0; j <= ny * sub; j++) {
                float yy = gy0 + gh * j / (ny * sub);
                bool my = j % sub == 0;
                float a = (mx && my) ? 0.10f : (mx || my) ? 0.05f : 0.025f;
                dl->AddRectFilled(ImVec2(x - 0.5f, yy - 0.5f), ImVec2(x + 0.5f, yy + 0.5f), PH(a));
            }
        }
        dl->AddRect(ImVec2(gx0, gy0), ImVec2(gx1, gy1), PH(0.07f), 6);
    };
    // ── MASTER · Input ──
    if (part != 2 && part != 4) {
        // the same card as the Audio tab's MASTER: same size, same place, the
        // title inside its top-left, content under a 40 px header
        float hh = gVecBig ? std::min(w * 0.6f, 330.0f) : part == 3 ? 118.0f : 172.0f, top = y + 6;
        const float cy0 = top + 36, cy1 = top + hh - 8;      // content band
        const float vs = cy1 - cy0;                          // the XY square, over the start of the wave
        float wx0 = o.x;
        dl->AddRectFilled(ImVec2(o.x, top), ImVec2(o.x + w, top + hh), IM_COL32(8, 8, 9, 255), 14);
        dl->AddRect(ImVec2(o.x, top), ImVec2(o.x + w, top + hh), W(0.06f), 14);
        dl->AddText(ImVec2(o.x + 16, top + 12), W(0.9f), "MASTER");
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(o.x + 84, top + 14), W(0.32f), gShowSpectrum ? "Spectrum" : "Input");
        if (gFontSmall) ImGui::PopFont();
        graticule(wx0 + 12, cy0, o.x + w - 12, cy1);
        if (gShowSpectrum) {
            // spectrum, log frequency 20 Hz - 16 kHz, 64 bars with a slow peak line
            const int bars = 64;
            static float sm[64] = {0}, pk[64] = {0};
            const int B = StreamAnalyzer::kSpecBins;
            const float binHz = 48000.0f / 2.0f / B;            // Hz per ui bin
            float gx0 = wx0 + 16, gx1 = o.x + w - 16, gw = gx1 - gx0, base = cy1 - 4, gh = cy1 - cy0 - 16;
            float bw = gw / bars;
            for (int b = 0; b < bars; b++) {
                float f0 = 20.0f * std::pow(800.0f, b / (float)bars), f1 = 20.0f * std::pow(800.0f, (b + 1) / (float)bars);
                int i0 = std::max(0, std::min(B - 1, (int)(f0 / binHz))), i1 = std::max(i0 + 1, std::min(B, (int)(f1 / binHz) + 1));
                float v = 0;
                for (int i = i0; i < i1; i++) v = std::max(v, gEngine.analyzer.uiSpectrum[i]);
                v = std::min(1.0f, v * gScopeGain);
                sm[b] += (v - sm[b]) * (v > sm[b] ? 0.5f : 0.12f);
                pk[b] = std::max(sm[b], pk[b] - 0.006f);
                float x0b = gx0 + b * bw + 1.5f, x1b = gx0 + (b + 1) * bw - 1.5f;
                float hgt = gh * sm[b];
                dl->AddRectFilled(ImVec2(x0b, base - hgt - 2), ImVec2(x1b, base), PH(0.10f), 2);
                dl->AddRectFilled(ImVec2(x0b, base - hgt), ImVec2(x1b, base), PH(0.28f + 0.6f * sm[b]), 2);
                dl->AddLine(ImVec2(x0b, base - gh * pk[b]), ImVec2(x1b, base - gh * pk[b]), PH(0.7f), 1.2f);
            }
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            static const char* fl[5] = {"20", "100", "1k", "10k", "16k"};
            static const float fv[5] = {20, 100, 1000, 10000, 16000};
            for (int k = 0; k < 5; k++) {
                float x = gx0 + gw * std::log(fv[k] / 20.0f) / std::log(800.0f);
                ImVec2 ts = ImGui::CalcTextSize(fl[k]);
                dl->AddText(ImVec2(std::min(x - ts.x / 2, gx1 - ts.x), base - 2), PH(0.35f), fl[k]);
            }
            if (gFontSmall) ImGui::PopFont();
        } else {
            // auto-scale the input like the rings, so a quiet song still draws a wave
            float g = gScopeGain * 0.9f / std::max(peakOf(gEngine.scope), 0.02f);
            // the line begins at the sphere in the figure's centre
            trace(0, gEngine.scope, wx0 + 16, o.x + w - 16, (cy0 + cy1) / 2, vs * 0.42f, g);
        }
        {
            // the label swaps wave / spectrum
            ImGui::SetCursorScreenPos(ImVec2(o.x + 12, top + 8));
            if (ImGui::InvisibleButton("##masterswap", ImVec2(150, 24))) gShowSpectrum = !gShowSpectrum;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(gShowSpectrum ? "click: input wave" : "click: spectrum");
        }
        y = top + hh + 24;
    }
    // ── RINGS · Output, with zoom and gain on the right of the header ──
    {
        if (part != 1 && part != 4) {
        if (!audio) label("RINGS   ·   Output", y);   // the Audio page needs no caption
        // scope controls: TRIG · time · rate · hold · gain · FREEZE (on the
        // Audio page they fold behind the label — click it)
        static bool showCtl = false;
        {
            ImGui::SetCursorScreenPos(ImVec2(o.x, y - 2));
            if (ImGui::InvisibleButton("##ringsctl", ImVec2(150, 18))) showCtl = !showCtl;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(audio ? (showCtl ? "hide the scope controls" : "scope controls: trigger, time, rate, hold, gain, freeze") : "scope controls");
        }
        const bool ctlRow = !audio || showCtl;
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        if (ctlRow) {
            // its own row under the label so nothing gets clipped
            const float sw = std::max(70.0f, std::min(110.0f, (w - 150) / 4 - 8));
            ImGui::SetCursorScreenPos(ImVec2(o.x, y + 18));
            // (push/pop on a copy: the click flips the flag between them)
            bool litT = gScopeTrig;
            if (litT) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            // full-height buttons so they sit on the sliders' row
            if (ImGui::Button("TRIG", ImVec2(0, ImGui::GetFrameHeight()))) gScopeTrig = !gScopeTrig;
            if (litT) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("triggered sweep: every refresh starts on a rising zero crossing,\nso a steady tone stands still instead of sliding");
            ImGui::SameLine(0, 6);
            ImGui::SetNextItemWidth(sw);
            ImGui::SliderFloat("##time", &gScopeMs, 20.0f, bufMs, "%.0f ms", ImGuiSliderFlags_Logarithmic);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("time across the screen");
            ImGui::SameLine(0, 6);
            ImGui::SetNextItemWidth(sw);
            ImGui::SliderFloat("##rate", &gScopeRate, 1.0f, 60.0f, "%.0f /s", ImGuiSliderFlags_Logarithmic);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("refreshes per second: low = calm, 60 = live");
            ImGui::SameLine(0, 6);
            ImGui::SetNextItemWidth(sw);
            ImGui::SliderFloat("##hold", &gScopeHold, 0.0f, 0.95f, "hold %.2f");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("how much of the last picture stays on each refresh");
            ImGui::SameLine(0, 6);
            ImGui::SetNextItemWidth(sw);
            ImGui::SliderFloat("##gain", &gScopeGain, 0.25f, 4.0f, "gain %.2f");
            ImGui::SameLine(0, 6);
            bool litF = gScopeFreeze;
            if (litF) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button(gScopeFreeze ? "RUN" : "FREEZE", ImVec2(0, ImGui::GetFrameHeight()))) gScopeFreeze = !gScopeFreeze;
            if (litF) ImGui::PopStyleColor();
        }
        if (gFontSmall) ImGui::PopFont();
        const float laneGap = 10, top = y + (ctlRow ? 46 : (audio ? 2 : 22));
        // the lanes take whatever height the card has left; on the Audio page
        // they're a full 150 and the page scrolls down to the engine grid
        float roomH = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y - top - 16;
        // in its own side card the five fit the card's height, so none hides below the fold
        const float lane = audio ? (part == 2 || part == 3 ? std::max(part == 3 ? 79.0f : 90.0f, std::min(116.0f, std::floor((roomH + 8 - 4 * laneGap) / NZONES))) : 108.0f)
                                 : std::max(44.0f, std::min(110.0f, (roomH - 4 * laneGap) / NZONES));
        const float volH = audio ? 29.0f : 0.0f;              // the volume strip under the wave: tall enough for a finger
        const float hdr = audio ? 34.0f : 0.0f;               // Audio page: the name sits in its own row above the wave
        const float lx = audio ? o.x + 10 : o.x + 68;         // ...so the wave runs the full width (fits a narrow window)
        const float lw_ = o.x + w - 8 - lx;
        const float fxH = audio ? 30.0f : 0.0f;              // the layer-effects row, when a lane is opened
        float ly = top;
        if (gCircleBed && audio) {
            // AVA Circle: the bed has four amp channels, so four lanes — one per
            // channel, with that channel's own volume and its live output level
            static const int laneK[4][2] = {{4, 7}, {0, 3}, {1, 2}, {5, 6}};
            static const char* laneName[4] = {"CHANNEL 1", "CHANNEL 2", "CHANNEL 3", "CHANNEL 4"};
            static const char* lanePlace[4] = {"outer  ·  top + left", "inner  ·  top + left", "inner  ·  right + bottom", "outer  ·  right + bottom"};
            auto& CP = gEngine.params;
            const int nDev = gOut.running() ? gOut.activeChannels : 0;
            for (int c = 0; c < 4; c++) {
                const int k0 = laneK[c][0], k1 = laneK[c][1];
                const bool outer = c == 0 || c == 3;
                const int zL = outer ? HEART : ROOT;
                const int devC = CP.circChan[k0].load();
                float mid = ly + hdr + (lane - volH - hdr) / 2 - 1, amp = (lane - volH - hdr) * 0.42f;
                dl->AddRectFilled(ImVec2(o.x, ly), ImVec2(o.x + w, ly + lane), IM_COL32(8, 8, 9, 255), 10);
                dl->AddRectFilled(ImVec2(lx, ly + hdr), ImVec2(o.x + w - 8, ly + lane - volH - 2), IM_COL32(4, 4, 5, 255), 6);
                dl->AddLine(ImVec2(lx + 4, mid), ImVec2(o.x + w - 12, mid), W(0.06f), 1.0f);
                if (ImGui::IsMouseHoveringRect(ImVec2(lx, ly + hdr), ImVec2(o.x + w - 8, ly + lane - volH - 2)) && !ImGui::IsAnyItemActive())
                    ImGui::SetTooltip("white: the vibration now\nblue: its level over the last 13 s");
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 4));
                ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 10.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(150 / 255.0f, 205 / 255.0f, 1.0f, 0.95f));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(190 / 255.0f, 225 / 255.0f, 1.0f, 1.0f));
                ImGui::SetCursorScreenPos(ImVec2(lx, ly + lane - volH + 6));
                ImGui::SetNextItemWidth(lw_);
                char vid[16]; snprintf(vid, sizeof vid, "##cvol%d", c);
                float v = std::min(1.0f, std::max(0.0f, CP.circTrim[k0].load()));
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                if (ImGui::SliderFloat(vid, &v, 0.0f, 1.0f, "")) { CP.circTrim[k0].store(v); CP.circTrim[k1].store(v); }
                if (ImGui::IsItemDeactivatedAfterEdit()) saveRouting();
                if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
                    if (devC >= 0) ImGui::SetTooltip("%s volume  ·  device output %d\nthe bright line inside is the live signal", laneName[c], devC + 1);
                    else ImGui::SetTooltip("%s is not wired (Settings > CHANNELS)", laneName[c]);
                }
                {
                    ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
                    dl->AddRectFilled(ImVec2(r0.x, r0.y), ImVec2(r0.x + (r1.x - r0.x) * v, r1.y), LB(0.18f), 6.0f);
                    float lv = (devC >= 0 && devC < nDev) ? std::min(1.0f, gOut.chanPeak[devC].load()) : 0.0f;
                    if (lv > 0.005f) dl->AddLine(ImVec2(r0.x + 4, r1.y - 2.5f), ImVec2(r0.x + 4 + (r1.x - r0.x - 8) * lv, r1.y - 2.5f), LB(0.85f), 2.0f);
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(3);
                char vt[8]; snprintf(vt, sizeof vt, "%.0f", v * 100);
                ImVec2 vts = ImGui::CalcTextSize(vt);
                dl->AddText(ImVec2(o.x + w - 12 - vts.x, ly + hdr / 2 - vts.y / 2 + 1), W(0.55f), vt);
                {   // ease: the layer's level over the last ~13 s
                    const int E = Engine::kEaseLen;
                    int ew = gEngine.easeW.load(std::memory_order_relaxed);
                    static float es[Engine::kEaseLen];
                    float emax = 0.02f;
                    for (int i = 0; i < E; i++) {
                        const int j = (ew + i) % E;
                        es[i] = outer ? gEngine.easeHist[HEART][j] + gEngine.easeHist[HEAD][j]
                                      : gEngine.easeHist[FEET][j] + gEngine.easeHist[ROOT][j] + gEngine.easeHist[BELLY][j];
                        emax = std::max(emax, es[i]);
                    }
                    float ex0 = lx + 4, ex1 = o.x + w - 12, eb = ly + lane - volH - 6, eh = (lane - volH - hdr - 12) * 0.5f;
                    static ImVec2 ep[Engine::kEaseLen];
                    for (int i = 0; i < E; i++) {
                        float x = ex0 + (ex1 - ex0) * i / (float)(E - 1), yv = eb - eh * std::min(1.0f, es[i] / emax);
                        ep[i] = ImVec2(x, yv);
                        dl->AddLine(ImVec2(x, yv), ImVec2(x, eb), LB(0.06f), 1.0f);
                    }
                    dl->AddPolyline(ep, E, LB(0.14f), 0, 3.0f);
                    dl->AddPolyline(ep, E, LB(0.55f), 0, 1.2f);
                }
                float gain = gScopeGain * 0.9f / std::max(peakOf(gEngine.vibScope[zL]), 0.02f);
                trace(1 + zL, gEngine.vibScope[zL], lx + 4, o.x + w - 12, mid, amp, gain);
                const ImVec2 nsz = ImGui::CalcTextSize(laneName[c]);
                dl->AddText(ImVec2(o.x + 14, ly + 7), W(0.80f), laneName[c]);
                dl->AddText(ImVec2(o.x + 14 + nsz.x + 10, ly + 7), W(0.30f), lanePlace[c]);
                if (gFontSmall) ImGui::PopFont();
                ly += lane + laneGap;
            }
        } else
        for (int z = 0; z < NZONES; z++) {
            const bool fxOpen = audio && gLaneFx[z];
            const float laneH = lane + (fxOpen ? fxH : 0);
            float mid = ly + hdr + (lane - volH - hdr) / 2 + (audio ? -1 : 1), amp = (lane - volH - hdr) * 0.42f;
            dl->AddRectFilled(ImVec2(o.x, ly), ImVec2(o.x + w, ly + laneH), IM_COL32(8, 8, 9, 255), 10);
            if (audio) {
                dl->AddRectFilled(ImVec2(lx, ly + hdr), ImVec2(o.x + w - 8, ly + lane - volH - 2), IM_COL32(4, 4, 5, 255), 6);
                dl->AddLine(ImVec2(lx + 4, mid), ImVec2(o.x + w - 12, mid), W(0.06f), 1.0f);
                if (ImGui::IsMouseHoveringRect(ImVec2(lx, ly + hdr), ImVec2(o.x + w - 8, ly + lane - volH - 2)) && !ImGui::IsAnyItemActive())
                    ImGui::SetTooltip("white: the vibration now\nblue: its level over the last 13 s");
            } else {
                graticule(o.x + 68, ly + 4, o.x + w - 8, ly + lane - volH - 2);
            }
            if (audio) {
                // volume: a thin slider the width of the wave, the live level as a hairline over it
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 4));
                ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 10.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
                // the volume is blue: the grab, the filled part, the live level
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(150 / 255.0f, 205 / 255.0f, 1.0f, 0.95f));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(190 / 255.0f, 225 / 255.0f, 1.0f, 1.0f));
                ImGui::SetCursorScreenPos(ImVec2(lx, ly + lane - volH + 6));
                ImGui::SetNextItemWidth(lw_);
                char vid[16]; snprintf(vid, sizeof vid, "##vol%d", z);
                float v = gZoneSlider[z];
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                if (ImGui::SliderFloat(vid, &v, 0.0f, 1.0f, "")) { gZoneSlider[z] = v; gEngine.params.zoneLevel[z].store(v); }
                if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s volume\nthe bright line inside is the live signal", kZoneNames[z]);
                {
                    // filled to the volume; the live signal is one bright line along the strip's floor
                    ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
                    dl->AddRectFilled(ImVec2(r0.x, r0.y), ImVec2(r0.x + (r1.x - r0.x) * v, r1.y), LB(0.18f), 6.0f);
                    float lv = std::min(1.0f, gEngine.meter[2 + z].load());
                    if (lv > 0.005f) dl->AddLine(ImVec2(r0.x + 4, r1.y - 2.5f), ImVec2(r0.x + 4 + (r1.x - r0.x - 8) * lv, r1.y - 2.5f), LB(0.85f), 2.0f);
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(3);
                // the volume as a number, right of the header row
                char vt[8]; snprintf(vt, sizeof vt, "%.0f", v * 100);
                ImVec2 vts = ImGui::CalcTextSize(vt);
                dl->AddText(ImVec2(o.x + w - 12 - vts.x, ly + hdr / 2 - vts.y / 2 + 1), W(0.55f), vt);
                if (gFontSmall) ImGui::PopFont();
            }
            // ease: the zone's level over the last ~13 s, a slow blue line under
            // the wave — how the vibration swells in and backs off (breath,
            // swells, voids, the warm-up fade), which the scope is too fast to show
            {
                const int E = Engine::kEaseLen;
                int ew = gEngine.easeW.load(std::memory_order_relaxed);
                float emax = 0.02f;
                for (int i = 0; i < E; i++) emax = std::max(emax, gEngine.easeHist[z][i]);
                float ex0 = lx + 4, ex1 = o.x + w - 12;
                float eb = ly + lane - volH - 6;                       // baseline, just above the wave rect's floor
                float eh = (lane - volH - hdr - 12) * 0.5f;            // never above the centre line
                static ImVec2 ep[Engine::kEaseLen];
                for (int i = 0; i < E; i++) {
                    float v = gEngine.easeHist[z][(ew + i) % E] / emax;   // oldest → newest, left → right
                    float x = ex0 + (ex1 - ex0) * i / (float)(E - 1);
                    float yv = eb - eh * std::min(1.0f, v);
                    ep[i] = ImVec2(x, yv);
                    dl->AddLine(ImVec2(x, yv), ImVec2(x, eb), LB(0.06f), 1.0f);
                }
                dl->AddPolyline(ep, E, LB(0.14f), 0, 3.0f);
                dl->AddPolyline(ep, E, LB(0.55f), 0, 1.2f);
                if (!audio) {                                          // (the Audio page says it in the wave's tooltip)
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    const char* et = "ease  ·  13 s";
                    ImVec2 ets = ImGui::CalcTextSize(et);
                    dl->AddText(ImVec2(ex1 - ets.x, ly + 7), LB(0.30f), et);
                    if (gFontSmall) ImGui::PopFont();
                }
            }
            // auto-scale each ring to its own recent peak so every lane draws a full wave
            float gain = gScopeGain * 0.9f / std::max(peakOf(gEngine.vibScope[z]), 0.02f);
            trace(1 + z, gEngine.vibScope[z], lx + 4, o.x + w - 12, mid, amp, gain);
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            char hz[16]; snprintf(hz, sizeof hz, "%.0f Hz", gEngine.zoneHz[z].load());
            const ImVec2 nsz = ImGui::CalcTextSize(kZoneNames[z]);
            // Audio page: name then pitch on one line above the wave. Elsewhere: stacked in the left gutter.
            const ImVec2 npos = audio ? ImVec2(o.x + 56, ly + hdr / 2 - nsz.y / 2 + 1) : ImVec2(o.x + 12, mid - 13);      // Audio page: the form sits before the name
            dl->AddText(npos, W(0.80f), kZoneNames[z]);
            dl->AddText(audio ? ImVec2(npos.x + nsz.x + (layerFxActive(z) ? 22 : 10), npos.y) : ImVec2(o.x + 12, mid + 1), W(0.30f), hz);
            if (audio) {
                // the spherical harmonics of what is playing, as this channel gets them: the form seen from this
                // part of the body, before its name
                const bool zon = true;
                const float zlv = std::min(1.0f, gEngine.meter[2 + z].load());
                const float fxR = o.x + 29;
                drawZoneForm(dl, ImVec2(fxR, ly + hdr / 2 + 2), z, zlv, zon, 18.0f);
                if (ImGui::IsMouseHoveringRect(ImVec2(fxR - 18, ly), ImVec2(fxR + 18, ly + hdr)) && !ImGui::IsAnyItemActive())
                    ImGui::SetTooltip("the form of the sound as %s faces it: a sum of spherical harmonics,\none degree for each band of what is playing. Where it swells\ntowards this part of the body the surface comes forward.", kZoneNames[z]);
                // the name opens the layer's effects row; a blue dot marks a
                // layer that has been singled out (any effect off its default)
                if (layerFxActive(z)) dl->AddCircleFilled(ImVec2(npos.x + nsz.x + 9, npos.y + nsz.y * 0.5f), 2.5f, LB(0.85f));
                ImGui::SetCursorScreenPos(ImVec2(o.x + 4, ly));
                char nid[16]; snprintf(nid, sizeof nid, "##lane%d", z);
                if (ImGui::InvisibleButton(nid, ImVec2(std::max(120.0f, w * 0.45f), hdr))) gLaneFx[z] = !gLaneFx[z];
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(fxOpen ? "close the layer effects" : "layer effects: tone · drive · pulse\n(kept across presets)");
            }
            if (gFontSmall) ImGui::PopFont();
            if (fxOpen) {
                // TONE · DRIVE · PULSE: three thin sliders across the wave's width
                float fy = ly + lane + 2;
                dl->AddLine(ImVec2(lx, fy - 1), ImVec2(o.x + w - 8, fy - 1), W(0.05f), 1.0f);
                const float fx0 = lx + 4, fw = lw_ - 8, gap = fw < 420 ? 8 : 14;
                const float colW = (fw - 2 * gap) / 3.0f, labW = 44;
                struct FxDef { const char* name; std::atomic<float>* p; const char* tip; };
                FxDef defs[3] = {
                    {"TONE", &gEngine.params.zoneTone[z], "low-pass over this layer: left = only the deepest, right = open"},
                    {"DRIVE", &gEngine.params.zoneDrive[z], "soft saturation: louder, squarer"},
                    {"PULSE", &gEngine.params.zonePulse[z], "tremolo at the session's entrainment rate"},
                };
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 6.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(1, 1, 1, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(1, 1, 1, 1));
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                for (int k = 0; k < 3; k++) {
                    float x = fx0 + k * (colW + gap);
                    bool live = k == 0 ? defs[k].p->load() < 0.995f : defs[k].p->load() > 0.001f;
                    dl->AddText(ImVec2(x, fy + 8), W(live ? 0.75f : 0.32f), defs[k].name);
                    ImGui::SetCursorScreenPos(ImVec2(x + labW, fy + 9));
                    ImGui::SetNextItemWidth(colW - labW);
                    char sid[24]; snprintf(sid, sizeof sid, "##lfx%d_%d", z, k);
                    float v = defs[k].p->load();
                    if (ImGui::SliderFloat(sid, &v, 0.0f, 1.0f, "")) { defs[k].p->store(v); saveLayerFx(); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", defs[k].tip);
                    ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
                    dl->AddRectFilled(ImVec2(r0.x, r0.y), ImVec2(r0.x + (r1.x - r0.x) * v, r1.y), W(0.14f), 4.0f);
                }
                if (gFontSmall) ImGui::PopFont();
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(3);
            }
            ly += laneH + laneGap;
        }
        y = ly - laneGap + 8;
        } // the rings
        if (audio && part != 2 && part != 3) {
            // engine parameters: a grid of label · value bar · live line, five
            // across in a wide column and three across in a side card
            const float colGap = 18;
            const int nc = w < 340.0f ? 2 : w < 520.0f ? 3 : 5;
            float px = o.x, pw = w;
            float colW = (pw - (nc - 1) * colGap) / (float)nc - (nc < 5 ? 16 : 10);
            float rowH = 52;
            float paramsY = y + (part == 1 || part == 4 ? 0 : 18);     // below the lanes: scroll down to it
            const int cells = 14;                         // the parameters fill the grid in reading order
            auto gx = [&](int i) { return px + (i % nc) * (colW + 10 + colGap); };
            auto gy = [&](int i) { return paramsY + (i / nc) * rowH; };
            miniParam("Intensity", gEngine.params.intensity, gx(0), gy(0), colW, gEngine.liveIntensity.load());
            miniParam("Balance", gBalance, gx(1), gy(1), colW, gEngine.liveBalance.load());
            miniParam("Pulse", gEngine.params.pulseSync, gx(2), gy(2), colW, gEngine.livePulse.load());
            miniParam("Flow", gEngine.params.bodyFlow, gx(3), gy(3), colW, gEngine.liveFlow.load());
            miniParam("Warmth", gEngine.params.waveWarmth, gx(4), gy(4), colW, gEngine.liveWarmth.load());
            miniParam("Depth", gEngine.params.subDepth, gx(5), gy(5), colW, gEngine.liveDepth.load());
            miniParam("Breath", gEngine.params.breath, gx(6), gy(6), colW, 1.0f - gEngine.breathNow.load());
            miniParam("Dynamics", gEngine.params.dynamics, gx(7), gy(7), colW, gEngine.liveDyn.load());
            miniParam("Void", gEngine.params.voidAmt, gx(8), gy(8), colW, gEngine.voidNow.load());
            miniParam("Lift", gEngine.params.lift, gx(9), gy(9), colW, gEngine.liveLift.load());
            float bal = gBalance.load();
            gEngine.params.uplift.store(bal);
            gEngine.params.grounding.store(1.0f - bal);
            // over everything: the bed swells and eases a little with the music's momentum
            miniParam("Momentum", gEngine.params.momentum, gx(10), gy(10), colW, 0.5f + 0.5f * gOut.momentumNow.load());
            miniParam("Punch", gEngine.params.punch, gx(11), gy(11), colW, std::min(1.0f, gOut.punchNow.load() / 1.5f));
            miniParam("Club", gEngine.params.club, gx(12), gy(12), colW, gOut.clubNow.load());
            miniParam("Smooth", gEngine.params.clubSmooth, gx(13), gy(13), colW, gOut.clubNow.load());
            y = paramsY + ((cells + nc - 1) / nc) * rowH + 16;
            y += drawSweep(px, y + 6, pw) + 10;
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x, y));
    ImGui::Dummy(ImVec2(w, 1));
}

// ── shader thumbnails: every shader rendered once to a small still, kept on
// disk (Application Support/AVA OS/thumbs/<id>.rgb) so the gallery is
// instant from the second launch on. Cooking happens in a host of its own while
// the gallery is open; the visual that is on is not touched. ──
static const int kThumbW = 192, kThumbH = 108;
static std::unordered_map<int, GLuint> gThumbTex;   // shader id → GL texture
static std::set<int> gThumbMissing;                 // ids with no thumb on disk
static std::string thumbPath(int id) {
    std::string dir = appSupportFile("thumbs");
#ifndef _WIN32
    mkdir(dir.c_str(), 0755);
#endif
    return dir + "/" + std::to_string(id) + ".rgb";
}
static GLuint uploadThumb(const unsigned char* rgb) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // the library is black and white, like every visual until it is given colour
    // (the file on disk keeps the colours)
    std::vector<unsigned char> grey((size_t)kThumbW * kThumbH * 3);
    for (size_t i = 0; i < grey.size(); i += 3)
        grey[i] = grey[i + 1] = grey[i + 2] = (unsigned char)(0.2126f * rgb[i] + 0.7152f * rgb[i + 1] + 0.0722f * rgb[i + 2]);
    rgb = grey.data();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, kThumbW, kThumbH, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}
static bool loadThumbFromDisk(int id) {
    FILE* f = fopen(thumbPath(id).c_str(), "rb");
    if (!f) return false;
    std::vector<unsigned char> rgb((size_t)kThumbW * kThumbH * 3);
    size_t n = fread(rgb.data(), 1, rgb.size(), f);
    fclose(f);
    if (n != rgb.size()) return false;
    gThumbTex[id] = uploadThumb(rgb.data());
    return true;
}
// box-filter the live output down to the thumb, save it, upload it
static ShaderHost gCook;      // the previews are made in here: never the picture on the bed's glass or the projector
static void makeThumbFromOutput(int id) {
    std::vector<unsigned char> rgba;
    if (!gCook.readOutput(rgba)) return;
    const int W = gCook.renderW, H = gCook.renderH;
    std::vector<unsigned char> rgb((size_t)kThumbW * kThumbH * 3);
    for (int y = 0; y < kThumbH; y++) {
        int y0 = y * H / kThumbH, y1 = std::max(y0 + 1, (y + 1) * H / kThumbH);
        for (int x = 0; x < kThumbW; x++) {
            int x0 = x * W / kThumbW, x1 = std::max(x0 + 1, (x + 1) * W / kThumbW);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const unsigned char* px = &rgba[((size_t)yy * W + xx) * 4];
                    r += px[0]; g += px[1]; b += px[2]; n++;
                }
            unsigned char* o = &rgb[((size_t)y * kThumbW + x) * 3];
            o[0] = (unsigned char)(r / n); o[1] = (unsigned char)(g / n); o[2] = (unsigned char)(b / n);
        }
    }
    if (FILE* f = fopen(thumbPath(id).c_str(), "wb")) { fwrite(rgb.data(), 1, rgb.size(), f); fclose(f); }
    if (gThumbTex.count(id)) glDeleteTextures(1, &gThumbTex[id]);
    gThumbTex[id] = uploadThumb(rgb.data());
    gThumbMissing.erase(id);
}
// one step of cooking per frame; returns how many are still missing
static int cookThumbnails() {
    const auto& ents = gShaders.entries();
    // first pass: pull whatever is already on disk
    static bool scanned = false;
    if (!scanned) {
        scanned = true;
        for (const auto& e : ents)
            if (!gThumbTex.count(e.id) && !loadThumbFromDisk(e.id)) gThumbMissing.insert(e.id);
    }
    auto nextMissing = [&]() -> int {
        for (int i = 0; i < (int)ents.size(); i++)
            if (gThumbMissing.count(ents[i].id) && !gDeletedShaders.count(ents[i].id)) return i;
        return -1;
    };
    const int nx = nextMissing();
    if (nx < 0) { if (gCook.currentIndex() >= 0) gCook.unload(); return 0; }
    // A new Mac has every preview still to make, a few hundred of them. They used to be drawn in the live
    // host, so opening Visual flicked through the whole library on the glass and the projector. Now the
    // visual that is on stays on. One preview every few frames, so the window keeps answering.
    static int wait = 0;
    if (++wait < 4) return (int)gThumbMissing.size();
    wait = 0;
    if (gCook.entries().empty()) gCook.loadLibrary(shaderLibraryDir());
    int at = -1;
    for (int i = 0; i < (int)gCook.entries().size(); i++) if (gCook.entries()[i].id == ents[nx].id) { at = i; break; }
    if (at >= 0 && gCook.load(at)) {
        AudioUniforms au;
        au.level = 0.6f; au.bass = 0.7f; au.mid = 0.5f; au.high = 0.4f; au.sub = 0.6f; au.lowMid = 0.5f; au.onset = 0.3f; au.bpm = 120;
        for (int k = 0; k < 6; k++) gCook.render(4.0f + k * 0.03f, au, 0.5f, 0.5f, 0.0f);
        makeThumbFromOutput(ents[nx].id);
    }
    gThumbMissing.erase(ents[nx].id);      // made, or it does not compile here: not tried again until the next launch
    return (int)gThumbMissing.size();
}

// ── SHADERS: the live one previewed in the centre; a gallery of stills;
//    its parameters. Hover a tile for its × ; right-click also deletes. ──
// ── videos in the visual library: your own files, played silently between an in and an out point ──
#ifndef __APPLE__      // Mac only for now: elsewhere a video never opens
bool VideoSrc::open(const std::string&) { err = "videos need the Mac version"; return false; }
void VideoSrc::close() {}
void VideoSrc::update() {}
double VideoSrc::pos() const { return 0; }
void VideoSrc::seek(double) {}
void VideoSrc::setPaused(bool) {}
bool videoStill(const std::string&, double, int, int, std::vector<unsigned char>&, double*) { return false; }
#endif
struct VidItem { std::string path, name; double in = 0, out = 0, dur = 0; bool loop = true; GLuint thumb = 0; bool missing = false; };
static std::vector<VidItem> gVids;
static int gVidSel = -1;            // the video that is the visual right now, -1 none
static VideoSrc gVid;
static std::string gVidErr;
static void saveVids() {
    if (FILE* f = fopen(appSupportFile("videos.txt").c_str(), "w")) {
        for (const VidItem& v : gVids) fprintf(f, "%s|%.3f|%.3f|%d\n", v.path.c_str(), v.in, v.out, v.loop ? 1 : 0);
        fclose(f);
    }
}
static void vidThumb(VidItem& v) {
    std::vector<unsigned char> rgb; double d = 0;
    if (v.thumb) { glDeleteTextures(1, &v.thumb); v.thumb = 0; }
    if (videoStill(v.path, v.in + 0.05, kThumbW, kThumbH, rgb, &d)) { v.thumb = uploadThumb(rgb.data()); v.missing = false; }
    else v.missing = true;
    if (d > 0) { v.dur = d; if (v.out <= 0 || v.out > d) v.out = d; }
}
static void loadVids() {
    static bool done = false; if (done) return; done = true;
    if (FILE* f = fopen(appSupportFile("videos.txt").c_str(), "r")) {
        char line[2048];
        while (fgets(line, sizeof line, f)) {
            char* a = strchr(line, '|'); if (!a) continue; *a++ = 0;
            VidItem v; v.path = line; int lp = 1;
            sscanf(a, "%lf|%lf|%d", &v.in, &v.out, &lp); v.loop = lp != 0;
            size_t sl = v.path.find_last_of('/'); v.name = sl == std::string::npos ? v.path : v.path.substr(sl + 1);
            size_t dt = v.name.find_last_of('.'); if (dt != std::string::npos && dt > 0) v.name.resize(dt);
            vidThumb(v);
            gVids.push_back(v);
        }
        fclose(f);
    }
}
static void vidStop() { gVid.close(); gShaders.endExternal(); gVidSel = -1; }
static void vidChoose(int i) {
    if (i < 0 || i >= (int)gVids.size()) return;
    gShaders.unload();
    VidItem& v = gVids[i];
    gVid.inSec = v.in; gVid.outSec = v.out; gVid.loop = v.loop;
    if (!gVid.open(v.path)) { gVidErr = v.name + ": " + gVid.err; vidStop(); return; }
    gVidErr.clear();
    v.dur = gVid.duration; v.in = gVid.inSec; v.out = gVid.outSec;
    gVidSel = i;
}
static int vidAdd(const std::string& path) {
    for (int i = 0; i < (int)gVids.size(); i++) if (gVids[i].path == path) return i;
    VidItem v; v.path = path;
    size_t sl = path.find_last_of('/'); v.name = sl == std::string::npos ? path : path.substr(sl + 1);
    size_t dt = v.name.find_last_of('.'); if (dt != std::string::npos && dt > 0) v.name.resize(dt);
    vidThumb(v);
    if (v.missing) { gVidErr = v.name + ": this file has no picture the Mac can play"; return -1; }
    gVids.push_back(v); saveVids();
    return (int)gVids.size() - 1;
}
// once a frame: the chosen video's newest picture becomes the visual (through the same look as every visual)
static void vidFrame() {
    if (gVidSel < 0) return;
    if (gShaders.currentIndex() >= 0) { vidStop(); return; }      // a shader was chosen instead
    gVid.update();
    gShaders.showTexture(gVid.texture(), gVid.w, gVid.h);
}
static int gGalleryForce = -1;   // -1: the library opens and folds by itself. 1 / 0: held open / shut (the side cards)
static void drawShadersBody(float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    (void)o;
    int cooking = cookThumbnails();
    // the gallery folds away once a shader is chosen so its parameters get
    // the room; the header row reopens it
    bool galleryHeld = gGalleryForce > 0;
    bool& galleryOpen = gGalleryForce >= 0 ? galleryHeld : gGalleryOpen;
    static bool wasActive = false;
    if (gGalleryForce < 0 && gShaders.active() && !wasActive) galleryOpen = false;
    wasActive = gShaders.active();
    static char filter[64] = "";
    if (galleryOpen) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##f", "search", filter, sizeof(filter));
    }
    auto lower = [](std::string s) { for (auto& c : s) c = (char)tolower(c); return s; };
    std::string f = lower(filter);
    float availH = ImGui::GetContentRegionAvail().y;
    float listH = !galleryOpen ? 1.0f : std::max(220.0f, availH - 48.0f);
    if (galleryOpen) {
    ImGui::BeginChild("##list", ImVec2(-1, listH), false);
    dl = ImGui::GetWindowDrawList();
    const int cols = 3;
    const float gap = 8, tileW = std::floor((w - 12 - (cols - 1) * gap) / cols);
    const float imgH = std::floor(tileW * 9.0f / 16.0f), tileH = imgH + 26;
    int col = 0;
    int deleteId = -1;
    ImVec2 tileAt(0, 0);        // where the last tile was drawn
    auto tile = [&](const char* id, const char* title, bool sel, int shaderId) -> bool {
        if (col > 0) ImGui::SameLine(0, gap);
        ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + tileW, p0.y + tileH);
        tileAt = p0;
        bool pressed = ImGui::InvisibleButton(id, ImVec2(tileW, tileH));
        bool h = ImGui::IsItemHovered();
        if (shaderId >= 0 && ImGui::BeginPopupContextItem(id)) {
            if (ImGui::Selectable("Delete")) deleteId = shaderId;
            ImGui::EndPopup();
        }
        dl->AddRectFilled(p0, p1, sel ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, h ? 16 : 8), 9);
        // the still
        ImVec2 i0(p0.x + 4, p0.y + 4), i1(p0.x + tileW - 4, p0.y + 4 + imgH - 4);
        auto it = shaderId >= 0 ? gThumbTex.find(shaderId) : gThumbTex.end();
        if (it != gThumbTex.end())
            dl->AddImageRounded((ImTextureID)(intptr_t)it->second, i0, i1, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 7);
        else
            dl->AddRectFilled(i0, i1, IM_COL32(0, 0, 0, 255), 7);
        if (sel) dl->AddRect(p0, p1, IM_COL32(255, 255, 255, 110), 9);
        // title under it
        dl->PushClipRect(p0, p1, true);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(p0.x + 8, p1.y - 20), W(sel ? 0.97f : (h ? 0.9f : 0.7f)), title);
        if (gFontSmall) ImGui::PopFont();
        dl->PopClipRect();
        // × in the corner while hovered: delete without the menu
        if (h && shaderId >= 0) {
            ImVec2 xc(p1.x - 14, p0.y + 14);
            // a hit-test, not a button: a button here would move the layout cursor
            // and the next tile would land on this row (the pile-up while scrolling)
            bool xh = ImGui::IsMouseHoveringRect(ImVec2(xc.x - 10, xc.y - 10), ImVec2(xc.x + 10, xc.y + 10));
            if (xh && ImGui::IsMouseReleased(0)) { deleteId = shaderId; pressed = false; }
            dl->AddCircleFilled(xc, 9, IM_COL32(0, 0, 0, xh ? 230 : 160));
            dl->AddLine(ImVec2(xc.x - 3.5f, xc.y - 3.5f), ImVec2(xc.x + 3.5f, xc.y + 3.5f), W(xh ? 1.0f : 0.8f), 1.5f);
            dl->AddLine(ImVec2(xc.x - 3.5f, xc.y + 3.5f), ImVec2(xc.x + 3.5f, xc.y - 3.5f), W(xh ? 1.0f : 0.8f), 1.5f);
            if (xh) { ImGui::SetTooltip("delete"); pressed = false; }
        }
        col = (col + 1) % cols;
        if (col == 0) ImGui::Dummy(ImVec2(0, gap - 4));
        return pressed;
    };
    if (tile("##none", "None", !gShaders.active(), -1)) { vidStop(); gShaders.unload(); }
    {   // your videos, and the tile that adds one
        loadVids();
        int removeVid = -1;
        for (int i = 0; i < (int)gVids.size(); i++) {
            VidItem& v = gVids[i];
            if (!f.empty() && lower(v.name).find(f) == std::string::npos) continue;
            char id[24]; snprintf(id, sizeof id, "##vid%d", i);
            const bool sel = i == gVidSel;
            const bool pressed = tile(id, v.name.c_str(), sel, -1);
            const ImVec2 p0 = tileAt, p1(p0.x + tileW, p0.y + tileH);
            const ImVec2 i0(p0.x + 4, p0.y + 4), i1(p0.x + tileW - 4, p0.y + imgH);
            if (v.thumb) dl->AddImageRounded((ImTextureID)(intptr_t)v.thumb, i0, i1, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 7);
            // a small play mark: this one is a video
            dl->AddCircleFilled(ImVec2(i0.x + 13, i1.y - 13), 9, IM_COL32(0, 0, 0, 170));
            dl->AddTriangleFilled(ImVec2(i0.x + 10.5f, i1.y - 17.5f), ImVec2(i0.x + 10.5f, i1.y - 8.5f), ImVec2(i0.x + 18, i1.y - 13), W(0.95f));
            const bool hv = ImGui::IsMouseHoveringRect(p0, p1);
            bool xh = false;
            if (hv) {
                const ImVec2 xc(p1.x - 14, p0.y + 14);
                xh = ImGui::IsMouseHoveringRect(ImVec2(xc.x - 10, xc.y - 10), ImVec2(xc.x + 10, xc.y + 10));
                dl->AddCircleFilled(xc, 9, IM_COL32(0, 0, 0, xh ? 230 : 160));
                dl->AddLine(ImVec2(xc.x - 3.5f, xc.y - 3.5f), ImVec2(xc.x + 3.5f, xc.y + 3.5f), W(xh ? 1.0f : 0.8f), 1.5f);
                dl->AddLine(ImVec2(xc.x - 3.5f, xc.y + 3.5f), ImVec2(xc.x + 3.5f, xc.y - 3.5f), W(xh ? 1.0f : 0.8f), 1.5f);
                if (xh) { ImGui::SetTooltip("take it out of the library (the file stays where it is)"); if (ImGui::IsMouseReleased(0)) removeVid = i; }
                else if (v.missing) ImGui::SetTooltip("the file is no longer at\n%s", v.path.c_str());
            }
            if (pressed && !xh && !sel) vidChoose(i);
        }
        if (removeVid >= 0) {
            if (gVidSel == removeVid) vidStop(); else if (gVidSel > removeVid) gVidSel--;
            if (gVids[removeVid].thumb) glDeleteTextures(1, &gVids[removeVid].thumb);
            gVids.erase(gVids.begin() + removeVid); saveVids();
        }
        if (f.empty()) {
            const bool pressed = tile("##addvid", "Add a video", false, -1);
            const ImVec2 p0 = tileAt;
            const ImVec2 c(p0.x + tileW / 2, p0.y + 4 + (imgH - 4) / 2);
            dl->AddLine(ImVec2(c.x - 9, c.y), ImVec2(c.x + 9, c.y), W(0.85f), 1.8f);
            dl->AddLine(ImVec2(c.x, c.y - 9), ImVec2(c.x, c.y + 9), W(0.85f), 1.8f);
            if (ImGui::IsMouseHoveringRect(p0, ImVec2(p0.x + tileW, p0.y + tileH))) ImGui::SetTooltip("add a video file of your own (MP4, MOV): it plays as a visual, without its sound");
            if (pressed) {
                const std::string path = pickVideoFileDialog("Add a video");
                if (!path.empty()) { const int i = vidAdd(path); if (i >= 0) vidChoose(i); }
            }
        }
    }
    int hidden = 0;
    for (int i = 0; i < (int)gShaders.entries().size(); i++) {
        const auto& e = gShaders.entries()[i];
        if (gDeletedShaders.count(e.id)) { hidden++; continue; }
        if (!f.empty() && lower(e.title).find(f) == std::string::npos) continue;
        char id[24]; snprintf(id, sizeof id, "##sh%d", i);
        bool sel = i == gShaders.currentIndex();
        if (tile(id, e.title.c_str(), sel, e.id) && !sel) {
            if (!gShaders.load(i))
                printf("shader load failed [%s]: %s\n", e.title.c_str(), gShaders.lastError.c_str());
        }
    }
    if (col != 0) ImGui::NewLine();
    if (hidden > 0) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%d deleted", hidden);
        ImGui::SameLine();
        if (ImGui::SmallButton("Restore all")) { gDeletedShaders.clear(); saveDeletedShaders(); }
        if (gFontSmall) ImGui::PopFont();
    }
    ImGui::EndChild();
    if (deleteId >= 0) {
        if (gShaders.active() && gShaders.currentIndex() >= 0 &&
            gShaders.entries()[gShaders.currentIndex()].id == deleteId) gShaders.unload();
        gDeletedShaders.insert(deleteId);
        saveDeletedShaders();
    }
    if (cooking > 0) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("making previews  ·  %d to go", cooking);
        if (gFontSmall) ImGui::PopFont();
    }
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    ImGui::TextDisabled("hover a tile for its ×  ·  right-click also deletes");
    if (gFontSmall) ImGui::PopFont();
    } // galleryOpen
    if (gShaders.active() && !galleryOpen) {
        std::string lastGroup = "\x01";
        auto rowLabel = [](const std::string& l) {
            ImGui::TextColored(ImVec4(1, 1, 1, 0.72f), "%s", l.c_str());
        };
        // anything about speed or movement comes first, under MOTION, so a
        // shader that starts out wild can be calmed before anything else
        auto isMotion = [](const ShaderParam& p) {
            std::string t = p.name + " " + p.label;
            for (auto& ch : t) ch = (char)tolower(ch);
            static const char* keys[] = {"speed", "rate", "veloc", "motion", "move", "tempo", "freq", "spin", "rotat",
                                         "flow", "drift", "pace", "time", "anim", "pulse", "swirl", "scroll", "wobble", "shake", "turb"};
            for (const char* k : keys) if (t.find(k) != std::string::npos) return true;
            return false;
        };
        std::vector<ShaderParam*> order;
        for (auto& p : gShaders.params()) if (isMotion(p)) order.push_back(&p);
        for (auto& p : gShaders.params()) if (!isMotion(p)) order.push_back(&p);
        size_t nMotion = 0;
        for (auto* q : order) { if (isMotion(*q)) nMotion++; else break; }
        for (size_t oi = 0; oi < order.size(); oi++) {
            auto& p = *order[oi];
            std::string grp = oi < nMotion ? std::string("MOTION") : p.group;
            if (grp != lastGroup) {
                lastGroup = grp;
                if (!grp.empty()) {
                    ImGui::Dummy(ImVec2(0, 6));
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    ImGui::TextDisabled("%s", grp.c_str());
                    if (gFontSmall) ImGui::PopFont();
                }
            }
            ImGui::PushID(p.name.c_str());
            switch (p.type) {
                case ShaderParam::Float:
                case ShaderParam::Event:
                    rowLabel(p.label);
                    ImGui::SetNextItemWidth(-1);
                    ImGui::SliderFloat("##v", &p.cur[0], p.minV, p.maxV, "%.2f");
                    break;
                case ShaderParam::Bool: {
                    bool b = p.cur[0] > 0.5f;
                    if (ImGui::Checkbox(p.label.c_str(), &b)) p.cur[0] = b ? 1.f : 0.f;
                    break;
                }
                case ShaderParam::Long: {
                    rowLabel(p.label);
                    int cur = (int)p.cur[0];
                    std::string preview = std::to_string(cur);
                    for (size_t k = 0; k < p.values.size(); k++)
                        if (p.values[k] == cur && k < p.labels.size()) preview = p.labels[k];
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::BeginCombo("##c", preview.c_str())) {
                        for (size_t k = 0; k < p.values.size(); k++) {
                            std::string l = k < p.labels.size() ? p.labels[k]
                                            : std::to_string(p.values[k]);
                            if (ImGui::Selectable(l.c_str(), p.values[k] == cur))
                                p.cur[0] = (float)p.values[k];
                        }
                        ImGui::EndCombo();
                    }
                    break;
                }
                case ShaderParam::Color:
                    rowLabel(p.label);
                    ImGui::SetNextItemWidth(-1);
                    ImGui::ColorEdit4("##col", p.cur, ImGuiColorEditFlags_Float);
                    break;
                case ShaderParam::Point2D:
                    rowLabel(p.label);
                    ImGui::SetNextItemWidth(-1);
                    ImGui::DragFloat2("##pt", p.cur, 0.005f);
                    break;
                case ShaderParam::Image:
                    break;
                case ShaderParam::Text: {
                    rowLabel(p.label);
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s", p.text.c_str());
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::InputText("##t", buf, sizeof(buf)))
                        p.text = buf;
                    break;
                }
            }
            ImGui::PopID();
        }
        if (gShaders.params().empty()) {
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            ImGui::TextDisabled("this visual has no controls of its own");
            if (gFontSmall) ImGui::PopFont();
        }
    }
}

// ── DISPLAY: the picture, centred, and two buttons ──
static void closeProjectors(GLFWwindow* win) {
    for (auto* e : gExtWins) glfwDestroyWindow(e);
    gExtWins.clear();
    glfwMakeContextCurrent(win);
}
static void drawDisplayBody(GLFWwindow* win, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    (void)dl; (void)o;
    const float lw = 130;
    auto row = [&](const char* t) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%s", t);
        if (gFontSmall) ImGui::PopFont();
        ImGui::SameLine(lw);
    };
    row("VIGNETTE");
    ImGui::SetNextItemWidth(w - lw);
    ImGui::SliderFloat("##edgefade", &gEdgeFade, 0.0f, 1.0f, "%.2f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("a dark edge around the picture on every projector");
    if (gCircleBed) {
        row("BED");
        if (ImGui::Checkbox("Transducer lights over the picture", &gVisLights))
            if (FILE* f = fopen(appSupportFile("vis_lights.txt").c_str(), "w")) { fprintf(f, "%d\n", gVisLights ? 1 : 0); fclose(f); }
    } else {
    row("OCTAGON");
        static const char* styles[3] = {"Filled", "Outline", "Hidden"};
        for (int k = 0; k < 3; k++) {
            if (k) ImGui::SameLine();
            bool on = gOctStyle == k;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button(styles[k])) gOctStyle = k;
            if (on) ImGui::PopStyleColor();
        }
    }
    row("WINDOW");
    if (ImGui::Button(gMini ? "Back to viewport" : "Mini window")) setMini(win, !gMini);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(gMini ? "the full window again" : "a small octagon that floats over Spotify, Ableton, anything");
    // ── projectors: one output window per screen, as many as you have ──
    row("PROJECTORS");
    {
        int mcount = 0;
        GLFWmonitor** mons = glfwGetMonitors(&mcount);
        GLFWmonitor* mainMon = glfwGetPrimaryMonitor();
        ImGui::BeginGroup();
        for (int m = 0; m < mcount; m++) {
            const GLFWvidmode* mode = glfwGetVideoMode(mons[m]);
            // is there already an output on this screen?
            int have = -1;
            for (int i = 0; i < (int)gExtWins.size(); i++) if (glfwGetWindowMonitor(gExtWins[i]) == mons[m]) have = i;
            char row[160];
            snprintf(row, sizeof(row), "%s  ·  %dx%d%s", glfwGetMonitorName(mons[m]), mode->width, mode->height,
                     mons[m] == mainMon ? "  (this screen)" : "");
            ImGui::PushID(m);
            bool on = have >= 0;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
            if (ImGui::Button(on ? "ON" : "OFF", ImVec2(52, 0))) {
                if (on) { glfwDestroyWindow(gExtWins[have]); gExtWins.erase(gExtWins.begin() + have); glfwMakeContextCurrent(win); }
                else {
                    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
                    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
                    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
                    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
                    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
                    GLFWwindow* e = glfwCreateWindow(mode->width, mode->height, "AVA Output", mons[m], win);
                    if (e) {
                        glfwMakeContextCurrent(e);
                        glfwSwapInterval(0);
                        glfwMakeContextCurrent(win);
                        gExtWins.push_back(e);
                    }
                }
            }
            if (on) ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1, 1, 1, on ? 0.9f : 0.5f), "%s", row);
            ImGui::PopID();
        }
        if (!gExtWins.empty()) { if (ImGui::Button("Close all outputs")) closeProjectors(win); }
        ImGui::EndGroup();
    }
}

// ── What a visual hears. Raw analysis is twitchy: every band is followed with
// a quick rise and a slow fall (the house 10 ms / 500 ms feel, a touch softer
// on the rise), quiet movement is turned down more than loud, and the depth
// always arrives gradually: a new visual, or music after silence, starts at
// about a third and grows to full over ~25 s. Easy first, intense later.
struct VisAudio {
    float v[7] = {0, 0, 0, 0, 0, 0, 0};   // level bass mid high sub lowMid onset, followed
    float ramp = 0;                        // 0..1, how far the depth has opened
    int lastIdx = -2;
    float energy = 0;                      // one number for "how hard is the music going", 0..1
    float depth = 0;
};
static VisAudio gVA;
static void conditionVisualAudio(AudioUniforms& au, float dt) {
    float raw[7] = {au.level, au.bass, au.mid, au.high, au.sub, au.lowMid, au.onset};
    int ci = gShaders.currentIndex();
    if (ci != gVA.lastIdx) { gVA.lastIdx = ci; gVA.ramp = 0; }
    if (raw[0] > 0.02f) gVA.ramp = std::min(1.0f, gVA.ramp + dt / 25.0f);
    else gVA.ramp = std::max(0.0f, gVA.ramp - dt / 8.0f);            // silence: it will start easy again
    const float ease = gVA.ramp * gVA.ramp * (3.0f - 2.0f * gVA.ramp);
    gVA.depth = 0.32f + 0.68f * ease;
    float out[7];
    for (int i = 0; i < 7; i++) {
        float x = std::min(1.5f, std::max(0.0f, raw[i]));
        float tau = x > gVA.v[i] ? (i == 6 ? 0.02f : 0.09f) : (i == 6 ? 0.32f : 0.55f);
        gVA.v[i] += (x - gVA.v[i]) * (1.0f - std::exp(-dt / tau));
        float v = gVA.v[i];
        out[i] = v * (0.50f + 0.50f * std::min(1.0f, v)) * gVA.depth;   // small movements count for less
    }
    gVA.energy = std::min(1.0f, 0.65f * out[0] + 0.55f * out[1]);
    const float rx = gShaderReact;
    au.level = out[0] * rx; au.bass = out[1] * rx; au.mid = out[2] * rx; au.high = out[3] * rx;
    au.sub = out[4] * rx; au.lowMid = out[5] * rx; au.onset = out[6] * rx * 0.7f;
}

// ── The four axes. As in ShaderClaw3 / the Visual Lab, a visual's own controls
// are mapped the moment it loads, a different set for each visual:
//   X, Y   two controls you move together on the grid
//   DEPTH  a third (zoom or size when the visual has one); the scroll wheel
//   SOUND  an intensity control the music pushes, as hard as you allow
// The pick is automatic and can be changed per visual (visual_axes.txt).
struct VisAxes {
    int shaderId = -1; size_t nParams = 0;
    int ax[4] = {-1, -1, -1, -1};       // x y depth sound: index into params(), -1 none
    int look = -1;
    float eBase = 0;                    // the sound control's own resting value
    float sound = 0.35f;                // how hard the music pushes it
    float life = 0.30f;                 // how far ACROSS and UP wander by themselves with the music
    float off[2] = {0, 0};              // what the wander is adding right now (in the control's own units)
    float ph[2] = {0, 0};               // the wander's clocks: they only run while there is sound
};
static VisAxes gAx;
static std::map<int, std::array<std::string, 4>> gAxSaved;   // per visual: "*" automatic, "-" none, else a control's name
static bool gAxLoaded = false;
static void saveVisAxes() {
    if (FILE* f = fopen(appSupportFile("visual_axes.txt").c_str(), "w")) {
        for (auto& kv : gAxSaved) fprintf(f, "%d %s %s %s %s\n", kv.first, kv.second[0].c_str(), kv.second[1].c_str(), kv.second[2].c_str(), kv.second[3].c_str());
        fclose(f);
    }
}
static void pickVisAxes() {
    auto& ps = gShaders.params();
    gAx.ax[0] = gAx.ax[1] = gAx.ax[2] = gAx.ax[3] = -1; gAx.look = -1;
    gAx.off[0] = gAx.off[1] = 0;
    const auto IC = std::regex::icase | std::regex::ECMAScript;
    static const std::regex SKIP(R"(speed|rate|tempo|spin|scroll|tumble|wander|cycle|period|audio|react|response|quality|res$|iters|loops|layers|count|steps|march|sim|seed|dynamics|time|loop|cols|rows|opacity|alpha|fade|mix$|^(drift|breath|sway|grain|grainamt|vignette|invert|brightness|exposure|contrast|trail|trailamt|decay|damping|backamt|fog|haze)$)", IC);
    static const std::regex HARD(R"(audio|react|response|quality|res$|iters|steps|march|sim|seed|opacity|alpha|time|period)", IC);
    static const std::regex XS[4] = {std::regex(R"(^cam(az|orbit$|yaw|angle|rot|x$))", IC), std::regex(R"(azim|yaw|^orbit$|orbitangle)", IC),
                                     std::regex(R"(^(light|sun|key)(az|angle|x$))", IC), std::regex(R"(^(angle|rotation|rotate|rot|pan|heading)$)", IC)};
    static const std::regex YS[3] = {std::regex(R"(^cam(pitch|height|el|tilt|y$))", IC), std::regex(R"(pitch|elev|^(sun|light|key)(el|height))", IC), std::regex(R"(^tilt$)", IC)};
    static const std::regex ZS[3] = {std::regex(R"(^(zoom|camdist|camdistance|fov|perspective|lens)$)", IC), std::regex(R"(zoom|scale$)", IC),
                                     std::regex(R"(size|radius|spread|depth|thickness|density|width)", IC)};
    static const std::regex ES(R"(glow|bloom|warp|turbul|distort|wobble|wiggle|pulse|chaos|shimmer|sparkle|colorboost|aberration|dispersion|iridescence|intensity|amplitude|amp$|strength|energy|kick|caustic|glint|sheen)", IC);
    static const std::regex LOOK(R"(palette|mode|style|look|scheme|theme|shape|pattern|preset|type|variant|color|material|scene)", IC);
    static const std::regex LOOKSKIP(R"(quality|res|iters|sim|count|layers|steps|audio|band|blend|march|aspect)", IC);
    std::vector<int> fl, spare;
    for (int i = 0; i < (int)ps.size(); i++) {
        if (ps[i].type != ShaderParam::Float || ps[i].maxV <= ps[i].minV) continue;
        if (!std::regex_search(ps[i].name, SKIP)) fl.push_back(i);
        else if (!std::regex_search(ps[i].name, HARD)) spare.push_back(i);
    }
    const unsigned seed = (unsigned)gAx.shaderId * 2654435761u;
    auto take = [&](int i) { fl.erase(std::remove(fl.begin(), fl.end(), i), fl.end()); spare.erase(std::remove(spare.begin(), spare.end(), i), spare.end()); return i; };
    auto byList = [&](const std::regex* re, int n) { for (int r = 0; r < n; r++) for (int i : fl) if (std::regex_search(ps[i].name, re[r])) return take(i); return -1; };
    auto anyOf = [&](std::vector<int> arr, unsigned salt) { return arr.empty() ? -1 : take(arr[(seed + salt * 7919u) % arr.size()]); };
    auto calm = [&]() { std::vector<int> o; for (int i : fl) if (!std::regex_search(ps[i].name, ES)) o.push_back(i); return o; };
    auto hot = [&]() { std::vector<int> o; for (int i : fl) if (std::regex_search(ps[i].name, ES)) o.push_back(i); return o; };
    auto first = [](std::initializer_list<int> c) { for (int v : c) if (v >= 0) return v; return -1; };
    int z = byList(ZS, 3);
    int e = anyOf(hot(), 1);
    int x = byList(XS, 4); if (x < 0) x = anyOf(calm(), 2); if (x < 0) x = anyOf(fl, 2); if (x < 0) x = anyOf(spare, 2);
    int y = byList(YS, 3); if (y < 0) y = anyOf(calm(), 3); if (y < 0) y = anyOf(fl, 3); if (y < 0) y = anyOf(spare, 3);
    if (z < 0) z = anyOf(calm(), 5); if (z < 0) z = anyOf(fl, 5); if (z < 0) z = anyOf(spare, 5);
    if (e < 0) e = anyOf(fl, 4);
    (void)first;
    gAx.ax[0] = x; gAx.ax[1] = y; gAx.ax[2] = z; gAx.ax[3] = e;
    for (int i = 0; i < (int)ps.size() && gAx.look < 0; i++)
        if (ps[i].type == ShaderParam::Long && ps[i].values.size() > 1 && std::regex_search(ps[i].name, LOOK) && !std::regex_search(ps[i].name, LOOKSKIP)) gAx.look = i;
    for (int i = 0; i < (int)ps.size() && gAx.look < 0; i++)
        if (ps[i].type == ShaderParam::Long && ps[i].values.size() > 1 && !std::regex_search(ps[i].name, LOOKSKIP)) gAx.look = i;
    // what was chosen by hand wins
    auto it = gAxSaved.find(gAx.shaderId);
    if (it != gAxSaved.end())
        for (int a = 0; a < 4; a++) {
            const std::string& nm = it->second[a];
            if (nm == "*") continue;
            if (nm == "-") { gAx.ax[a] = -1; continue; }
            for (int i = 0; i < (int)ps.size(); i++) if (ps[i].name == nm && ps[i].type == ShaderParam::Float) {
                for (int b = 0; b < 4; b++) if (b != a && gAx.ax[b] == i) gAx.ax[b] = -1;
                gAx.ax[a] = i;
            }
        }
    gAx.eBase = gAx.ax[3] >= 0 ? ps[gAx.ax[3]].cur[0] : 0.0f;
}
// once a frame while a visual is up: keep the pick current, and let the music push the sound control
static void updateVisAxes() {
    if (!gAxLoaded) {
        gAxLoaded = true;
        if (FILE* f = fopen(appSupportFile("visual_axes.txt").c_str(), "r")) {
            int id; char a[64], b[64], c[64], d[64];
            while (fscanf(f, "%d %63s %63s %63s %63s", &id, a, b, c, d) == 5) gAxSaved[id] = {a, b, c, d};
            fclose(f);
        }
    }
    if (!gShaders.active()) return;
    auto& ps = gShaders.params();
    int ci = gShaders.currentIndex();
    int id = ci >= 0 && ci < (int)gShaders.entries().size() ? gShaders.entries()[ci].id : -1;
    if (id != gAx.shaderId || ps.size() != gAx.nParams) { gAx.shaderId = id; gAx.nParams = ps.size(); pickVisAxes(); }
    int e = gAx.ax[3];
    if (e >= 0 && e < (int)ps.size()) {
        ShaderParam& q = ps[e];
        q.cur[0] = std::min(q.maxV, std::max(q.minV, gAx.eBase + (q.maxV - gAx.eBase) * gAx.sound * gVA.energy));
    }
    // a little life: ACROSS and UP wander around where they were put, as far as
    // LIFE allows. The music drives it: louder is wider and quicker, silence
    // brings both back to rest. Whatever else moves the control (the grid, a
    // slider, Reset) is kept: only the wander's own part is taken off and put back.
    {
        static double last = 0;
        const double now = ImGui::GetTime();
        const float dt = (float)std::min(0.1, std::max(0.0, now - last));
        if (now != last) {
            last = now;
            static float env = 0;
            env += (gVA.energy - env) * (1.0f - std::exp(-dt / 0.6f));
            const float sway[2] = {gVA.v[2] - gVA.v[3], gVA.v[1] - gVA.v[2]};   // mid against high, bass against mid
            for (int a = 0; a < 2; a++) {
                int i = gAx.ax[a];
                if (i < 0 || i >= (int)ps.size()) { gAx.off[a] = 0; continue; }
                ShaderParam& q = ps[i];
                const float range = q.maxV - q.minV;
                const float base = q.cur[0] - gAx.off[a];
                gAx.ph[a] += dt * (a == 0 ? 0.55f : 0.43f) * (0.25f + 1.6f * env);
                const float w = 0.62f * std::sin(gAx.ph[a]) + 0.38f * std::sin(gAx.ph[a] * 2.37f + (a ? 1.9f : 0.4f));
                const float want = gAx.life * range * env * (0.26f * w + 0.10f * std::max(-1.0f, std::min(1.0f, sway[a])));
                const float v = std::min(q.maxV, std::max(q.minV, base + want));
                q.cur[0] = v; gAx.off[a] = v - base;
            }
        }
    }
}
static float visAxisGet(int a) {
    auto& ps = gShaders.params(); int i = gAx.ax[a];
    if (i < 0 || i >= (int)ps.size()) return 0.5f;
    float v = a == 3 ? gAx.eBase : a < 2 ? ps[i].cur[0] - gAx.off[a] : ps[i].cur[0];
    return std::min(1.0f, std::max(0.0f, (v - ps[i].minV) / (ps[i].maxV - ps[i].minV)));
}
static void visAxisSet(int a, float n) {
    auto& ps = gShaders.params(); int i = gAx.ax[a];
    if (i < 0 || i >= (int)ps.size()) return;
    float v = ps[i].minV + std::min(1.0f, std::max(0.0f, n)) * (ps[i].maxV - ps[i].minV);
    if (a == 3) gAx.eBase = v; else ps[i].cur[0] = v;
    if (a < 2) gAx.off[a] = 0;
}
static const char* visAxisName(int a) {
    auto& ps = gShaders.params(); int i = gAx.ax[a];
    return (i < 0 || i >= (int)ps.size()) ? "nothing" : ps[i].label.c_str();
}
// ── Colour. Every visual is black and white until it is given colour: the
// host runs the picture through one look pass (ShaderHost::gradeSat /
// gradeTint), so this works for any shader. Remembered per visual
// (visual_colour.txt: id saturation r g b).
struct VisColour { float sat = 0.0f, tint[3] = {1, 1, 1}; };
static std::map<int, VisColour> gVisColSaved;
static int gVisColId = -2;
static void saveVisColour() {
    if (gVisColId < 0) return;
    VisColour c; c.sat = gShaders.gradeSat;
    for (int k = 0; k < 3; k++) c.tint[k] = gShaders.gradeTint[k];
    gVisColSaved[gVisColId] = c;
    if (FILE* f = fopen(appSupportFile("visual_colour.txt").c_str(), "w")) {
        for (auto& kv : gVisColSaved) fprintf(f, "%d %.3f %.3f %.3f %.3f\n", kv.first, kv.second.sat, kv.second.tint[0], kv.second.tint[1], kv.second.tint[2]);
        fclose(f);
    }
}
// once a frame: the visual on screen gets its own remembered colour, or black and white
static void updateVisColour() {
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (FILE* f = fopen(appSupportFile("visual_colour.txt").c_str(), "r")) {
            int id; VisColour c;
            while (fscanf(f, "%d %f %f %f %f", &id, &c.sat, &c.tint[0], &c.tint[1], &c.tint[2]) == 5) gVisColSaved[id] = c;
            fclose(f);
        }
    }
    if (!gShaders.active()) return;
    int ci = gShaders.currentIndex();
    int id = ci >= 0 && ci < (int)gShaders.entries().size() ? gShaders.entries()[ci].id : -1;
    if (id == gVisColId) return;
    gVisColId = id;
    auto it = gVisColSaved.find(id);
    VisColour c = it != gVisColSaved.end() ? it->second : VisColour();
    gShaders.gradeSat = c.sat;
    for (int k = 0; k < 3; k++) gShaders.gradeTint[k] = c.tint[k];
    // screenshot hooks (with AVA_SHOT): AVA_SAT=0..1, AVA_TINT=r,g,b
    if (const char* e = getenv("AVA_SAT")) gShaders.gradeSat = (float)atof(e);
    if (const char* e = getenv("AVA_TINT")) sscanf(e, "%f,%f,%f", &gShaders.gradeTint[0], &gShaders.gradeTint[1], &gShaders.gradeTint[2]);
}
// SATURATION with the colour beside it, and the visual's own colours as a palette
static void drawVisColour(float cw) {
    const ImGuiColorEditFlags CF = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoTooltip;
    auto lab = [&](const char* t) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", t); ImGui::SameLine(130);
        if (gFontSmall) ImGui::PopFont();
    };
    bool changed = false;
    const float sw = ImGui::GetFrameHeight();
    lab("SATURATION");
    ImGui::SetNextItemWidth(cw - 130 - sw - 8);
    ImGui::SliderFloat("##sat", &gShaders.gradeSat, 0.0f, 1.0f, gShaders.gradeSat < 0.01f ? "black & white" : "%.2f");
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 = black and white, 1 = the visual's own colours");
    ImGui::SameLine(0, 8);
    ImGui::ColorEdit3("##tint", gShaders.gradeTint, CF);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("the visual's colour: the black and white picture is printed in it\n(it fades out as SATURATION brings the visual's own colours back)");
    // the visual's own colours
    std::vector<ShaderParam*> cols;
    for (auto& p : gShaders.params()) if (p.type == ShaderParam::Color) cols.push_back(&p);
    if (!cols.empty()) {
        lab("PALETTE");
        const float x0 = ImGui::GetCursorPosX(), xMax = x0 + cw - 130;
        for (size_t i = 0; i < cols.size(); i++) {
            ImGui::PushID((int)i);
            if (i > 0) { ImGui::SameLine(0, 6); if (ImGui::GetCursorPosX() + sw > xMax) { ImGui::NewLine(); ImGui::SetCursorPosX(x0); } }
            if (ImGui::ColorEdit4("##pal", cols[i]->cur, CF)) {
                // a palette colour only shows once there is colour in the picture
                if (gShaders.gradeSat < 0.05f) { gShaders.gradeSat = 1.0f; changed = true; }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", cols[i]->label.c_str());
            ImGui::PopID();
        }
    }
    if (changed) saveVisColour();
}

// the grid: drag the point, like the adjust grid in a photo editor
static void drawVisAxesPad(float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto& ps = gShaders.params();
    const float h = std::min(250.0f, w * 0.56f);
    ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton("##axpad", ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool hasX = gAx.ax[0] >= 0, hasY = gAx.ax[1] >= 0;
    if (act) {
        ImVec2 m = ImGui::GetIO().MousePos;
        if (hasX) visAxisSet(0, (m.x - p0.x) / w);
        if (hasY) visAxisSet(1, 1.0f - (m.y - p0.y) / h);
    }
    if (hov && ImGui::IsMouseDoubleClicked(0))            // double click: these back to how the visual was written
        for (int a = 0; a < 3; a++) { int i = gAx.ax[a]; if (i >= 0 && i < (int)ps.size()) { ps[i].cur[0] = ps[i].def[0]; if (a < 2) gAx.off[a] = 0; } }
    if (hov && std::fabs(ImGui::GetIO().MouseWheel) > 0.0f) visAxisSet(2, visAxisGet(2) + ImGui::GetIO().MouseWheel * 0.04f);
    dl->AddRectFilled(p0, p1, IM_COL32(6, 6, 7, 255), 12);
    dl->AddRect(p0, p1, W(act ? 0.30f : hov ? 0.18f : 0.10f), 12);
    for (int k = 1; k < 3; k++) {                         // thirds
        dl->AddLine(ImVec2(p0.x + w * k / 3, p0.y + 6), ImVec2(p0.x + w * k / 3, p1.y - 6), W(0.07f), 1.0f);
        dl->AddLine(ImVec2(p0.x + 6, p0.y + h * k / 3), ImVec2(p1.x - 6, p0.y + h * k / 3), W(0.07f), 1.0f);
    }
    const float nx = hasX ? visAxisGet(0) : 0.5f, ny = hasY ? visAxisGet(1) : 0.5f;
    ImVec2 d(p0.x + 10 + (w - 20) * nx, p1.y - 10 - (h - 20) * ny);
    dl->AddLine(ImVec2(d.x, p0.y + 6), ImVec2(d.x, p1.y - 6), W(0.14f), 1.0f);
    dl->AddLine(ImVec2(p0.x + 6, d.y), ImVec2(p1.x - 6, d.y), W(0.14f), 1.0f);
    // the point: its ring is the DEPTH control, its glow is the music pushing SOUND
    const float zr = 9.0f + 13.0f * (gAx.ax[2] >= 0 ? visAxisGet(2) : 0.3f);
    dl->AddCircleFilled(d, zr + 10.0f * gAx.sound * gVA.energy + 4.0f, W(0.05f + 0.20f * gAx.sound * gVA.energy), 32);
    dl->AddCircle(d, zr, W(0.55f), 40, 1.2f);
    {   // where the music has carried it: a small satellite on a thread
        float lx = nx, ly = ny;
        if (hasX) { const ShaderParam& q = ps[gAx.ax[0]]; lx = (q.cur[0] - q.minV) / (q.maxV - q.minV); }
        if (hasY) { const ShaderParam& q = ps[gAx.ax[1]]; ly = (q.cur[0] - q.minV) / (q.maxV - q.minV); }
        ImVec2 l(p0.x + 10 + (w - 20) * lx, p1.y - 10 - (h - 20) * ly);
        if (std::fabs(l.x - d.x) + std::fabs(l.y - d.y) > 0.5f) {
            dl->AddLine(d, l, W(0.30f), 1.0f);
            dl->AddCircleFilled(l, 3.0f, W(0.80f), 12);
        }
    }
    dl->AddCircleFilled(d, 5.0f, W(0.95f), 20);
    {   // the globe, in the free corner: a first version. It turns with ACROSS
        // and UP (wander included); its five parallels are the rings, HEAD at
        // the top, each lit by that ring's level, so you see the sound sit on
        // the body while the controls carry it round.
        float lx = nx, ly = ny;
        if (hasX) { const ShaderParam& q = ps[gAx.ax[0]]; lx = (q.cur[0] - q.minV) / (q.maxV - q.minV); }
        if (hasY) { const ShaderParam& q = ps[gAx.ax[1]]; ly = (q.cur[0] - q.minV) / (q.maxV - q.minV); }
        const float R = std::min(34.0f, h * 0.24f);
        const ImVec2 c(p1.x - R - 14, p0.y + R + 14);
        const float yaw = (lx - 0.5f) * 6.2832f, pit = (ly - 0.5f) * 1.9f;
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pit), sp = std::sin(pit);
        auto proj = [&](float lat, float lon, float& z) {
            float x = std::cos(lat) * std::sin(lon), y = std::sin(lat), zz = std::cos(lat) * std::cos(lon);
            float x1 = x * cy + zz * sy, z1 = -x * sy + zz * cy;
            float y2 = y * cp - z1 * sp; z = y * sp + z1 * cp;
            return ImVec2(c.x + R * x1, c.y - R * y2);
        };
        auto arc = [&](bool parallel, float fixed, float alpha, float thick) {
            const int N = 36; float z0; ImVec2 a0 = parallel ? proj(fixed, 0, z0) : proj(-1.5708f, fixed, z0);
            for (int k = 1; k <= N; k++) {
                float u = (float)k / N, z1;
                ImVec2 a1 = parallel ? proj(fixed, u * 6.2832f, z1) : proj(-1.5708f + u * 3.1416f, fixed, z1);
                dl->AddLine(a0, a1, W(alpha * ((z0 + z1) > 0 ? 1.0f : 0.28f)), thick);
                a0 = a1; z0 = z1;
            }
        };
        dl->AddCircleFilled(c, R + 3.0f + 5.0f * gVA.energy, W(0.03f + 0.07f * gVA.energy), 40);
        dl->AddCircleFilled(c, R, IM_COL32(6, 6, 7, 255), 40);
        dl->AddCircle(c, R, W(0.16f), 40, 1.0f);
        for (int m = 0; m < 6; m++) arc(false, m * 1.0472f, 0.10f, 1.0f);
        static float lv[NZONES] = {0};
        for (int z = 0; z < NZONES; z++) {
            float m = std::min(1.0f, std::max(0.0f, gEngine.meter[2 + z].load()));
            lv[z] += (m - lv[z]) * 0.15f;
            arc(true, (2 - z) * 0.5236f * (NZONES == 5 ? 1.0f : 4.0f / std::max(1, NZONES - 1)), 0.14f + 0.80f * lv[z], 1.0f + 1.2f * lv[z]);
        }
        float mz; ImVec2 mk = proj(0, 0, mz);                 // one fixed mark on the surface: where "front" has gone
        dl->AddCircleFilled(mk, 2.6f, W(mz > 0 ? 0.95f : 0.25f), 10);
    }
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    char t[96];
    snprintf(t, sizeof t, "ACROSS  %s", visAxisName(0));
    ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(p1.x - ts.x - 12, p1.y - ts.y - 9), W(0.50f), t);
    snprintf(t, sizeof t, "UP  %s", visAxisName(1));
    dl->AddText(ImVec2(p0.x + 12, p0.y + 9), W(0.50f), t);
    if (gFontSmall) ImGui::PopFont();
    if (hov && !act) ImGui::SetTooltip("drag to move both controls  ·  scroll for depth  ·  double-click to reset");
}

// ── VISUAL: one editor. The picture itself is the big glass on the left;
// this side is where you choose it and shape it. Top: what is playing, and
// the way into the library. Under it, one scroll: how it reacts to the sound,
// the visual's own controls, the frame, and where the picture is sent.
// part 0: one column, the library folding over the controls. part 1: the
// library. part 2: the chosen visual and its controls (the two side cards).
static void drawVisualBody(GLFWwindow* win, float w, int part = 0) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 9));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 7));
    if (part == 1) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.36f), "VISUAL LIBRARY");
        if (gFontSmall) ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 2));
        gGalleryForce = 1; drawShadersBody(w); gGalleryForce = -1;
        ImGui::PopStyleVar(2);
        return;
    }
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (FILE* f = fopen(appSupportFile("vis_lights.txt").c_str(), "r")) { int v = 1; if (fscanf(f, "%d", &v) == 1) gVisLights = v != 0; fclose(f); }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // header: the visual's name, Library, None
    {
        ImVec2 o = ImGui::GetCursorScreenPos();
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(o.x + 2, o.y + 2), W(0.36f), "VISUAL");
        if (gFontSmall) ImGui::PopFont();
        const bool has = gShaders.active();
        dl->PushClipRect(ImVec2(o.x, o.y), ImVec2(o.x + w - 190, o.y + 48), true);
        dl->AddText(ImVec2(o.x + 2, o.y + 20), W(has ? 0.95f : 0.45f), has ? (gVidSel >= 0 ? gVids[gVidSel].name.c_str() : gShaders.currentTitle()) : "None chosen");
        dl->PopClipRect();
        const bool wasOpen = gGalleryOpen;
        if (part == 2) ImGui::SetCursorScreenPos(ImVec2(o.x + w - 58, o.y + 8));   // the library has its own card
        else {
        ImGui::SetCursorScreenPos(ImVec2(o.x + w - 178, o.y + 8));
        if (wasOpen) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::Button(wasOpen ? "Close library" : "Library", ImVec2(112, 0))) gGalleryOpen = !gGalleryOpen;
        if (wasOpen) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(wasOpen ? "back to the controls" : "choose another visual");
        ImGui::SameLine();
        }
        if (ImGui::Button("None", ImVec2(58, 0))) { vidStop(); gShaders.unload(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("no visual: the glass stays empty");
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + 52));
        dl->AddLine(ImVec2(o.x, o.y + 48), ImVec2(o.x + w, o.y + 48), W(0.08f), 1.0f);
    }
    if (part == 2) {
        if (!gShaders.active()) {
            // nothing to edit yet: say where to go, and keep the screens reachable
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            ImGui::Dummy(ImVec2(0, 6));
            ImGui::TextColored(ImVec4(1, 1, 1, 0.45f), "Choose a visual from the library.");
            ImGui::Dummy(ImVec2(0, 6));
            ImGui::TextColored(ImVec4(1, 1, 1, 0.90f), "FRAME AND OUTPUT");
            if (gFontSmall) ImGui::PopFont();
            ImGui::BeginChild("##editor", ImVec2(-1, -1), false);
            drawDisplayBody(win, ImGui::GetContentRegionAvail().x - 6);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            return;
        }
        gGalleryForce = 0;                                // every control list below is the folded kind
    } else {
    if (!gShaders.active()) gGalleryOpen = true;          // nothing to edit yet: straight to the library
    if (gGalleryOpen) { drawShadersBody(w); ImGui::PopStyleVar(2); return; }
    }
    auto sec = [&](const char* t) {
        ImGui::Dummy(ImVec2(0, 8));
        ImVec2 q = ImGui::GetCursorScreenPos();
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.90f), "%s", t);
        float tw = ImGui::CalcTextSize(t).x;
        if (gFontSmall) ImGui::PopFont();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(q.x + tw + 12, q.y + 8), ImVec2(q.x + ImGui::GetContentRegionAvail().x - 76, q.y + 8), W(0.08f), 1.0f);
        ImGui::Dummy(ImVec2(0, 1));
    };
    ImGui::BeginChild("##editor", ImVec2(-1, -1), false);
    const float cw = ImGui::GetContentRegionAvail().x - 6;
    if (gVidSel >= 0 && gVidSel < (int)gVids.size()) {       // the video's own editing: the part that plays, and whether it comes round again
        VidItem& v = gVids[gVidSel];
        sec("VIDEO");
        auto mmss = [](double t, char* o, size_t n) { if (t < 0) t = 0; snprintf(o, n, "%d:%04.1f", (int)(t / 60), std::fmod(t, 60.0)); };
        ImDrawList* d2 = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float bx0 = o.x + 10, bx1 = o.x + cw - 10, by = o.y + 22, dur = (float)std::max(0.1, v.dur);
        auto X = [&](double t) { return bx0 + (bx1 - bx0) * (float)(t / dur); };
        // the whole clip is the faint bar, the part that plays is bright; drag either end, or click to jump
        d2->AddRectFilled(ImVec2(bx0, by - 3), ImVec2(bx1, by + 3), W(0.10f), 3);
        d2->AddRectFilled(ImVec2(X(v.in), by - 3), ImVec2(X(v.out), by + 3), W(0.55f), 3);
        static int grab = -1;         // 0 the in point · 1 the out point · 2 the playhead
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + 4));
        ImGui::InvisibleButton("##vtrim", ImVec2(cw, 36));
        const float mx = ImGui::GetIO().MousePos.x;
        if (ImGui::IsItemActivated()) {
            const float di = std::fabs(mx - X(v.in)), dout = std::fabs(mx - X(v.out));
            grab = di <= 12 && di <= dout ? 0 : dout <= 12 ? 1 : 2;
        }
        if (ImGui::IsItemActive() && grab >= 0) {
            const double t = std::min((double)dur, std::max(0.0, (double)(mx - bx0) / (bx1 - bx0) * dur));
            if (grab == 0) { v.in = std::min(t, v.out - 0.2); gVid.inSec = v.in; gVid.setPaused(true); gVid.seek(v.in); }
            else if (grab == 1) { v.out = std::max(t, v.in + 0.2); gVid.outSec = v.out; gVid.setPaused(true); gVid.seek(v.out - 0.05); }
            else { gVid.setPaused(true); gVid.seek(std::min(std::max(t, v.in), v.out - 0.05)); }
        }
        if (ImGui::IsItemDeactivated()) {
            if (grab == 0 || grab == 1) { saveVids(); gVid.seek(v.in); if (grab == 0) vidThumb(v); }
            gVid.setPaused(false); grab = -1;
        }
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("drag the two ends to choose the part that plays (the picture follows as you drag);\nclick anywhere between to jump there");
        for (int e = 0; e < 2; e++) {
            const float x = X(e ? v.out : v.in);
            d2->AddRectFilled(ImVec2(x - 2.5f, by - 11), ImVec2(x + 2.5f, by + 11), W(grab == e ? 1.0f : 0.9f), 2.5f);
        }
        const double now = gVid.pos();
        d2->AddCircleFilled(ImVec2(X(std::min(std::max(now, 0.0), (double)dur)), by), 5.5f, W(1.0f), 16);
        char a[16], b[16], c[16]; mmss(v.in, a, sizeof a); mmss(v.out, b, sizeof b); mmss(v.out - v.in, c, sizeof c);
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + 44));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.6f), "from %s  to %s   \xC2\xB7   %s plays", a, b, c);
        if (gFontSmall) ImGui::PopFont();
        if (ImGui::Button(gVid.paused() ? "Play" : "Pause", ImVec2(70, 0))) gVid.setPaused(!gVid.paused());
        ImGui::SameLine();
        const bool lp = v.loop;
        if (lp) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::Button("Loop", ImVec2(64, 0))) { v.loop = true; gVid.loop = true; saveVids(); if (!gVid.paused()) gVid.setPaused(false); }
        if (lp) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("when it reaches the end of its part it starts again");
        ImGui::SameLine();
        if (!lp) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
        if (ImGui::Button("Once", ImVec2(64, 0))) { v.loop = false; gVid.loop = false; saveVids(); }
        if (!lp) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("it plays its part once and holds the last picture");
        ImGui::SameLine();
        if (ImGui::Button("All", ImVec2(50, 0))) { v.in = 0; v.out = v.dur; gVid.inSec = 0; gVid.outSec = v.out; saveVids(); vidThumb(v); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("play the whole clip again");
    }
    sec("SOUND");
    {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("REACTS"); ImGui::SameLine(130);
        if (gFontSmall) ImGui::PopFont();
        ImGui::SetNextItemWidth(cw - 130);
        ImGui::SliderFloat("##react", &gShaderReact, 0.0f, 2.0f, gShaderReact < 0.01f ? "still" : "%.2f");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("how much of the music the visual feels: 0 = still, 1 = as written, 2 = wild");
    }
    sec("COLOUR");
    updateVisColour();
    drawVisColour(cw);
    {   // CONTROLS, with Reset at the end of its own heading line
        ImVec2 hp = ImGui::GetCursorScreenPos();
        sec("CONTROLS");
        ImVec2 after = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(hp.x + cw - 58, hp.y + 4));
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(hp.x + cw - 66, hp.y + 4), ImVec2(hp.x + cw + 6, hp.y + 28), ImGui::GetColorU32(ImGuiCol_ChildBg) | IM_COL32(0, 0, 0, 0));
        if (ImGui::SmallButton("Reset"))
            for (auto& p : gShaders.params())
                for (int k = 0; k < 4; k++) p.cur[k] = p.def[k];
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("every control back to how the visual was written");
        ImGui::SetCursorScreenPos(after);
    }
    updateVisAxes();
    drawVisAxesPad(cw);
    {
        auto lab = [&](const char* t) {
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", t); ImGui::SameLine(130);
            if (gFontSmall) ImGui::PopFont();
        };
        char fmt[96];
        lab("DEPTH");
        float zv = visAxisGet(2);
        snprintf(fmt, sizeof fmt, "%s", gAx.ax[2] >= 0 ? visAxisName(2) : "nothing to move");
        ImGui::SetNextItemWidth(cw - 130);
        if (ImGui::SliderFloat("##axz", &zv, 0.0f, 1.0f, fmt)) visAxisSet(2, zv);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("the third control; the scroll wheel over the grid or the glass moves it too");
        lab("SOUND");
        snprintf(fmt, sizeof fmt, gAx.ax[3] < 0 ? "nothing to push" : gAx.sound < 0.01f ? "off  ·  %s" : "%%.2f  ·  %s", visAxisName(3));
        ImGui::SetNextItemWidth(cw - 130);
        ImGui::SliderFloat("##axe", &gAx.sound, 0.0f, 1.0f, fmt);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("how hard the music pushes this control\nit always starts gently and grows over the first half minute");
        lab("LIFE");
        ImGui::SetNextItemWidth(cw - 130);
        ImGui::SliderFloat("##axlife", &gAx.life, 0.0f, 1.0f, gAx.life < 0.01f ? "still" : "%.2f");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("how far ACROSS and UP move by themselves with the music\n0 = they stay where you put them; silence always brings them to rest");
        static bool assign = false, all = false;
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        if (ImGui::SmallButton(assign ? "Done##as" : "Change what moves")) assign = !assign;
        if (gAx.look >= 0 && gAx.look < (int)gShaders.params().size()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Next look")) {
                ShaderParam& q = gShaders.params()[gAx.look];
                size_t at = 0; for (size_t k = 0; k < q.values.size(); k++) if (q.values[k] == (int)q.cur[0]) at = k;
                q.cur[0] = (float)q.values[(at + 1) % q.values.size()];
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: the next one", gShaders.params()[gAx.look].label.c_str());
        }
        ImGui::SameLine();
        char al[48]; snprintf(al, sizeof al, all ? "Hide all controls" : "All controls (%d)", (int)gShaders.params().size());
        if (ImGui::SmallButton(al)) all = !all;
        if (gFontSmall) ImGui::PopFont();
        if (assign) {
            static const char* an[4] = {"ACROSS", "UP", "DEPTH", "SOUND"};
            auto& ps = gShaders.params();
            for (int a = 0; a < 4; a++) {
                lab(an[a]);
                ImGui::PushID(a);
                ImGui::SetNextItemWidth(cw - 130);
                if (ImGui::BeginCombo("##axsel", visAxisName(a))) {
                    auto choose = [&](int idx, const std::string& nm) {
                        auto& sv = gAxSaved[gAx.shaderId];
                        if (sv[0].empty()) sv = {"*", "*", "*", "*"};
                        sv[a] = nm; saveVisAxes();
                        if (idx >= 0) for (int b = 0; b < 4; b++) if (b != a && gAx.ax[b] == idx) { gAx.ax[b] = -1; sv[b] = "-"; }
                        gAx.ax[a] = idx;
                        if (a == 3) gAx.eBase = idx >= 0 ? ps[idx].cur[0] : 0.0f;
                    };
                    if (ImGui::Selectable("Nothing", gAx.ax[a] < 0)) choose(-1, "-");
                    for (int i = 0; i < (int)ps.size(); i++)
                        if (ps[i].type == ShaderParam::Float && ps[i].maxV > ps[i].minV)
                            if (ImGui::Selectable(ps[i].label.c_str(), gAx.ax[a] == i)) choose(i, ps[i].name);
                    ImGui::EndCombo();
                }
                ImGui::PopID();
            }
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            if (ImGui::SmallButton("Back to automatic")) { gAxSaved.erase(gAx.shaderId); saveVisAxes(); pickVisAxes(); }
            if (gFontSmall) ImGui::PopFont();
        }
        if (all) {
            ImGui::PushItemWidth(cw);
            drawShadersBody(cw);
            ImGui::PopItemWidth();
        }
    }
    sec("FRAME AND OUTPUT");
    drawDisplayBody(win, cw);
    ImGui::Dummy(ImVec2(0, 10));
    ImGui::EndChild();
    gGalleryForce = -1;
    ImGui::PopStyleVar(2);
}

// ── icon glyphs: small monochrome vectors, one per voice / preset ──
static void drawIcon(ImDrawList* d, int icon, ImVec2 c, float s, ImU32 col) {
    const float th = std::max(1.5f, s * 0.085f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * s * 0.5f, c.y + y * s * 0.5f); };
    auto wave = [&](float cycles, float amp, float y0, float x0 = -1.0f, float x1 = 1.0f) {
        ImVec2 pts[24];
        for (int i = 0; i < 24; i++) {
            float t = (float)i / 23;
            pts[i] = P(x0 + (x1 - x0) * t, y0 + amp * std::sin(2 * dsp::kPi * cycles * t));
        }
        d->AddPolyline(pts, 24, col, 0, th);
    };
    auto line = [&](float x0, float y0, float x1, float y1) { d->AddLine(P(x0, y0), P(x1, y1), col, th); };
    auto chevron = [&](float y, float dir) { // dir 1 = up
        line(-0.6f, y + 0.35f * dir, 0.0f, y - 0.35f * dir);
        line(0.0f, y - 0.35f * dir, 0.6f, y + 0.35f * dir);
    };
    switch (icon) {
        case IC_SINE: wave(1.0f, 0.55f, 0); break;
        case IC_WHALE: wave(0.5f, 0.7f, 0.1f); break;
        case IC_ZIGZAG: {
            ImVec2 pts[7];
            for (int i = 0; i < 7; i++) pts[i] = P(-0.9f + 0.3f * i, (i & 1) ? -0.55f : 0.55f);
            d->AddPolyline(pts, 7, col, 0, th); break;
        }
        case IC_HEART: {
            ImVec2 pts[32];
            for (int i = 0; i < 32; i++) {
                float t = 2 * dsp::kPi * i / 32;
                float x = 16 * std::pow(std::sin(t), 3.0f);
                float y = -(13 * std::cos(t) - 5 * std::cos(2 * t) - 2 * std::cos(3 * t) - std::cos(4 * t));
                pts[i] = P(x / 17.0f * 0.85f, y / 17.0f * 0.85f + 0.05f);
            }
            d->AddConvexPolyFilled(pts, 32, col); break;
        }
        case IC_TREMOLO: wave(4.0f, 0.4f, 0); break;
        case IC_DROP: {
            ImVec2 pts[12];
            for (int i = 0; i < 12; i++) { float t = i / 11.0f; pts[i] = P(-0.8f + 1.6f * t, -0.6f + 1.2f * t * t); }
            d->AddPolyline(pts, 12, col, 0, th);
            line(0.8f, 0.6f, 0.4f, 0.55f); line(0.8f, 0.6f, 0.7f, 0.2f); break;
        }
        case IC_RISER: line(-0.8f, 0.6f, 0.8f, -0.6f); line(0.8f, -0.6f, 0.35f, -0.6f); line(0.8f, -0.6f, 0.8f, -0.15f); break;
        case IC_HORN: {
            ImVec2 pts[4] = {P(-0.8f, -0.25f), P(0.7f, -0.75f), P(0.7f, 0.75f), P(-0.8f, 0.25f)};
            d->AddPolyline(pts, 4, col, ImDrawFlags_Closed, th); line(-0.8f, -0.25f, -0.8f, 0.25f); break;
        }
        case IC_BELL: {
            ImVec2 pts[24];
            for (int i = 0; i < 24; i++) { float x = -1.0f + 2.0f * i / 23; pts[i] = P(x * 0.9f, 0.55f - 1.15f * std::exp(-x * x * 5.0f)); }
            d->AddPolyline(pts, 24, col, 0, th); break;
        }
        case IC_BURST:
            for (int i = 0; i < 8; i++) { float a = i * dsp::kPi / 4; line(0.25f * std::cos(a), 0.25f * std::sin(a), 0.85f * std::cos(a), 0.85f * std::sin(a)); }
            break;
        case IC_BOLT: {
            ImVec2 pts[6] = {P(0.25f, -0.9f), P(-0.45f, 0.1f), P(0.05f, 0.1f), P(-0.25f, 0.9f), P(0.45f, -0.15f), P(-0.05f, -0.15f)};
            d->AddPolyline(pts, 6, col, ImDrawFlags_Closed, th); break;
        }
        case IC_TENSION: wave(5.0f, 0.25f, 0.25f); line(-0.9f, 0.7f, 0.9f, -0.7f); break;
        case IC_KICK: d->AddCircle(P(0, 0), s * 0.42f, col, 0, th); d->AddCircleFilled(P(0, 0), s * 0.12f, col); break;
        case IC_TOM: d->AddCircle(P(-0.35f, 0.1f), s * 0.27f, col, 0, th); d->AddCircle(P(0.4f, -0.15f), s * 0.22f, col, 0, th); break;
        case IC_BOOM: d->AddCircleFilled(P(0, 0), s * 0.22f, col); d->AddCircle(P(0, 0), s * 0.44f, col, 0, th); break;
        case IC_SNARE: d->AddCircle(P(0, 0), s * 0.42f, col, 0, th); line(-0.6f, -0.35f, 0.6f, 0.35f); line(-0.6f, 0.35f, 0.6f, -0.35f); break;
        case IC_ROLL: for (int i = 0; i < 4; i++) line(-0.75f + 0.5f * i, 0.6f, -0.75f + 0.5f * i, -0.2f - 0.15f * i); break;
        case IC_CLAP: line(-0.7f, 0.6f, -0.1f, -0.3f); line(0.7f, 0.6f, 0.1f, -0.3f); line(0, -0.5f, 0, -0.9f); line(-0.45f, -0.55f, -0.65f, -0.85f); line(0.45f, -0.55f, 0.65f, -0.85f); break;
        case IC_UP: chevron(-0.25f, 1); chevron(0.4f, 1); break;
        case IC_DOWN: chevron(0.25f, -1); chevron(-0.4f, -1); break;
        case IC_RIPPLE: d->AddCircleFilled(P(0, 0), s * 0.09f, col); d->AddCircle(P(0, 0), s * 0.26f, col, 0, th); d->AddCircle(P(0, 0), s * 0.45f, col, 0, th); break;
        case IC_BOUNCE: chevron(-0.45f, 1); chevron(0.45f, -1); break;
        case IC_ECG: {
            ImVec2 pts[9] = {P(-0.95f, 0), P(-0.45f, 0), P(-0.3f, -0.35f), P(-0.15f, 0.75f), P(0.0f, -0.85f), P(0.15f, 0.3f), P(0.3f, 0), P(0.95f, 0), P(0.95f, 0)};
            d->AddPolyline(pts, 8, col, 0, th); break;
        }
        case IC_SWEEP: line(-0.5f, -0.8f, -0.5f, 0.6f); line(-0.5f, 0.6f, -0.85f, 0.25f); line(-0.5f, 0.6f, -0.15f, 0.25f);
                       line(0.5f, 0.8f, 0.5f, -0.6f); line(0.5f, -0.6f, 0.15f, -0.25f); line(0.5f, -0.6f, 0.85f, -0.25f); break;
        case IC_STAIRS: {
            ImVec2 pts[8] = {P(-0.9f, 0.8f), P(-0.45f, 0.8f), P(-0.45f, 0.25f), P(0.0f, 0.25f), P(0.0f, -0.3f), P(0.45f, -0.3f), P(0.45f, -0.85f), P(0.9f, -0.85f)};
            d->AddPolyline(pts, 8, col, 0, th); break;
        }
        case IC_RISEDROP: line(-0.9f, 0.6f, 0.35f, -0.7f); line(0.35f, -0.7f, 0.35f, 0.7f); line(0.35f, 0.7f, 0.9f, 0.7f); break;
        case IC_STORM: for (int i = 0; i < 5; i++) { float x = -0.8f + 0.4f * i; d->AddCircleFilled(P(x, (i & 1) ? -0.4f : 0.4f), s * 0.09f, col); } break;
        case IC_SLAM: for (int i = 0; i < 8; i++) { float a = i * dsp::kPi / 4; line(0.35f * std::cos(a), 0.35f * std::sin(a), 0.9f * std::cos(a), 0.9f * std::sin(a)); } d->AddCircleFilled(P(0, 0), s * 0.2f, col); break;
        default: d->AddCircle(P(0, 0), s * 0.4f, col, 0, th);
    }
}

// ARTIFACT panel, SOUNDS: one scrolling page of sections (no inner tabs).
// Each tile is icon + name + one short hint, clipped to its own bounds.
// ── PLAY: an authored multichannel set, stems straight to the bed ──
static void fmtTime(char* out, size_t n, double sec) {
    int s = (int)sec; snprintf(out, n, "%d:%02d", s / 60, s % 60);
}
// LIVE SET: a DAW plays the bed directly over a multichannel device
static void drawLiveSet(float w) {
    ImGui::TextDisabled("LIVE FROM A DAW");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("a DAW plays the bed directly, over a multichannel device, while you write.\nIn the DAW set the output to BlackHole 16ch (or the interface's loopback) and put each track on its channel.\nZones left to the engine follow the music; stems and engine are aligned by the sync look-ahead.");
    ImGui::Spacing();
    static std::vector<OutDevice> devs;
    static double lastScan = -10;
    static int sel = -1;
    double now = glfwGetTime();
    if (now - lastScan > 2.0) {          // hot-plug: same cadence as the other pickers
        lastScan = now;
        devs.clear();
        for (const auto& d : listInputDevices()) if (d.channels >= 3) devs.push_back(d);
        if (sel >= (int)devs.size()) sel = -1;
        if (sel < 0 && gBed.running()) for (int i = 0; i < (int)devs.size(); i++) if (devs[i].id == gBed.deviceID) sel = i;
        if (sel < 0 && !gBed.running()) {
            // prefer a virtual 16-channel device (BlackHole), the usual DAW bridge
            for (int i = 0; i < (int)devs.size(); i++)
                if (devs[i].name.find("BlackHole") != std::string::npos && devs[i].channels >= 7) { sel = i; break; }
        }
    }
    const bool on = gBed.running();
    const char* cur = (sel >= 0 && sel < (int)devs.size()) ? devs[sel].name.c_str() : "Choose an input device…";
    ImGui::SetNextItemWidth(std::min(w - 170.0f, 340.0f));
    if (ImGui::BeginCombo("##beddev", cur)) {
        for (int i = 0; i < (int)devs.size(); i++) {
            char row[160];
            snprintf(row, sizeof row, "%s  ·  %d in  ·  %.0fk", devs[i].name.c_str(), devs[i].channels, devs[i].sampleRate / 1000.0);
            if (ImGui::Selectable(row, i == sel)) {
                sel = i;
                if (on) { gBed.stop(); if (!gBed.start(devs[i].id)) gBedMsg = gBed.lastError; }
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.35f, 0.65f, 1.0f, 0.55f));
    if (ImGui::Button(on ? "ON" : "OFF", ImVec2(56, 0))) {
        if (on) { gBed.stop(); gBedMsg.clear(); }
        else if (sel >= 0 && sel < (int)devs.size()) {
            if (!gPlaying) startAudio();
            if (gBed.start(devs[sel].id)) {
                gBedMsg.clear();
                fprintf(stderr, "[bed] live set from %s: %d inputs\n", devs[sel].name.c_str(), gBed.deviceChannels);
            } else gBedMsg = gBed.lastError;
        } else gBedMsg = "pick the device the DAW is playing into";
    }
    if (on) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(on ? "stop: the live engine takes the bed back" : "start: the DAW's channels replace the tap and the engine's zones");
    if (!gBedMsg.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s", gBedMsg.c_str()); }
    // the 7-wide block: where it starts on the device
    {
        int first = gBed.firstChan.load() + 1;
        int maxFirst = on ? std::max(1, gBed.deviceChannels - BedInput::kCh + 1)
                          : (sel >= 0 && sel < (int)devs.size() ? std::max(1, devs[sel].channels - BedInput::kCh + 1) : 64);
        ImGui::SetNextItemWidth(90);
        if (ImGui::InputInt("first channel", &first, 1, 1)) gBed.firstChan.store(std::min(std::max(first, 1), maxFirst) - 1);
        int f = gBed.firstChan.load() + 1;
        if (w >= 520.0f) ImGui::SameLine();              // in a side card the map takes its own line
        ImGui::TextDisabled("ch %d-%d music  ·  %d HEAD  ·  %d HEART  ·  %d BELLY  ·  %d BUTT  ·  %d FEET",
                            f, f + 1, f + 2, f + 3, f + 4, f + 5, f + 6);
    }
    // meters, and per zone: from the DAW or filled by the engine (click to flip)
    static const char* names[BedInput::kCh] = {"MUSIC L", "MUSIC R", "HEAD", "HEART", "BELLY", "BUTT", "FEET"};
    for (int c = 0; c < BedInput::kCh; c++) {
        bool daw = c < 2 || gBed.zoneFromDaw[c - 2].load();
        if (c) {
            // the chips wrap to a second row where the card is narrow
            ImGui::SameLine();
            const float need = ImGui::CalcTextSize(names[c]).x + ((c >= 2 && !daw) ? ImGui::CalcTextSize(" (engine)").x : 0.0f) + ImGui::GetStyle().FramePadding.x * 2;
            if (ImGui::GetCursorPosX() + need > ImGui::GetContentRegionMax().x) ImGui::NewLine();
        }
        float pk = gBed.peak[c].load();
        ImVec4 col = !on ? ImVec4(1, 1, 1, 0.25f)
                   : !daw ? ImVec4(1, 1, 1, 0.35f)
                   : ImVec4(0.55f + 0.45f * std::min(1.0f, pk * 2), 1, 0.7f, 1);
        char lab[32]; snprintf(lab, sizeof lab, "%s%s##bedch%d", names[c], (c >= 2 && !daw) ? " (engine)" : "", c);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        if (ImGui::SmallButton(lab) && c >= 2) gBed.zoneFromDaw[c - 2].store(daw ? 0 : 1);
        ImGui::PopStyleColor();
        if (c >= 2 && ImGui::IsItemHovered()) ImGui::SetTooltip(daw ? "from the DAW — click to let the engine fill this zone from the music"
                                                                     : "filled by the engine — click to take it from the DAW");
    }
    ImGui::Spacing();
}

// part 0: one column. part 1: the live set. part 2: the stem set (the two side cards).
static bool gPlayOpen = false;   // Audio > "Play a set" unfolded
static void drawPlayBody(float w, int part = 0) {
    if (part != 2) drawLiveSet(w);
    if (part == 1) return;
    if (part == 0) { ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); }
    ImGui::TextDisabled("A RECORDED SET");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("stems exported from a DAW, one file per zone, straight to the bed");
    ImGui::Spacing();
    if (ImGui::Button("Load set folder…", ImVec2(150, 28))) {
        std::string p = pickFolderDialog("Choose the set folder");
        if (!p.empty()) {
            if (gPlayer.load(p)) gPlayerMsg = "loaded " + gPlayer.name; else gPlayerMsg = gPlayer.lastError;
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("or drop the folder on the window");
    if (!gPlayerMsg.empty()) { ImGui::Spacing(); ImGui::TextWrapped("%s", gPlayerMsg.c_str()); }
    if (!gPlayer.loaded()) {
        ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
        ImGui::TextDisabled("how to export one (?)");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Export from Ableton: File > Export Audio/Video, Rendered Track = Selected Tracks Only\nwith the five zone returns + Master selected, 48 kHz, 24-bit WAV, Normalize off.\nFiles are matched by name: head / heart / belly / root (butt) / feet, master or hp.\nA set may bring only some zones: the live engine fills the rest from the music.\nFull spec: docs/AVA-STEM-SPEC.md");
        return;
    }
    ImGui::Spacing();
    ImGui::Text("%s", gPlayer.name.c_str());
    static const char* stemNames[StemPlayer::kStems] = {"MUSIC", "HEAD", "HEART", "BELLY", "BUTT", "FEET"};
    for (int k = 0; k < StemPlayer::kStems; k++) {
        if (k) ImGui::SameLine();
        float pk = gPlayer.stemPeak[k].load();
        ImVec4 col = gPlayer.has[k] ? ImVec4(0.55f + 0.45f * std::min(1.0f, pk * 2), 1, 0.7f, 1) : ImVec4(1, 1, 1, 0.25f);
        ImGui::TextColored(col, "%s%s", gPlayer.has[k] ? "" : "no ", stemNames[k]);
        if (gPlayer.has[k] && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", gPlayer.stemFile[k].c_str());
    }
    ImGui::Spacing();
    // transport
    bool playing = gPlayer.playing();
    if (ImGui::Button(playing ? "Pause" : "Play", ImVec2(70, 28))) {
        if (playing) gPlayer.pause();
        else { if (!gPlaying) startAudio(); gPlayer.play(); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop", ImVec2(70, 28))) gPlayer.stop();
    ImGui::SameLine();
    char tp[16], tl[16]; fmtTime(tp, sizeof(tp), gPlayer.positionSec()); fmtTime(tl, sizeof(tl), gPlayer.lengthSec());
    ImGui::Text("%s / %s", tp, tl);
    if (gPlayer.filling.load()) { ImGui::SameLine(); ImGui::TextDisabled("…"); }
    ImGui::SetNextItemWidth(w - 8);
    float pos = (float)gPlayer.positionSec();
    if (ImGui::SliderFloat("##pos", &pos, 0.0f, (float)gPlayer.lengthSec(), "")) gPlayer.seek(pos);
    if (gPlayer.leadInSec() > 1.0) {
        char li[16]; fmtTime(li, sizeof(li), gPlayer.leadInSec());
        ImGui::TextDisabled("starts at %s (leading silence skipped)", li);
    }
    ImGui::Spacing();
    if (gPlayer.active()) {
        int missing = 0;
        for (int k = 1; k < StemPlayer::kStems; k++) if (!gPlayer.has[k]) missing++;
        if (missing) ImGui::TextDisabled("stems own their zones; the engine fills the %d without one from the set's music", missing);
        else ImGui::TextDisabled("stems own the bed: engine vibration is bypassed, music pair = the set's own music");
    } else ImGui::TextDisabled("stopped: live engine is back on the tapped music");
    ImGui::Spacing();
    if (ImGui::SmallButton("Unload")) { gPlayer.unload(); gPlayerMsg.clear(); }
}

// CREATE: the model writes the music inside the app; this is its desk.
// One grid throughout: G between things, 2G above a section, rows RH tall.
static void drawMagentaBody(float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const double now = glfwGetTime();
    const int st = gMagenta.state();
    const bool ready = st == MagentaSrc::Ready;
    const float G = 8.0f, RH = 28.0f, FH = ImGui::GetFrameHeight(), FS = ImGui::GetFontSize();
    const ImU32 kBlue = IM_COL32(120, 190, 255, 230);
    auto small = [&](const char* t, float a = 0.42f) {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextColored(ImVec4(1, 1, 1, a), "%s", t);
        if (gFontSmall) ImGui::PopFont();
    };
    auto section = [&](const char* title, const char* note) {
        ImGui::Dummy(ImVec2(0, 2 * G));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%s", title);
        ImGui::SameLine(0, G);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.22f), "%s", note);
        if (gFontSmall) ImGui::PopFont();
    };
    // transport glyphs, drawn like the main transport bar's: 0 play · 1 pause · 2 stop · 3 to the start · 4 record
    auto icon = [&](const char* id, int glyph, float S, bool primary, bool enabled, bool active = false, ImU32 tint = 0) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool hit = ImGui::InvisibleButton(id, ImVec2(S, S)) && enabled;
        const bool hov = enabled && ImGui::IsItemHovered();
        const ImVec2 c(p.x + S / 2, p.y + S / 2);
        const float k = enabled ? 1.0f : 0.35f;
        ImU32 fg;
        if (primary) { dl->AddCircleFilled(c, S / 2, W((hov ? 0.95f : 0.9f) * k)); fg = IM_COL32(10, 10, 10, 255); }
        else { if (hov) dl->AddCircleFilled(c, S / 2, W(0.10f)); fg = tint ? tint : W((hov ? 0.9f : 0.6f) * k); }
        switch (glyph) {
            case 0: dl->AddTriangleFilled(ImVec2(c.x - 4, c.y - 7), ImVec2(c.x - 4, c.y + 7), ImVec2(c.x + 7, c.y), fg); break;
            case 1: dl->AddRectFilled(ImVec2(c.x - 5.5f, c.y - 6), ImVec2(c.x - 1.5f, c.y + 6), fg, 1);
                    dl->AddRectFilled(ImVec2(c.x + 1.5f, c.y - 6), ImVec2(c.x + 5.5f, c.y + 6), fg, 1); break;
            case 2: dl->AddRectFilled(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), fg, 2); break;
            case 3: dl->AddRectFilled(ImVec2(c.x - 7, c.y - 6), ImVec2(c.x - 4.5f, c.y + 6), fg, 1);
                    dl->AddTriangleFilled(ImVec2(c.x + 6, c.y - 6.5f), ImVec2(c.x + 6, c.y + 6.5f), ImVec2(c.x - 4, c.y), fg); break;
            default: {
                const float pulse = active ? 0.65f + 0.35f * (float)std::sin(now * 5.0) : (hov ? 1.0f : 0.8f);
                dl->AddCircleFilled(c, 6.0f, IM_COL32(255, 96, 84, (int)(255 * pulse * k)), 24);
                if (active) dl->AddCircle(c, 10.0f, IM_COL32(255, 96, 84, 150), 32, 1.5f);
            }
        }
        return hit;
    };
    // after a control: LEARN picks it up, a bound knob lights it, hover says what plays it
    auto learnable = [&](int ctl) {
        ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        if (gMagLearn != -2 && ImGui::IsItemClicked()) gMagLearn = ctl;
        if (gMagLearn == ctl) dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), IM_COL32(255, 170, 70, 230), 5, 0, 1.5f);
        else if (gMagLearn == -1) dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), IM_COL32(255, 170, 70, 70), 5);
        const float fl = (float)(1.0 - (now - gMagFlash[ctl]) / 0.35);
        if (fl > 0) dl->AddRect(a, b, IM_COL32(255, 255, 255, (int)(140 * fl)), 5);
        if (ImGui::IsItemHovered() && gMagBind[ctl].kind) {
            char t[64];
            if (gMagBind[ctl].kind == 1) snprintf(t, sizeof t, "MIDI: CC %d", gMagBind[ctl].num);
            else snprintf(t, sizeof t, "MIDI: note %d", gMagBind[ctl].num);
            ImGui::SetTooltip("%s", t);
        }
    };

    // ── the journey, and the one transport ──
    static bool wantPlay = false;
    static int adding = -1;                             // the sound slot whose "add" menu is open
    {
        const bool playing = gMagenta.playing(), rec = gRec.on();
        if (wantPlay && ready) { wantPlay = false; if (!gPlaying) startAudio(); gMagenta.play(); gPiecePlaying = true; gPieceAt = -1; gPieceSel = -1; }
        if (st == MagentaSrc::Failed) wantPlay = false;
        // the journey: its name is the way to pick another
        const int NJ = (int)(sizeof kMagJourneys / sizeof kMagJourneys[0]);
        const std::string jname = gJourney >= 0 && gJourney < NJ ? std::string(kMagJourneys[gJourney].name) + (gMagSongName.empty() ? "" : "  ·  " + gMagSongName) : std::string("New jam");
        const char* jn = jname.c_str();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float nw = ImGui::CalcTextSize(jn).x;
        if (ImGui::InvisibleButton("##journey", ImVec2(nw + 26, FH))) ImGui::OpenPopup("##journeys");
        const bool jh = ImGui::IsItemHovered();
        if (jh) ImGui::SetTooltip("start from a song of one of the journeys: the music carries on from the real recording");
        dl->AddText(ImVec2(p.x, p.y + (FH - FS) / 2), W(jh ? 1.0f : 0.95f), jn);
        dl->AddTriangleFilled(ImVec2(p.x + nw + 10, p.y + FH / 2 - 2), ImVec2(p.x + nw + 18, p.y + FH / 2 - 2), ImVec2(p.x + nw + 14, p.y + FH / 2 + 3), W(jh ? 0.9f : 0.45f));
        {
            char sub[80]; snprintf(sub, sizeof sub, "%s %s", kMagKeys[gMagKey], kMagChords[gMagChord]);
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            const ImVec2 ts = ImGui::CalcTextSize(sub);
            dl->AddText(ImVec2(p.x + w - ts.x, p.y + (FH - ts.y) / 2), W(0.4f), sub);
            if (gFontSmall) ImGui::PopFont();
        }
        if (ImGui::BeginPopup("##journeys")) {
            small("START FROM A SONG OF A JOURNEY", 0.4f);
            for (int j = 0; j < NJ; j++)
                if (ImGui::BeginMenu(kMagJourneys[j].name)) {
                    for (int q = 0; q < 6 && kMagJourneys[j].songs[q].id; q++) {
                        const MagSong& sg = kMagJourneys[j].songs[q];
                        if (ImGui::MenuItem(sg.name, nullptr, gJourney == j && gMagSongName == sg.name, magHasSong(sg.id))) magJourney(j, q);
                    }
                    ImGui::EndMenu();
                }
            ImGui::EndPopup();
        }
        // one transport, centred: back to the start · play · record
        ImGui::Dummy(ImVec2(0, G));
        const float S1 = 36.0f, S2 = 52.0f;
        const ImVec2 t0 = ImGui::GetCursorScreenPos();
        const float tx = std::floor(t0.x + (w - (S1 + G + S2 + G + S1)) / 2);
        ImGui::SetCursorScreenPos(ImVec2(tx, t0.y + (S2 - S1) / 2));
        if (icon("##cstart", 3, S1, false, ready)) { gMagenta.restart(); pieceSeek(0); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("start over from the first section");
        ImGui::SetCursorScreenPos(ImVec2(tx + S1 + G, t0.y));
        const bool going = playing || wantPlay;
        if (icon("##cplay", going ? 1 : 0, S2, true, st != MagentaSrc::Failed || true)) {
            if (playing) { gMagenta.pause(); gPiecePlaying = false; }
            else if (wantPlay) wantPlay = false;
            else if (ready) { if (!gPlaying) startAudio(); gMagenta.play(); gPiecePlaying = true; gPieceAt = -1; gPieceSel = -1; }
            else { std::string why; if (gMagenta.installed(&why)) { gMagenta.power(true); wantPlay = true; } }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(playing ? "pause" : ready ? "play" : "play (the first time it loads the music model: about 15 seconds)");
        ImGui::SetCursorScreenPos(ImVec2(tx + S1 + G + S2 + G, t0.y + (S2 - S1) / 2));
        if (icon("##crec", 4, S1, false, ready || rec, rec)) {
            if (!rec) {
                time_t tt = time(nullptr); char stamp[32]; strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M%S", localtime(&tt));
                const char* home = getenv("HOME");
                const std::string root = std::string(home ? home : ".") + "/Music/AVA OS", name = std::string(gJourney >= 0 && gJourney < NJ ? kMagJourneys[gJourney].name : "Jam") + " " + stamp;
                gMagRecFolder.clear();
                gMagRecMsg = gRec.start(root + "/" + name, name) ? "" : "could not write to " + root;
            } else {
                const long lost = gRec.lost();
                gMagRecFolder = gRec.stop();
                gMagRecMsg = gMagRecFolder.empty() ? "too short to keep" : lost ? "the disk fell behind: the take has gaps" : "";
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(rec ? "stop and save the set" : "record a full set: the music and all five channels, one file each, ready for Play");
        ImGui::SetCursorScreenPos(ImVec2(t0.x, t0.y + S2));
        ImGui::Dummy(ImVec2(0, G / 2));
        {   // one quiet line under it: what it is doing
            char line[160];
            if (rec) { const int rs = (int)gRec.seconds(); snprintf(line, sizeof line, "recording %d:%02d", rs / 60, rs % 60); }
            else if (ready && gMagenta.playing()) snprintf(line, sizeof line, "%s  ·  %.0f of 40 ms  ·  %d gap%s", gMagenta.listening() ? "listening" : "playing", gMagenta.frameMs, gMagenta.dropped, gMagenta.dropped == 1 ? "" : "s");
            else snprintf(line, sizeof line, "%s", st == MagentaSrc::Off ? "tap play to begin" : gMagenta.status().c_str());
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            const ImVec2 q = ImGui::GetCursorScreenPos(), ts = ImGui::CalcTextSize(line);
            dl->AddText(ImVec2(std::floor(q.x + (w - ts.x) / 2), q.y), rec ? IM_COL32(255, 130, 118, 255) : st == MagentaSrc::Failed ? IM_COL32(255, 140, 110, 255) : W(0.4f), line);
            ImGui::Dummy(ImVec2(w, ts.y));
            if (gFontSmall) ImGui::PopFont();
        }
    }
    {
        std::string why;
        if (st == MagentaSrc::Off && !gMagenta.installed(&why)) {
            ImGui::Dummy(ImVec2(0, G));
            ImGui::TextWrapped("Create writes an endless piece on this Mac from the sounds you put on its tracks, and the bed turns it into the five channels. It runs on Google's open music model, Magenta RealTime.");
            ImGui::Dummy(ImVec2(0, G / 2));
            ImGui::TextDisabled("%s", why.c_str());
            return;
        }
    }

    if (!gMagRecFolder.empty()) {
        ImGui::Dummy(ImVec2(0, G / 2));
        small(("saved music + five zones to " + gMagRecFolder + (gMagRecMsg.empty() ? "" : "  ·  " + gMagRecMsg)).c_str(), 0.6f);
        ImGui::SameLine(0, G);
        if (ImGui::SmallButton("Open in Play")) {
            if (gPlayer.load(gMagRecFolder)) { gPlayerMsg = "loaded " + gPlayer.name; gMagenta.pause(); gMode = 0; gPlayOpen = true; } else gPlayerMsg = gPlayer.lastError;
        }
    } else if (!gMagRecMsg.empty()) { ImGui::Dummy(ImVec2(0, G / 2)); small(gMagRecMsg.c_str(), 0.6f); }

    const float HW = std::min(184.0f, std::floor(w * 0.30f)), LX = HW + G, laneW = w - LX, boxW = 44.0f;
    auto clamp01 = [](float v) { return std::min(1.0f, std::max(0.0f, v)); };
    // a number in a box, its level drawn along the bottom edge; drag to set. Returns how far it was dragged.
    auto levelBox = [&](const char* id, ImVec2 p, float h, float v01, float tick01, const char* txt, bool dim) -> float {
        ImGui::SetCursorScreenPos(p);
        ImGui::InvisibleButton(id, ImVec2(boxW, h));
        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        dl->AddRectFilled(p, ImVec2(p.x + boxW, p.y + h), W(act ? 0.13f : hov ? 0.09f : 0.05f), 4);
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(std::floor(p.x + (boxW - ts.x) / 2), std::floor(p.y + (h - FS) / 2) - 1), W(dim ? 0.35f : 0.9f), txt);
        if (v01 > 0.004f) dl->AddRectFilled(ImVec2(p.x + 4, p.y + h - 4), ImVec2(p.x + 4 + (boxW - 8) * clamp01(v01), p.y + h - 2), kBlue, 1);
        if (tick01 >= 0) { const float x = p.x + 4 + (boxW - 8) * clamp01(tick01); dl->AddLine(ImVec2(x, p.y + h - 7), ImVec2(x, p.y + h - 1), IM_COL32(120, 190, 255, 220), 2.0f); }
        if (!act) return 0.0f;
        const ImGuiIO& io = ImGui::GetIO();
        return (io.MouseDelta.x - io.MouseDelta.y) / (io.KeyShift ? 700.0f : 160.0f);
    };
    // the menu behind a sound: pick one by family, describe one, use a recording, or remove it
    auto soundPopup = [&](int k) {
        MagentaSrc::Slot& s = gMagenta.slots[k];
        const bool rec = !s.preset.empty();
        const bool empty = !rec && !s.text[0];
    if (ImGui::BeginPopup("##layer")) {
        const bool add = adding == k;
        auto arrive = [&]() { if (add) { if (s.target < 0.004f) s.target = 0.5f; s.pos[0] = s.pos[1] = s.pos[2] = 0; } gMagPick = k; gMagScene = -1; };   // a new sound eases in
        small(add ? "ADD A SOUND" : "CHANGE THIS SOUND", 0.4f);
        if (!rec) {
            ImGui::SetNextItemWidth(280);
            ImGui::InputTextWithHint("##txt", "or describe any sound", s.text, sizeof s.text);
            if (ImGui::IsItemDeactivatedAfterEdit()) { if (s.text[0]) arrive(); gMagenta.commitPrompts(); gMagenta.save(); }
        }
        for (const MagBank& bk : kMagBank)
            if (ImGui::BeginMenu(bk.group)) {
                for (const char* t : bk.t)
                    if (ImGui::MenuItem(t)) {
                        if (rec) gMagenta.slotRecording(k, "");
                        snprintf(s.text, sizeof s.text, "%s", t);
                        if (bk.drums) gMagenta.drums = true;
                        arrive(); gMagenta.commitPrompts(); gMagenta.save();
                    }
                ImGui::EndMenu();
            }
        if (!gMagenta.presets.empty() && ImGui::BeginMenu("Recordings")) {
            for (const auto& p : gMagenta.presets)
                if (ImGui::MenuItem(p.name.c_str(), nullptr, s.preset == p.id)) { gMagenta.slotRecording(k, p.id); arrive(); gMagenta.save(); }
            ImGui::EndMenu();
        }
        if (rec) {
            bool hasPassage = false;
            for (const auto& p : gMagenta.presets) if (p.id == s.preset) hasPassage = p.hasPassage;
            ImGui::Separator();
            if (ImGui::MenuItem("Continue from it", nullptr, false, ready && hasPassage && !gMagenta.listening())) {
                gMagenta.continueFrom(s.preset); gMagScene = -1; s.w = s.target = 1.0f;
                for (int j = 0; j < MagentaSrc::kSlots; j++) if (j != k) gMagenta.slots[j].target = 0;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("play its strongest passage into the model, so the music carries on from the real recording");
        }
        if (!empty) {
            ImGui::Separator();
            if (ImGui::MenuItem("Remove")) {
                if (rec) gMagenta.slotRecording(k, "");
                s.text[0] = 0; s.w = s.target = 0; s.pos[0] = s.pos[1] = s.pos[2] = 0; gMagScene = -1;
                gMagenta.commitPrompts(); gMagenta.save();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    };
    // ── sounds: what is playing. Drag one for more or less of it, tap it to change it ──
    section("INSTRUMENTS", "tap to pick, drag for more or less");
    {
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        const char* l1 = "Live stream", *l2 = "Continue from a file";
        const float w1 = ImGui::CalcTextSize(l1).x + ImGui::GetStyle().FramePadding.x * 2, w2 = ImGui::CalcTextSize(l2).x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SameLine(w - w2 - G - w1);
        if (ImGui::SmallButton(l1)) ImGui::OpenPopup("##radio");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("listen to a live radio stream for a moment and jam on from it");
        ImGui::SameLine(0, G);
        ImGui::BeginDisabled(!ready || gMagenta.listening());
        if (ImGui::SmallButton(l2)) {
            const std::string f = pickAudioFileDialog("Continue from a track of yours");
            if (!f.empty()) gMagenta.continueFromFile(f);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("play a track of yours into the model (its loudest 24 seconds) and the music carries on from it.\nOr drop the file on this tab.");
        ImGui::EndDisabled();
        if (ImGui::BeginPopup("##radio")) {
            ImGui::TextDisabled("JAM FROM A LIVE STREAM");
            for (const MagRadio& r : kMagRadio)
                if (ImGui::MenuItem(r.name, r.note, false, ready && !gMagenta.listening())) { gMagenta.continueFromFile(r.url); gMagRadioName = r.name; }
            ImGui::Separator();
            static char url[200] = "";
            ImGui::SetNextItemWidth(300);
            const bool go = ImGui::InputTextWithHint("##url", "or paste a stream address, then Enter", url, sizeof url, ImGuiInputTextFlags_EnterReturnsTrue);
            if (go && url[0] && ready && !gMagenta.listening()) { gMagenta.continueFromFile(url); gMagRadioName = "the stream"; ImGui::CloseCurrentPopup(); }
            if (!ready) ImGui::TextDisabled("press play first: the model has to be loaded to listen");
            ImGui::EndPopup();
        }
        if (gFontSmall) ImGui::PopFont();
        if (gMagenta.listening() && !gMagRadioName.empty()) small(("listening to " + gMagRadioName + " for about 20 seconds, then the music carries on from it").c_str(), 0.6f);
        if (!gMagenta.listening()) { if (!gMagenta.fileMsg.empty()) small(gMagenta.fileMsg.c_str(), 0.6f); }
        const int per = w < 420.0f ? 2 : 3;
        const float pw = std::floor((w - (per - 1) * G) / per), ph = 40.0f;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const int liveSec = gPieceSel >= 0 ? gPieceSel : gPieceAt;
        static float dragDist = 0;
        int shown = 0; bool addShown = false;
        for (int k = 0; k < MagentaSrc::kSlots; k++) {
            MagentaSrc::Slot& s = gMagenta.slots[k];
            const bool rec = !s.preset.empty(), empty = !rec && !s.text[0];
            if (empty) { if (addShown) continue; addShown = true; }
            const ImVec2 p(o.x + (shown % per) * (pw + G), o.y + (shown / per) * (ph + G)), p1(p.x + pw, p.y + ph);
            shown++;
            ImGui::PushID(300 + k);
            ImGui::SetCursorScreenPos(p);
            ImGui::InvisibleButton("##pill", ImVec2(pw, ph));
            const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
            if (empty) {
                if (ImGui::IsItemDeactivated() && hov) { adding = k; ImGui::OpenPopup("##layer"); }
                dl->AddRect(p, p1, W(hov ? 0.35f : 0.12f), ph / 2);
                const char* t = "+  Add instrument"; const ImVec2 ts = ImGui::CalcTextSize(t);
                dl->AddText(ImVec2(std::floor(p.x + (pw - ts.x) / 2), std::floor(p.y + (ph - ts.y) / 2)), W(hov ? 0.95f : 0.5f), t);
            } else {
                if (ImGui::IsItemActivated()) dragDist = 0;
                if (act) {
                    const float dx = ImGui::GetIO().MouseDelta.x;
                    dragDist += std::fabs(dx);
                    if (dragDist > 3 && dx != 0) {
                        s.w = s.target = clamp01(s.target + dx / pw * (ImGui::GetIO().KeyShift ? 0.25f : 1.0f)); gMagScene = -1;
                        if (liveSec >= 0 && liveSec < (int)gPiece.size()) gPiece[liveSec].w[k] = s.target;   // the section you are in keeps it
                    }
                }
                if (ImGui::IsItemDeactivated()) {
                    if (dragDist <= 3) { if (gMagPick == k) { adding = -1; ImGui::OpenPopup("##layer"); } else gMagPick = k; }   // a tap picks it; a tap on the picked one changes it
                    else { gMagPick = k; gMagenta.save(); savePiece(); }
                }
                if (ImGui::IsItemClicked(1)) { adding = -1; ImGui::OpenPopup("##layer"); }
                if (hov && !act && gMagLearn == -2) ImGui::SetTooltip("%s%s", rec ? "a recording" : s.text, gMagPick == k ? "\ntap to change it" : "");
                dl->AddRectFilled(p, p1, W(act ? 0.10f : hov ? 0.08f : 0.05f), ph / 2);
                if (s.w > 0.004f) {                      // how much of it: the pill fills
                    dl->PushClipRect(p, ImVec2(p.x + pw * s.w, p1.y), true);
                    dl->AddRectFilled(p, p1, IM_COL32(120, 190, 255, 70), ph / 2);
                    dl->PopClipRect();
                }
                if (std::fabs(s.target - s.w) > 0.004f) { const float x = p.x + pw * s.target; dl->AddLine(ImVec2(x, p.y + 8), ImVec2(x, p1.y - 8), IM_COL32(120, 190, 255, 220), 2.0f); }
                char vb[8]; snprintf(vb, sizeof vb, "%.0f", s.w * 100.0f);
                const ImVec2 vs = ImGui::CalcTextSize(vb);
                dl->PushClipRect(p, ImVec2(p1.x - vs.x - 22, p1.y), true);
                dl->AddText(ImVec2(p.x + 16, std::floor(p.y + (ph - FS) / 2)), W(s.w > 0.004f ? 0.95f : 0.5f), rec ? s.label.c_str() : magLayerName(s.text));
                dl->PopClipRect();
                dl->AddText(ImVec2(p1.x - vs.x - 16, std::floor(p.y + (ph - FS) / 2)), W(s.w > 0.004f ? 0.6f : 0.3f), vb);
                if (gMagPick == k) dl->AddRect(p, p1, IM_COL32(120, 190, 255, 200), ph / 2, 0, 1.5f);
                learnable(MAG_FADER0 + k);
            }
            soundPopup(k);
            ImGui::PopID();
        }
        const int rows = (shown + per - 1) / per;
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, rows * (ph + G) - G));
    }


    // ── the sound space: where each instrument sits decides what it sounds like ──
    // The centre is the plain instrument. Three directions lead away from it (dark to
    // bright, still to moving, close to vast), and an instrument can lean any way
    // between them. The whole space turns, by hand or by itself, and every
    // instrument's lean turns with it: the way a sound field is rotated in ambisonics.
    if (gMagenta.hasSpace()) {
        section("SOUND SPACE", "drag an instrument to shape it, drag the space to turn them all");
        static const char* kPole[3][2] = {{"dark", "bright"}, {"still", "moving"}, {"close", "vast"}};
        const float S = std::min(w, 288.0f), R = S / 2 - 28.0f;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const ImVec2 c(std::floor(o.x + w / 2), std::floor(o.y + S / 2));
        // a fixed three-quarter look, so all three directions can be seen
        const float cva = std::cos(-0.55f), sva = std::sin(-0.55f), cvb = std::cos(-0.32f), svb = std::sin(-0.32f);   // seen from a little above: what is near sits lower
        const float V[9] = {cva, 0, sva, svb * sva, cvb, -svb * cva, -cvb * sva, svb, cvb * cva};
        float T[9]; gMagenta.spaceMatrix(T);
        auto mul = [](const float* m, const float* p, float* q) { for (int r = 0; r < 3; r++) q[r] = m[r * 3] * p[0] + m[r * 3 + 1] * p[1] + m[r * 3 + 2] * p[2]; };
        auto mulT = [](const float* m, const float* p, float* q) { for (int r = 0; r < 3; r++) q[r] = m[r] * p[0] + m[3 + r] * p[1] + m[6 + r] * p[2]; };
        // a point of the space (after the turn) on screen; depth: 1 = towards you, -1 = away
        auto proj = [&](const float* p, float* depth) { float v[3]; mul(V, p, v); if (depth) *depth = -v[2]; return ImVec2(c.x + v[0] * R, c.y - v[1] * R); };
        struct Dot { int k; ImVec2 s; float depth; bool can; };
        Dot dots[MagentaSrc::kSlots]; int nd = 0;
        for (int k = 0; k < MagentaSrc::kSlots; k++) {
            const MagentaSrc::Slot& s = gMagenta.slots[k];
            if (s.preset.empty() && !s.text[0]) continue;
            float p[3] = {0, 0, 0};
            const bool can = gMagenta.shapes(k);
            if (can) gMagenta.placed(k, p);
            Dot d; d.k = k; d.can = can; d.s = proj(p, &d.depth);
            dots[nd++] = d;
        }
        if (gMagPick < 0 || gMagPick >= MagentaSrc::kSlots || (gMagenta.slots[gMagPick].preset.empty() && !gMagenta.slots[gMagPick].text[0])) gMagPick = nd ? dots[0].k : 0;
        { const int pk = gMagPick; std::sort(dots, dots + nd, [pk](const Dot& a, const Dot& b) { if ((a.k == pk) != (b.k == pk)) return b.k == pk; return a.depth < b.depth; }); }   // far ones first, the picked one on top

        ImGui::SetCursorScreenPos(ImVec2(c.x - S / 2, o.y));
        ImGui::InvisibleButton("##space", ImVec2(S, S));
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);          // the wheel moves the picked instrument nearer or further, not the page
        const bool hovS = ImGui::IsItemHovered();
        const ImGuiIO& io = ImGui::GetIO();
        static int grab = -2;                                   // -2 nothing · -1 turning the space · else that instrument
        int over = -1;
        if (hovS) { float best = 15.0f * 15.0f;
            for (int i = 0; i < nd; i++) { const float dx = io.MousePos.x - dots[i].s.x, dy = io.MousePos.y - dots[i].s.y, d2 = dx * dx + dy * dy; if (dots[i].can && (d2 < best || (d2 <= 15.0f * 15.0f && dots[i].k == gMagPick))) { best = dots[i].k == gMagPick ? -1.0f : d2; over = dots[i].k; } } }
        if (ImGui::IsItemActivated()) { grab = over; if (over >= 0) gMagPick = over; }
        // move an instrument: sideways and up on screen, or (Option, or the wheel) nearer and further
        auto moveView = [&](int k, float dvx, float dvy, float dvz, bool absolute, float ax, float ay) {
            MagentaSrc::Slot& s = gMagenta.slots[k];
            float pw[3], v[3]; mul(T, s.pos, pw); mul(V, pw, v);
            if (absolute) { v[0] = ax; v[1] = ay; } else { v[0] += dvx; v[1] += dvy; }
            v[2] += dvz;
            const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (len > 1.0f) { v[0] /= len; v[1] /= len; v[2] /= len; }
            mulT(V, v, pw); mulT(T, pw, s.pos);
        };
        if (ImGui::IsItemActive()) {
            if (grab >= 0) {
                if (io.KeyAlt) moveView(grab, 0, 0, io.MouseDelta.y / R, false, 0, 0);
                else moveView(grab, 0, 0, 0, true, (io.MousePos.x - c.x) / R, -(io.MousePos.y - c.y) / R);
            } else if (grab == -1) {
                gMagenta.yaw += io.MouseDelta.x * 0.012f;
                gMagenta.pitch = std::min(1.45f, std::max(-1.45f, gMagenta.pitch + io.MouseDelta.y * 0.012f));
            }
        }
        if (ImGui::IsItemDeactivated()) { grab = -2; gMagenta.save(); }
        if (hovS && io.MouseWheel != 0.0f && gMagenta.shapes(gMagPick)) { moveView(gMagPick, 0, 0, -io.MouseWheel * 0.06f, false, 0, 0); gMagenta.save(); }
        if (hovS && ImGui::IsMouseDoubleClicked(0)) {
            if (over >= 0) { MagentaSrc::Slot& s = gMagenta.slots[over]; s.pos[0] = s.pos[1] = s.pos[2] = 0; }   // back to the plain instrument
            else { gMagenta.yaw = gMagenta.pitch = 0; }
            gMagenta.save();
        }
        if (hovS && grab == -2 && gMagLearn == -2) {
            if (over >= 0) ImGui::SetTooltip("%s\ndrag to shape it · Option-drag or scroll for close / vast · double-click for the plain instrument", gMagenta.slots[over].preset.empty() ? gMagenta.slots[over].text : gMagenta.slots[over].label.c_str());
            else ImGui::SetTooltip("drag to turn the whole space: every instrument leans a new way together\ndouble-click to turn it back");
        }

        // the space itself: a sphere, its level ring, and the three directions
        dl->AddCircleFilled(c, R, W(0.03f), 64);
        dl->AddCircle(c, R, W(0.14f), 64);
        {
            ImVec2 prev; float pn = 0;
            for (int i = 0; i <= 64; i++) {
                const float a = i / 64.0f * 6.2831853f, p[3] = {std::cos(a), 0, std::sin(a)};
                float n; const ImVec2 q = proj(p, &n);
                if (i) dl->AddLine(prev, q, W(0.05f + 0.07f * ((n + pn) * 0.25f + 0.5f)));
                prev = q; pn = n;
            }
        }
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        for (int k = 0; k < 3; k++) {
            float a[3] = {0, 0, 0}, b[3] = {0, 0, 0}; a[k] = -1; b[k] = 1;
            float na, nb; const ImVec2 qa = proj(a, &na), qb = proj(b, &nb);
            dl->AddLine(qa, qb, W(0.09f));
            for (int e = 0; e < 2; e++) {
                const ImVec2 q = e ? qb : qa; const float n = e ? nb : na;
                const float dx = q.x - c.x, dy = q.y - c.y, l = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
                const ImVec2 ts = ImGui::CalcTextSize(kPole[k][e]);
                const ImVec2 at(q.x + dx / l * (ts.x / 2 + 6) - ts.x / 2, q.y + dy / l * (ts.y / 2 + 6) - ts.y / 2);
                dl->AddText(ImVec2(std::floor(at.x), std::floor(at.y)), W(0.34f + 0.16f * n), kPole[k][e]);
            }
        }
        // the instruments, far ones first
        for (int i = 0; i < nd; i++) {
            const Dot& d = dots[i];
            const MagentaSrc::Slot& s = gMagenta.slots[d.k];
            const bool pick = d.k == gMagPick, hot = d.k == over || d.k == grab;
            const float lvl = 0.45f + 0.55f * std::min(1.0f, s.w * 1.5f), dep = 0.75f + 0.25f * d.depth;
            const float r = (pick ? 6.5f : 5.0f) + 2.0f * d.depth;
            if (d.can) {
                float p[3]; gMagenta.placed(d.k, p);
                const float fl[3] = {p[0], 0, p[2]};            // where it stands on the level ring: a line down to it reads the height
                const ImVec2 f = proj(fl, nullptr);
                dl->AddLine(d.s, f, W(0.10f));
                dl->AddLine(c, f, W(0.07f));
                dl->AddCircleFilled(f, 1.5f, W(0.18f));
                dl->AddCircleFilled(d.s, r, pick ? IM_COL32(120, 190, 255, (int)(255 * dep)) : W(0.9f * lvl * dep), 24);
                if (pick || hot) dl->AddCircle(d.s, r + 4.0f, pick ? IM_COL32(120, 190, 255, 150) : W(0.35f), 32, 1.5f);
            } else dl->AddCircle(d.s, r + 1.0f, W(pick ? 0.7f : 0.35f), 24, 1.5f);
            const char* nm = s.preset.empty() ? magLayerName(s.text) : s.label.c_str();
            if (pick || hot) dl->AddText(ImVec2(std::floor(d.s.x + r + 8), std::floor(d.s.y - ImGui::GetFontSize() / 2)), W(pick ? 0.95f : 0.7f), nm);
        }
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, S));
        // under it: what the picked instrument has become, and how fast the space turns
        {
            const MagentaSrc::Slot& s = gMagenta.slots[gMagPick];
            const bool any = !s.preset.empty() || s.text[0];
            std::string line = any ? (s.preset.empty() ? magLayerName(s.text) : s.label.c_str()) : "add an instrument to shape it";
            if (any && !gMagenta.shapes(gMagPick)) line += "  ·  plays plain: only sounds from the list and recordings can be shaped";
            else if (any) {
                float p[3]; gMagenta.placed(gMagPick, p);
                bool said = false;
                for (int k = 0; k < 3; k++) if (std::fabs(p[k]) >= 0.08f) { char b[40]; snprintf(b, sizeof b, "  ·  %s %.0f", kPole[k][p[k] > 0], std::fabs(p[k]) * 100.0f); line += b; said = true; }
                if (!said) line += "  ·  plain";
            }
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const float bh = 24.0f;
            dl->PushClipRect(q, ImVec2(q.x + w - boxW - 44 - G, q.y + bh), true);
            dl->AddText(ImVec2(q.x, std::floor(q.y + (bh - ImGui::GetFontSize()) / 2)), W(0.6f), line.c_str());
            dl->PopClipRect();
            dl->AddText(ImVec2(q.x + w - boxW - 6 - ImGui::CalcTextSize("TURN").x, std::floor(q.y + (bh - ImGui::GetFontSize()) / 2)), W(0.3f), "TURN");
            if (gFontSmall) ImGui::PopFont();
            char tb2[8]; snprintf(tb2, sizeof tb2, "%.0f", gMagenta.turn);
            const float d = levelBox("##turn", ImVec2(q.x + w - boxW, q.y), bh, std::fabs(gMagenta.turn) / 20.0f, -1.0f, tb2, gMagenta.turn == 0.0f);
            if (d != 0) gMagenta.turn = std::min(20.0f, std::max(0.0f, gMagenta.turn + d * 20.0f));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("the space turns by itself while the music plays, so every instrument drifts\nthrough dark, bright, close and vast. Degrees a second: 3 is a full turn in two minutes.\nDouble-click for 0.");
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) gMagenta.turn = 0;
            if (ImGui::IsItemDeactivated()) gMagenta.save();
            ImGui::SetCursorScreenPos(q);
            ImGui::Dummy(ImVec2(w, bh));
        }
    }

    // ── body: the five channels the bed plays, and the music above them ──
    section("BODY", "the five channels: level, mute, solo");
    {
        static const char* kCh[NZONES] = {"Head", "Heart", "Belly", "Butt", "Feet"};
        const float mH = 30.0f, ZH = 28.0f, H = mH + 2 + NZONES * ZH, tb = 20.0f;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float x0 = o.x + LX, colW = laneW / (float)kMagHistN, midY = o.y + mH / 2;
        dl->AddRectFilled(o, ImVec2(o.x + HW, o.y + mH - 1), W(0.045f), 5);
        dl->AddText(ImVec2(o.x + G, std::floor(o.y + (mH - 1 - FS) / 2)), W(0.92f), "Music");
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        dl->AddText(ImVec2(o.x + HW - G - ImGui::CalcTextSize("stereo").x, std::floor(o.y + (mH - 1 - ImGui::GetFontSize()) / 2)), W(0.28f), "stereo");
        if (gFontSmall) ImGui::PopFont();
        dl->AddRectFilled(ImVec2(x0, o.y), ImVec2(x0 + laneW, o.y + mH - 1), W(0.035f), 4);
        for (int z = 0; z < NZONES; z++) dl->AddRectFilled(ImVec2(x0, o.y + mH + 2 + z * ZH + 1), ImVec2(x0 + laneW, o.y + mH + 2 + (z + 1) * ZH - 1), W(0.035f), 4);
        for (int i = 0; i < kMagHistN; i++) {
            const MagHist& h = gMagHist[(gMagHistAt + i) % kMagHistN];
            const float x = x0 + i * colW, a = 0.25f + 0.75f * (i / (float)kMagHistN);   // older = fainter
            const float mh = std::min(1.0f, std::sqrt(h.m) * 1.5f) * (mH / 2 - 3);
            if (mh > 0.4f) dl->AddRectFilled(ImVec2(x, midY - mh), ImVec2(x + std::max(1.0f, colW - 0.3f), midY + mh), W(0.85f * a));
            for (int z = 0; z < NZONES; z++) {
                const float v = std::min(1.0f, std::sqrt(h.z[z]) * 1.6f);
                if (v < 0.03f) continue;
                const float y = o.y + mH + 2 + z * ZH;
                dl->AddRectFilled(ImVec2(x, y + 3), ImVec2(x + colW + 0.5f, y + ZH - 3), IM_COL32(120, 190, 255, (int)(235 * v * a)));
            }
        }
        auto toggle = [&](const char* id, const char* letter, ImVec2 p, bool on, ImU32 onCol) {
            ImGui::SetCursorScreenPos(p);
            const bool hit = ImGui::InvisibleButton(id, ImVec2(tb, tb));
            const bool hov = ImGui::IsItemHovered();
            dl->AddRectFilled(p, ImVec2(p.x + tb, p.y + tb), on ? onCol : W(hov ? 0.12f : 0.06f), 4);
            const ImVec2 ts = ImGui::CalcTextSize(letter);
            dl->AddText(ImVec2(std::floor(p.x + (tb - ts.x) / 2), std::floor(p.y + (tb - ts.y) / 2)), on ? IM_COL32(10, 10, 10, 255) : W(hov ? 0.9f : 0.5f), letter);
            return hit;
        };
        bool touched = false;
        for (int z = 0; z < NZONES; z++) {
            ImGui::PushID(200 + z);
            const float y = o.y + mH + 2 + z * ZH;
            const ImVec2 h0(o.x, y + 1), h1(o.x + HW, y + ZH - 1);
            const bool audible = !gZoneMute[z] && (gZoneSolo < 0 || gZoneSolo == z);
            dl->AddRectFilled(h0, h1, W(0.045f), 5);
            dl->AddText(ImVec2(h0.x + G, std::floor(h0.y + (h1.y - h0.y - FS) / 2)), W(audible ? 0.92f : 0.4f), kCh[z]);
            const float bxr = h1.x - boxW - 3, tyy = std::floor(h0.y + (h1.y - h0.y - tb) / 2);
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            if (toggle("##m", "M", ImVec2(bxr - G / 2 - 2 * tb - 4, tyy), gZoneMute[z], W(0.9f))) { gZoneMute[z] = !gZoneMute[z]; touched = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("mute this channel");
            if (toggle("##s", "S", ImVec2(bxr - G / 2 - tb, tyy), gZoneSolo == z, kBlue)) { gZoneSolo = gZoneSolo == z ? -1 : z; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("solo: hear only this channel");
            if (gFontSmall) ImGui::PopFont();
            char vb[8]; snprintf(vb, sizeof vb, "%.0f", gZoneLvl[z] * 100.0f);
            const float d = levelBox("##zl", ImVec2(bxr, h0.y + 3), h1.y - h0.y - 6, gZoneLvl[z] / 1.5f, -1.0f, vb, !audible);
            if (d != 0) gZoneLvl[z] = std::min(1.5f, std::max(0.0f, gZoneLvl[z] + d * 1.5f));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("how much of the music this channel gets (100 = as the engine splits it). Double-click for 100.");
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { gZoneLvl[z] = 1.0f; touched = true; }
            if (ImGui::IsItemDeactivated()) touched = true;
            ImGui::PopID();
        }
        if (touched) savePiece();
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, H));
    }

    // ── sections: where the jam is, and a tap to go somewhere else ──
    section("SECTIONS", "tap one to go there");
    {
        const float ph = 36.0f;
        const double len = std::max(1.0, pieceLen());
        const ImVec2 o = ImGui::GetCursorScreenPos();
        double t = 0;
        for (int i = 0; i < (int)gPiece.size(); i++) {
            const MagBlock& b = gPiece[i];
            const float xa = o.x + (float)(t / len) * w + (i ? G / 4 : 0), xb = o.x + (float)((t + b.sec) / len) * w - (i + 1 < (int)gPiece.size() ? G / 4 : 0);
            const ImVec2 p(xa, o.y), p1(xb, o.y + ph);
            ImGui::PushID(400 + i);
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton("##go", ImVec2(std::max(4.0f, xb - xa), ph))) magScene(i);
            const bool hov = ImGui::IsItemHovered(), here = i == gPieceAt;
            if (hov && gMagLearn == -2) ImGui::SetTooltip("%s  ·  %d:%02d", b.name, (int)b.sec / 60, (int)b.sec % 60);
            dl->AddRectFilled(p, p1, W(hov ? 0.10f : 0.05f), 10);
            if (here) {                                  // how far through it
                const float f = clamp01((float)((gPieceT - t) / std::max(1.0f, b.sec)));
                dl->PushClipRect(p, ImVec2(p.x + (xb - xa) * f, p1.y), true);
                dl->AddRectFilled(p, p1, IM_COL32(120, 190, 255, 80), 10);
                dl->PopClipRect();
            }
            if (i < 8) learnable(MAG_SCENE0 + i);
            dl->PushClipRect(p, p1, true);
            dl->AddText(ImVec2(p.x + 12, std::floor(p.y + (ph - FS) / 2)), W(here ? 1.0f : 0.6f), b.name);
            dl->PopClipRect();
            ImGui::PopID();
            t += b.sec;
        }
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, ph));
    }

    // ── the rest sits folded: a line each, saying where it stands ──
    static bool openFeel = getenv("AVA_CREATE_OPEN") != nullptr, openPlay = openFeel, openCtl = openFeel;
    auto fold = [&](const char* title, const char* summary, bool* open) {
        ImGui::Dummy(ImVec2(0, G / 2));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(title);
        if (ImGui::InvisibleButton("##fold", ImVec2(w, RH))) *open = !*open;
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + RH), W(hov ? 0.07f : 0.035f), 6);
        const ImVec2 c(p.x + 14, p.y + RH / 2);
        if (*open) dl->AddTriangleFilled(ImVec2(c.x - 4, c.y - 2), ImVec2(c.x + 4, c.y - 2), ImVec2(c.x, c.y + 3), W(0.6f));
        else dl->AddTriangleFilled(ImVec2(c.x - 2, c.y - 4), ImVec2(c.x - 2, c.y + 4), ImVec2(c.x + 3, c.y), W(0.45f));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        const float sf = ImGui::GetFontSize();
        dl->AddText(ImVec2(p.x + 28, p.y + (RH - sf) / 2), W(*open ? 0.8f : 0.55f), title);
        dl->PushClipRect(p, ImVec2(p.x + w - G, p.y + RH), true);
        dl->AddText(ImVec2(p.x + 28 + ImGui::CalcTextSize(title).x + 12, p.y + (RH - sf) / 2), W(0.26f), summary);
        dl->PopClipRect();
        if (gFontSmall) ImGui::PopFont();
        if (*open) ImGui::Dummy(ImVec2(0, G / 2));
        return *open;
    };
    ImGui::Dummy(ImVec2(0, 2 * G - G / 2));

    // ── arrange: every sound against every section, for when you want to shape the whole jam ──
    static bool openArr = getenv("AVA_CREATE_OPEN") != nullptr;
    if (fold("ARRANGE", "every sound in every section: drag a clip up or down, click a section to tune it", &openArr)) {
        {
            const int NT = MagentaSrc::kSlots, NB = (int)gPiece.size();
            const float rulerH = 16.0f, secH = 24.0f, LH = 30.0f;
            const double len = std::max(1.0, pieceLen());
            const ImVec2 o = ImGui::GetCursorScreenPos();
            const float x0 = o.x + LX, yS = o.y + rulerH, yL = yS + secH + 2, H = rulerH + secH + 2 + NT * LH;
            const int liveSec = gPieceSel >= 0 ? gPieceSel : (gPiecePlaying ? gPieceAt : -1);
            // the ruler: click or drag to move the playhead
            ImGui::SetCursorScreenPos(ImVec2(x0, o.y));
            ImGui::InvisibleButton("##ruler", ImVec2(laneW, rulerH));
            if (ImGui::IsItemActive()) pieceSeek((ImGui::GetIO().MousePos.x - x0) / laneW * len);
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            {
                const int step = len > 600 ? 120 : len > 240 ? 60 : 30;
                for (int ts = 0; ts < (int)len; ts += step) {
                    char tb[12]; snprintf(tb, sizeof tb, "%d:%02d", ts / 60, ts % 60);
                    const float x = x0 + (float)(ts / len) * laneW;
                    dl->AddLine(ImVec2(x, o.y + rulerH - 4), ImVec2(x, o.y + rulerH), W(0.25f));
                    dl->AddText(ImVec2(x + 4, o.y), W(0.3f), tb);
                }
            }
            std::vector<float> bx(NB + 1);
            { double t = 0; for (int i = 0; i < NB; i++) { bx[i] = x0 + (float)(t / len) * laneW; t += gPiece[i].sec; } bx[NB] = x0 + laneW; }
            // the sections: click to tune one, drag its right edge for length, right-click for more
            int doDup = -1, doDel = -1;
            for (int i = 0; i < NB; i++) {
                MagBlock& b = gPiece[i];
                ImGui::PushID(1000 + i);
                const ImVec2 r0(bx[i] + 1, yS), r1(bx[i + 1] - 1, yS + secH);
                const bool sel = i == gPieceSel, here = gPiecePlaying && i == gPieceAt;
                ImGui::SetCursorScreenPos(r0);
                if (ImGui::InvisibleButton("##sec", ImVec2(std::max(4.0f, r1.x - r0.x - 6), secH))) {
                    gPieceSel = sel ? -1 : i;
                    if (gPieceSel >= 0) { gMagScene = -1; gMagenta.setTargets(b.w, MagentaSrc::kSlots); }
                }
                const bool hov = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked(1)) { gPieceSel = i; ImGui::OpenPopup("##blk"); }
                if (hov && gMagLearn == -2) ImGui::SetTooltip("%s  ·  %d:%02d\nclick to tune it, right-click for more", b.name, (int)b.sec / 60, (int)b.sec % 60);
                dl->AddRectFilled(r0, r1, sel ? IM_COL32(90, 165, 255, 120) : W(here ? 0.16f : hov ? 0.11f : 0.07f), 5);
                if (i < 8) learnable(MAG_SCENE0 + i);
                dl->PushClipRect(r0, r1, true);
                dl->AddText(ImVec2(r0.x + 8, r0.y + (secH - ImGui::GetFontSize()) / 2), W(sel || here ? 0.98f : 0.7f), b.name);
                dl->PopClipRect();
                ImGui::SetCursorScreenPos(ImVec2(r1.x - 6, yS));
                ImGui::InvisibleButton("##edge", ImVec2(8, secH));
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW); dl->AddLine(ImVec2(r1.x - 2, r0.y + 4), ImVec2(r1.x - 2, r1.y - 4), W(0.8f), 2.0f); }
                if (ImGui::IsItemActive()) b.sec = std::min(1200.0f, std::max(5.0f, b.sec + ImGui::GetIO().MouseDelta.x / laneW * (float)len));
                if (ImGui::IsItemDeactivated()) savePiece();
                if (ImGui::BeginPopup("##blk")) {
                    ImGui::SetNextItemWidth(160);
                    if (ImGui::InputText("##bn", b.name, sizeof b.name)) savePiece();
                    ImGui::SetNextItemWidth(160);
                    if (ImGui::DragFloat("##bs", &b.sec, 1.0f, 5.0f, 1200.0f, "%.0f seconds")) b.sec = std::min(1200.0f, std::max(5.0f, b.sec));
                    if (ImGui::IsItemDeactivatedAfterEdit()) savePiece();
                    if (ImGui::MenuItem("Duplicate")) doDup = i;
                    if (ImGui::MenuItem("Delete", nullptr, false, NB > 1)) doDel = i;
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (gFontSmall) ImGui::PopFont();
            // the tracks
            for (int k = 0; k < NT; k++) {
                MagentaSrc::Slot& s = gMagenta.slots[k];
                ImGui::PushID(k);
                const bool rec = !s.preset.empty();
                const bool empty = !rec && !s.text[0];
                const float y = yL + k * LH;
                const ImVec2 h0(o.x, y + 1), h1(o.x + HW, y + LH - 1);
                const float ty = std::floor(h0.y + (h1.y - h0.y - FS) / 2);
                auto setLevel = [&](float v) {
                    s.w = s.target = clamp01(v); gMagScene = -1;
                    if (gPieceSel >= 0 && gPieceSel < NB) gPiece[gPieceSel].w[k] = s.target;   // tuning the selected section
                };
                ImGui::SetCursorScreenPos(h0);
                if (empty) {
                    if (ImGui::InvisibleButton("##add", ImVec2(HW, LH - 2))) { adding = k; ImGui::OpenPopup("##layer"); }
                    const bool hov = ImGui::IsItemHovered();
                    dl->AddRect(h0, h1, W(hov ? 0.30f : 0.09f), 5);
                    const float cx = h0.x + G + 5, cy = (h0.y + h1.y) / 2, a = hov ? 0.9f : 0.35f;
                    dl->AddLine(ImVec2(cx - 5, cy), ImVec2(cx + 5, cy), W(a), 1.5f);
                    dl->AddLine(ImVec2(cx, cy - 5), ImVec2(cx, cy + 5), W(a), 1.5f);
                    dl->AddText(ImVec2(h0.x + G + 18, ty), W(a), "Add a sound");
                    dl->AddLine(ImVec2(x0, y + LH / 2), ImVec2(x0 + laneW, y + LH / 2), W(0.04f));
                } else {
                    dl->AddRectFilled(h0, h1, W(0.045f), 5);
                    if (ImGui::InvisibleButton("##name", ImVec2(HW - boxW - G, LH - 2)) || ImGui::IsItemClicked(1)) { adding = -1; ImGui::OpenPopup("##layer"); }
                    const bool nh = ImGui::IsItemHovered();
                    if (nh) ImGui::SetTooltip("%s\nclick to change the sound", rec ? "a recording: the model has listened to all of it" : s.text);
                    const char* nm = rec ? s.label.c_str() : magLayerName(s.text);
                    dl->PushClipRect(h0, ImVec2(h1.x - boxW - G, h1.y), true);
                    dl->AddText(ImVec2(h0.x + G, ty), W(nh ? 1.0f : (s.w > 0.004f ? 0.92f : 0.55f)), nm);
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    dl->AddText(ImVec2(h0.x + G + ImGui::GetFont()->CalcTextSizeA(FS, FLT_MAX, 0, nm).x + G, std::floor(h0.y + (h1.y - h0.y - ImGui::GetFontSize()) / 2)), W(0.28f), rec ? "recording" : s.text);
                    if (gFontSmall) ImGui::PopFont();
                    dl->PopClipRect();
                    char vb[8]; snprintf(vb, sizeof vb, "%.0f", s.w * 100.0f);
                    const float d = levelBox("##lvl", ImVec2(h1.x - boxW - 3, h0.y + 3), h1.y - h0.y - 6, s.w, std::fabs(s.target - s.w) > 0.004f ? s.target : -1.0f, vb, s.w < 0.004f);
                    if (d != 0) setLevel(s.target + d);
                    if (ImGui::IsItemDeactivated()) { gMagenta.save(); savePiece(); }
                    if (ImGui::IsItemHovered() && gMagLearn == -2 && !gMagBind[MAG_FADER0 + k].kind) ImGui::SetTooltip("how much of it plays now: drag");
                    learnable(MAG_FADER0 + k);
                    // its clips: one in each section, as tall as the sound is loud there
                    for (int i = 0; i < NB; i++) {
                        ImGui::PushID(i);
                        float& v = gPiece[i].w[k];
                        const ImVec2 c0(bx[i] + 1, y + 1), c1(bx[i + 1] - 1, y + LH - 1);
                        ImGui::SetCursorScreenPos(c0);
                        ImGui::InvisibleButton("##clip", ImVec2(std::max(2.0f, c1.x - c0.x), c1.y - c0.y));
                        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
                        bool changed = false;
                        if (act && ImGui::GetIO().MouseDelta.y != 0) { v = clamp01(v - ImGui::GetIO().MouseDelta.y / (ImGui::GetIO().KeyShift ? 400.0f : 90.0f)); changed = true; }
                        if (hov && ImGui::IsMouseDoubleClicked(0)) { v = v > 0.004f ? 0.0f : 0.6f; changed = true; savePiece(); }
                        if (changed && i == liveSec) { s.target = v; gMagScene = -1; }      // the section that is sounding follows, eased
                        if (ImGui::IsItemDeactivated()) savePiece();
                        if ((hov || act) && gMagLearn == -2) ImGui::SetTooltip("%s in %s: %.0f\ndrag up or down, double-click for off / on", nm, gPiece[i].name, v * 100.0f);
                        dl->AddRectFilled(c0, c1, W(act ? 0.10f : hov ? 0.075f : 0.035f), 4);
                        if (v > 0.004f) {
                            const float hgt = std::max(2.0f, (c1.y - c0.y - 4) * v);
                            dl->AddRectFilled(ImVec2(c0.x + 2, c1.y - 2 - hgt), ImVec2(c1.x - 2, c1.y - 2), i == gPieceSel ? IM_COL32(120, 190, 255, (int)(110 + 130 * v)) : W(0.22f + 0.5f * v), 3);
                        }
                        ImGui::PopID();
                    }
                }
                soundPopup(k);
                ImGui::PopID();
            }
            if (doDup >= 0) { gPiece.insert(gPiece.begin() + doDup, gPiece[doDup]); savePiece(); }
            if (doDel >= 0 && gPiece.size() > 1) { gPiece.erase(gPiece.begin() + doDel); gPieceSel = -1; gPieceAt = -1; savePiece(); }
            const float px = x0 + (float)(std::min(gPieceT, len) / len) * laneW;                // playhead
            dl->AddLine(ImVec2(px, o.y + 4), ImVec2(px, o.y + H), IM_COL32(255, 255, 255, gPiecePlaying ? 240 : 110), 1.5f);
            dl->AddTriangleFilled(ImVec2(px - 4, o.y + 2), ImVec2(px + 4, o.y + 2), ImVec2(px, o.y + 8), W(gPiecePlaying ? 0.95f : 0.45f));
            ImGui::SetCursorScreenPos(o);
            ImGui::Dummy(ImVec2(w, H));

            // add a section, loop, where it is
            ImGui::Dummy(ImVec2(0, G / 2));
            const ImVec2 q0 = ImGui::GetCursorScreenPos();
            if (ImGui::Button("+ Section", ImVec2(96, RH))) {       // a new section holding the levels as they are now
                MagBlock b = {};
                snprintf(b.name, sizeof b.name, "Section %d", (int)gPiece.size() + 1);
                for (int k = 0; k < NT; k++) b.w[k] = gMagenta.slots[k].target;
                b.sec = 45;
                gPiece.insert(gPiece.begin() + (gPieceSel >= 0 && gPieceSel < (int)gPiece.size() ? gPieceSel + 1 : (int)gPiece.size()), b);
                savePiece();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("add a section holding the levels as they are now");
            ImGui::SameLine(0, 2 * G);
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, q0.y + (RH - FH) / 2));
            if (ImGui::Checkbox("Loop", &gPieceLoop)) savePiece();
            {
                char tl[40]; snprintf(tl, sizeof tl, "%d:%02d / %d:%02d", (int)gPieceT / 60, (int)gPieceT % 60, (int)len / 60, (int)len % 60);
                const ImVec2 ts = ImGui::CalcTextSize(tl);
                const float ty = q0.y + (RH - FS) / 2;
                dl->AddText(ImVec2(q0.x + w - ts.x, ty), W(0.42f), tl);
                if (gPieceSel >= 0 && gPieceSel < (int)gPiece.size()) {
                    char tn[40]; snprintf(tn, sizeof tn, "tuning %s", gPiece[gPieceSel].name);
                    dl->AddText(ImVec2(q0.x + w - ts.x - 2 * G - ImGui::CalcTextSize(tn).x, ty), IM_COL32(140, 200, 255, 255), tn);
                }
            }
            ImGui::SetCursorScreenPos(ImVec2(q0.x, q0.y + RH));
        }
    }
    // ── feel ──
    char sum[160];
    snprintf(sum, sizeof sum, "wander %.2f  ·  drums %s  ·  level %.0f dB  ·  sections arrive in %.0f s", gMagenta.chaos, gMagenta.drums ? "on" : "off", gMagenta.levelDb, gMagenta.glideSec);
    if (gMagLearn != -2) openFeel = true;           // LEARN needs its sliders in reach
    if (fold("FEEL", sum, &openFeel)) {
        if (st != MagentaSrc::Off) {
            if (gFontSmall) ImGui::PushFont(gFontSmall);
            if (ImGui::SmallButton("Unload the music model")) {
                if (gRec.on()) { gMagRecFolder = gRec.stop(); gMagRecMsg = gMagRecFolder.empty() ? "too short to keep" : ""; }
                wantPlay = false; gPiecePlaying = false; gMagenta.save(); gMagenta.power(false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("frees about 3 GB of memory; play loads it again");
            if (gFontSmall) ImGui::PopFont();
        }
        // label on the left, the slider in the middle, its value on the right: two to a row
        const float half = std::floor((w - 2 * G) / 2.0f), labW = 132.0f, valW2 = 58.0f;
        auto feel = [&](const char* label, const char* id, float* v, float lo, float hi, const char* fmt, int ctl, const char* tip, bool second) {
            static ImVec2 rowP;                             // where this row began: the second column starts at a fixed x
            if (second) { ImGui::SameLine(); ImGui::SetCursorScreenPos(ImVec2(rowP.x + half + 2 * G, rowP.y)); }
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (!second) rowP = p0;
            dl->AddText(ImVec2(p0.x, p0.y + (FH - FS) / 2), W(0.62f), label);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + labW, p0.y));
            ImGui::SetNextItemWidth(half - labW - valW2);
            ImGui::SliderFloat(id, v, lo, hi, "");
            { char vb[24]; snprintf(vb, sizeof vb, fmt, *v);
              ImVec2 ts = ImGui::CalcTextSize(vb);
              dl->AddText(ImVec2(p0.x + half - ts.x, p0.y + (FH - FS) / 2), W(0.9f), vb); }
            if (tip && ImGui::IsItemHovered() && gMagLearn == -2 && (ctl < 0 || !gMagBind[ctl].kind)) ImGui::SetTooltip("%s", tip);
            if (ctl >= 0) learnable(ctl);
        };
        feel("Wander", "##chaos", &gMagenta.chaos, 0.6f, 1.8f, "%.2f", MAG_CHAOS, "low: steady and repeating. high: restless, surprising", false);
        feel("Hold to the sounds", "##fs", &gMagenta.followStyle, 0.0f, 6.0f, "%.1f", MAG_SOURCES, "how strictly it stays in the sound of the tracks", true);
        feel("Hold to notes", "##fn", &gMagenta.followNotes, 0.0f, 8.0f, "%.1f", MAG_NOTES, "how strictly it follows the notes you hold", false);
        feel("Level", "##lvl", &gMagenta.levelDb, -30.0f, 6.0f, "%.0f dB", MAG_LEVEL, nullptr, true);
        feel("Sections arrive in", "##glide", &gMagenta.glideSec, 0.5f, 30.0f, "%.0f s", -1, "how long the levels take to reach the next section", false);
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetItemRectMin().x - 132.0f + half + 2 * G, ImGui::GetItemRectMin().y));
        ImGui::Checkbox("Drums", &gMagenta.drums);
        ImGui::SameLine(0, 2 * G);
        ImGui::Checkbox("Silent until played", &gMagenta.gate);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("the music only sounds while a note or a pad is held");
    }

    // ── playing it ──
    const int held = gMagenta.heldNotes();
    snprintf(sum, sizeof sum, "%s %s  ·  octagon %s  ·  keyboard %s  ·  %d held", kMagKeys[gMagKey], kMagChords[gMagChord], gMagOctagon ? "on" : "off", gMagKeys ? "on" : "off", held);
    if (fold("PLAYING", sum, &openPlay)) {
        if (ImGui::Checkbox("Octagon", &gMagOctagon)) saveMagMidi();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("each pad of the bed holds one note of a chord: FEET the root, BUTT the fifth, up to HEAD");
        ImGui::SameLine(0, G);
        ImGui::SetNextItemWidth(64);
        if (ImGui::BeginCombo("##key", kMagKeys[gMagKey])) {
            for (int k = 0; k < 12; k++) if (ImGui::Selectable(kMagKeys[k], k == gMagKey)) { gMagKey = k; saveMagMidi(); }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0, G);
        ImGui::SetNextItemWidth(130);
        if (ImGui::BeginCombo("##chord", kMagChords[gMagChord])) {
            for (int k = 0; k < 4; k++) if (ImGui::Selectable(kMagChords[k], k == gMagChord)) { gMagChord = k; saveMagMidi(); }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0, 2 * G);
        if (ImGui::Checkbox("Keyboard", &gMagKeys)) { saveMagMidi(); if (!gMagKeys) gMagenta.allNotesOff(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("MIDI notes from 48 up are the harmony; the body pads (36-47) still strike the bed");
        ImGui::SameLine(0, 2 * G);
        char hb[32]; snprintf(hb, sizeof hb, held == 1 ? "1 note held" : "%d notes held", held);
        ImGui::TextColored(ImVec4(1, 1, 1, held ? 0.9f : 0.3f), "%s", held ? hb : "no notes held");
    }

    // ── controller ──
    if (fold("CONTROLLER", "faders 77-82 tracks  ·  83 wander  ·  84 level  ·  knobs 13, 14 hold  ·  notes 24-31 sections", &openCtl)) {
        const bool learning = gMagLearn != -2;
        if (learning) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.62f, 0.25f, 0.6f));
        if (ImGui::Button(learning ? "Learning" : "Learn", ImVec2(96, RH))) gMagLearn = learning ? -2 : -1;
        if (learning) ImGui::PopStyleColor();
        ImGui::SameLine(0, G);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + (RH - FS) / 2));
        small(gMagLearn == -1 ? "click a fader, a slider or a scene" : gMagLearn >= 0 ? "now move a knob, or hit a pad" : "bind any control to your own knobs and pads");
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(p.x - 96 - G + w - 110, p.y + (RH - FH) / 2));
        if (ImGui::Button("Reset mapping", ImVec2(110, 0))) { magDefaultBinds(); saveMagMidi(); }
    }
    ImGui::Dummy(ImVec2(0, 2 * G));
}

// ───────── the frame every page shares ─────────
// The header across the top (the mark, AUDIO · VISUAL · ARTIFACT in the middle,
// settings at the right), the bed in the centre of the window, always the same
// size, a card of controls on each side of it, and the transport underneath.
struct Shell { float M, top, bottom, LW, RW; ImVec2 C; float R; };
static Shell shellGeom(float W_, float H_) {
    Shell s;
    s.M = 28.0f; s.top = 112.0f; s.bottom = H_ - 104.0f;
    s.LW = std::min(400.0f, std::max(330.0f, W_ * 0.25f));
    s.RW = std::min(360.0f, std::max(310.0f, W_ * 0.23f));
    const float ax0 = s.M + s.LW + 28, ax1 = W_ - s.M - s.RW - 28;
    s.C = ImVec2(std::floor(W_ / 2), std::floor((s.top + s.bottom) / 2));
    // the bed's glass reaches 0.87 R: clear of both cards, and of the row of
    // engine modes above it
    s.R = std::max(60.0f, std::min(std::min(s.C.x - ax0, ax1 - s.C.x) * 0.96f, (s.bottom - s.top) / 2 * 0.92f));
    return s;
}
static void drawShellHeader(ImDrawList* dl, float W_) {
    ImFont* F = ImGui::GetFont();
    auto K = [](float a) { return IM_COL32(255, 255, 255, (int)(a * 255)); };
    // only the sizes the fonts were made at: a scaled-down glyph picks up its neighbour in the atlas
    auto ff = [&](float& size) -> ImFont* { if (size <= 14.6f && gFontSmall) { size = gFontSmall->FontSize; return gFontSmall; } if (size < 20.0f) size = F->FontSize; return F; };
    auto spacedW = [&](const char* t, float size, float tr) { ImFont* f = ff(size); float x = 0; for (const char* c = t; *c; c++) { const char s[2] = {*c, 0}; x += f->CalcTextSizeA(size, FLT_MAX, 0, s).x + tr; } return x - tr; };
    auto spaced = [&](ImVec2 p, ImU32 col, const char* t, float size, float tr) { ImFont* f = ff(size); float x = p.x; for (const char* c = t; *c; c++) { const char s[2] = {*c, 0}; dl->AddText(f, size, ImVec2(std::floor(x), std::floor(p.y)), col, s); x += f->CalcTextSizeA(size, FLT_MAX, 0, s).x + tr; } };
    auto spacedC = [&](ImVec2 c, ImU32 col, const char* t, float size, float tr) { float sz = size; ff(sz); spaced(ImVec2(c.x - spacedW(t, size, tr) / 2, c.y - sz / 2), col, t, size, tr); };
    static const char* modes[3] = {"AUDIO", "VISUAL", "ARTIFACT"};
    const float cw = 168, ch = 42, x0 = std::floor(W_ / 2 - 1.5f * cw), y0 = 24;
    const bool art = gMode >= 2;      // OmniSynth (3) and Orbits (4) are two of Artifact's pages
    for (int t = 0; t < 3; t++) {
        const ImVec2 a(x0 + t * cw, y0), b(a.x + cw, a.y + ch);
        ImGui::SetCursorScreenPos(a);
        char id[16]; snprintf(id, sizeof id, "##cm%d", t);
        if (ImGui::InvisibleButton(id, ImVec2(cw, ch))) { if (t != 2) gMode = t; else if (!art) { gArtifactTab = 3; gMode = 2; } }      // Artifact always opens on Create; Tune and OmniSynth are one tap further
        const bool on = t == 2 ? art : t == gMode;
        if (on) dl->AddRectFilled(ImVec2(a.x + 6, a.y), ImVec2(b.x - 6, b.y), K(1), ch / 2);
        spacedC(ImVec2(a.x + cw / 2, a.y + ch / 2), on ? IM_COL32(10, 10, 10, 255) : K(ImGui::IsItemHovered() ? 1.0f : 0.8f), modes[t], 15.0f, 2.6f);
        if (t == 2 && !on && (gOmni.orbit.load() || gOrb.run.load())) dl->AddCircleFilled(ImVec2(b.x - 10, a.y + ch / 2), 3, K(0.9f));      // its lights are still travelling
    }
    if (art) {
        // Artifact's own pages, under its word
        // (the sounds live inside Create; playing a set lives in Audio)
        static const char* subs[4] = {"CREATE", "TUNE", "OMNISYNTH", "ORBITS"};
        static const int tabOf[4] = {3, 0, -1, -1};      // -1: OmniSynth, Orbits
        if (gArtifactTab != 0) gArtifactTab = 3;
        float tw = 0; for (const char* s : subs) tw += spacedW(s, 11.5f, 1.6f) + 28; tw -= 28;
        float x = std::floor(W_ / 2 - tw / 2);
        for (int t = 0; t < 4; t++) {
            const float w1 = spacedW(subs[t], 11.5f, 1.6f);
            ImGui::SetCursorScreenPos(ImVec2(x - 8, 72));
            char id[16]; snprintf(id, sizeof id, "##cs%d", t);
            if (ImGui::InvisibleButton(id, ImVec2(w1 + 16, 22))) { if (t >= 2) gMode = t + 1; else { gMode = 2; gArtifactTab = tabOf[t]; } }
            const bool on = t >= 2 ? gMode == t + 1 : gMode == 2 && tabOf[t] == gArtifactTab;
            spaced(ImVec2(x, 77), K(on ? 0.9f : ImGui::IsItemHovered() ? 0.7f : 0.38f), subs[t], 11.5f, 1.6f);
            if (on) dl->AddLine(ImVec2(x, 93), ImVec2(x + w1, 93), K(0.85f), 1.5f);
            else if ((t == 2 && gOmni.orbit.load()) || (t == 3 && gOrb.run.load())) dl->AddCircleFilled(ImVec2(x + w1 + 10, 84), 2.5f, K(0.9f));
            x += w1 + 28;
        }
    }
    const ImVec2 sc(W_ - 28.0f - 12, 45);
    ImGui::SetCursorScreenPos(ImVec2(sc.x - 16, sc.y - 16));
    if (ImGui::InvisibleButton("##cset", ImVec2(32, 32))) gShowHealth = !gShowHealth;
    dl->AddCircleFilled(sc, ImGui::IsItemHovered() ? 11.5f : 10.0f, K(1), 32);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Settings");
}

#include "resonance.inc"
static void drawSoundsBody(float w, int part);
// ───────── Artifact > Create: the composer ─────────
// One light page: the composition on the left (what the journey is, how its
// intensity moves over time, the instruments and how each one leans), the bed
// in the middle coloured by section, the output and the five sections on the
// right, the transport along the bottom. An instrument's "..." opens its shape:
// how it is played, and its lean turned about an axis.
static float gMagWheelSave = 0;     // the grid was scrolled: save once the wheel has rested
static bool composerDrums(const char* t) {
    for (const char* drum : kMagBank[0].t) if (!strcmp(t, drum)) return true;
    return false;
}

static void composerSound(int k, const char* text, bool adding) {
    auto& s = gMagenta.slots[k];
    if (!s.preset.empty()) gMagenta.slotRecording(k, "");
    if (adding) { s = MagentaSrc::Slot(); s.target = 0.5f; }
    s.leaving = false;
    snprintf(s.text, sizeof s.text, "%s", text);
    s.text2[0] = s.name[0] = 0;
    if (composerDrums(text)) gMagenta.drums = true;
    gMagPick = k;
    gMagenta.commitPrompts();
    gMagenta.save();
}

static void composerWeight(int k, float weight) {
    auto& s = gMagenta.slots[k];
    s.w = s.target = weight;
    if (gMagenta.mrt3() && weight > 0 && (composerDrums(s.text) || composerDrums(s.text2)))
        gMagenta.drums = true;
    gMagPick = k;
}

static void bendJourney(float d) {
    if (gCurve.empty()) return;
    const double len = std::max(1.0, pieceLen());
    auto clamp01 = [](float v) { return std::min(1.0f, std::max(0.0f, v)); };
    const float pt = clamp01((float)(gPieceT / len)), c = curveAt(pt);
    const float t2 = std::min(1.0f, pt + std::max(0.04f, (float)(20.0 / len)));
    const float c2 = clamp01(curveAt(t2) + d);
    std::vector<ImVec2> nc;
    for (const ImVec2& p2 : gCurve) if (p2.x < pt - 0.005f) nc.push_back(p2);
    if (nc.empty()) nc.push_back(ImVec2(0, pt < 0.005f ? gCurve.front().y : curveAt(0)));
    if (pt >= 0.005f && pt < t2 - 0.01f) nc.push_back(ImVec2(pt, c));
    if (t2 < 0.995f) nc.push_back(ImVec2(t2, c2));
    for (const ImVec2& p2 : gCurve) if (p2.x > t2 + 0.005f && p2.x < 0.9999f) nc.push_back(p2);
    nc.push_back(ImVec2(1, t2 < 0.995f ? gCurve.back().y : c2));
    while (nc.size() > 24) nc.erase(nc.begin() + 1);
    gCurve = nc; savePiece();
}

#if defined(__APPLE__) && defined(__arm64__)
#include "cue_music.inc"
#endif

// The music model is fixed while the app runs (MRT2 and MRT3 keep separate pieces and
// engines), so changing it restarts AVA OS: the choice is written to model.txt, read at
// the next start when the launch itself does not say (AVA_MRT3 / AVA_MRT3_PYTHON).
#ifdef __APPLE__
static bool mrt3Available(std::string* why) {
    const char* home = getenv("MAGENTA_HOME"); const char* h = getenv("HOME");
    const std::string root = home ? std::string(home) + "/magenta-rt-v3" : std::string(h ? h : "") + "/Documents/Magenta/magenta-rt-v3";
    if (access((root + "/models/mrt3_base/mrt3_base.mlxfn").c_str(), R_OK) != 0) { if (why) *why = "MRT3 is not downloaded: mrt models download mrt3_base"; return false; }
    return true;
}
static void modelPrefAtLaunch() {
    if (getenv("AVA_MRT3") || getenv("AVA_MRT3_PYTHON") || getenv("AVA_SHOT")) return;
    char w[16] = {0};
    if (FILE* f = fopen(appSupportFile("model.txt").c_str(), "r")) { if (!fgets(w, sizeof w, f)) w[0] = 0; fclose(f); }
    if (strncmp(w, "mrt3", 4) != 0 || !mrt3Available(nullptr)) return;
    setenv("AVA_MRT3", "1", 1);
    // without the in-app engine it runs on a Python worker: the places the launcher looks
    const std::string h = getenv("HOME") ? getenv("HOME") : "";
    if (access(appSupportFile("magenta/libava_a2a.dylib").c_str(), R_OK) != 0)
        for (const char* py : {"/magenta-rt/.venv/bin/python", "/Jammer/.venv/bin/python"})
            if (access((h + py).c_str(), X_OK) == 0) { setenv("AVA_MRT3_PYTHON", (h + py).c_str(), 1); break; }
}
static void relaunchWithModel(bool mrt3) {
    if (FILE* f = fopen(appSupportFile("model.txt").c_str(), "w")) { fputs(mrt3 ? "mrt3\n" : "mrt2\n", f); fclose(f); }
    char exe[4096]; uint32_t sz = sizeof exe;
    if (_NSGetExecutablePath(exe, &sz) != 0) return;
    std::string app = exe;
    const size_t cut = app.rfind("/Contents/MacOS/");
    if (cut == std::string::npos) return;
    app.resize(cut);
    // a helper waits for this AVA OS to finish quitting (it lets go of the audio first), then opens it again
    char script[256];
    snprintf(script, sizeof script, "while kill -0 %d 2>/dev/null; do sleep 0.2; done; exec /usr/bin/open -- \"$0\"", (int)getpid());
    const pid_t pid = fork();
    if (pid == 0) {
        setsid();
        unsetenv("AVA_MRT3"); unsetenv("AVA_MRT3_PYTHON");
        execl("/bin/sh", "sh", "-c", script, app.c_str(), (char*)nullptr);
        _exit(127);
    }
    if (pid > 0) gQuit.store(true);
}
#endif

static float& gGridViewTurn = gMagenta.viewTurn;     // the instrument panel: how far the eye has been walked round the grid (kept with the piece, on the "grid" line)
static void drawComposer(ImDrawList* dl, float W_, float H_) {
    ImGuiIO& io = ImGui::GetIO();
    ImFont* F = ImGui::GetFont();
    const float FS = ImGui::GetFontSize();
    auto K = [](float a) { return IM_COL32(255, 255, 255, (int)(a * 255)); };   // the ink: white on the app's dark
    const ImU32 kCard = IM_COL32(16, 16, 18, 245), kLine = IM_COL32(255, 255, 255, 10), kWhite = IM_COL32(10, 10, 10, 255);   // kWhite: text on a filled (white) pill
    auto P = [](int a) { return IM_COL32(120, 190, 255, a); };
    static const char* kZoneName[NZONES] = {"HEAD", "HEART", "BELLY", "BUTT", "FEET"};
    static const char* kFam[11] = {"DRUMS", "BASS", "KEYS", "STRINGS", "WINDS", "TEXTURE", "CELLO", "CELLO", "OCEAN", "RAIN", "BED"};
    static const char* kPlayed[MagentaSrc::kArtic] = {"BOW", "PLUCK", "STRIKE", "SWELL", "GLIDE"};
    const int NI = MagentaSrc::kSlots - 1;            // five instruments; the sixth source is the journey's description

    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));

    auto clamp01 = [](float v) { return std::min(1.0f, std::max(0.0f, v)); };
    auto up = [](std::string t) { for (char& c : t) c = (char)toupper((unsigned char)c); return t; };
    // only the sizes the fonts were made at: a scaled-down glyph picks up its neighbour in the atlas
    auto ff = [&](float& size) -> ImFont* { if (size <= 14.6f && gFontSmall) { size = gFontSmall->FontSize; return gFontSmall; } if (size < 20.0f) size = F->FontSize; else if (gFontBig) return gFontBig; return F; };
    auto textW = [&](const char* t, float size) { ImFont* f = ff(size); return f->CalcTextSizeA(size, FLT_MAX, 0, t).x; };
    auto text = [&](ImVec2 p, ImU32 c, const char* t, float size) { ImFont* f = ff(size); dl->AddText(f, size, ImVec2(std::floor(p.x), std::floor(p.y)), c, t); };
    bool plain = false;      // the canvas and TOOLS write the same way: sentence case, no spread letters
    auto calmCase = [](const char* t) { std::string o; bool first = true; for (const char* c = t; *c;) { std::string w; while (*c && *c != ' ') w += *c++; bool keep = false; for (char ch : w) keep |= (ch >= '0' && ch <= '9') || ch == '#'; for (char& ch : w) if (!keep) { ch = (char)(first ? toupper((unsigned char)ch) : tolower((unsigned char)ch)); if (isalpha((unsigned char)ch)) first = false; } first = false; o += w; while (*c == ' ') o += *c++; } return o; };
    auto spacedW = [&](const char* t, float size, float tr) { if (plain) return textW(calmCase(t).c_str(), size + 1); ImFont* f = ff(size); float x = 0; for (const char* c = t; *c; c++) { const char s[2] = {*c, 0}; x += f->CalcTextSizeA(size, FLT_MAX, 0, s).x + tr; } return x - tr; };
    auto spaced = [&](ImVec2 p, ImU32 col, const char* t, float size, float tr) { if (plain) { text(p, col, calmCase(t).c_str(), size + 1); return; } ImFont* f = ff(size); float x = p.x; for (const char* c = t; *c; c++) { const char s[2] = {*c, 0}; dl->AddText(f, size, ImVec2(std::floor(x), std::floor(p.y)), col, s); x += f->CalcTextSizeA(size, FLT_MAX, 0, s).x + tr; } };
    auto spacedC = [&](ImVec2 c, ImU32 col, const char* t, float size, float tr) { float sz = size; ff(sz); spaced(ImVec2(c.x - spacedW(t, size, tr) / 2, c.y - sz / 2), col, t, size, tr); };
    auto card = [&](ImVec2 a, ImVec2 b, float r = 24.0f) { dl->AddRectFilled(a, b, kCard, r); dl->AddRect(a, b, kLine, r); };
    // a thin line with a round black thumb; true while it is being dragged
    auto slider = [&](const char* id, ImVec2 p, float wd, float* v, bool dim = false) {
        ImGui::SetCursorScreenPos(ImVec2(p.x - 9, p.y - 13));
        ImGui::InvisibleButton(id, ImVec2(wd + 18, 26));
        const bool act = ImGui::IsItemActive();
        if (act) *v = clamp01((io.MousePos.x - p.x) / wd);
        const float x = p.x + wd * clamp01(*v);
        dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + wd, p.y), K(0.22f), 1.5f);
        dl->AddLine(ImVec2(p.x, p.y), ImVec2(x, p.y), K(dim ? 0.4f : 1.0f), 2.0f);
        dl->AddCircleFilled(ImVec2(x, p.y), act || ImGui::IsItemHovered() ? 8.0f : 7.0f, K(dim ? 0.45f : 1.0f), 24);
        return act;
    };
    // a knob for a value from -1 to 1, the middle (straight up) being "as it comes"
    auto knob = [&](const char* id, ImVec2 c, float r, float* v, const char* label, bool enabled) {
        ImGui::SetCursorScreenPos(ImVec2(c.x - r, c.y - r));
        ImGui::InvisibleButton(id, ImVec2(2 * r, 2 * r));
        if (enabled && ImGui::IsItemActive()) *v = std::min(1.0f, std::max(-1.0f, *v + (io.MouseDelta.x - io.MouseDelta.y) / 140.0f));
        if (enabled && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) *v = 0;
        const float top = -1.5707963f, av = top + *v * 2.3561945f;
        dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 17), 48);
        dl->AddCircle(c, r, K(0.07f), 48, 1.5f);
        dl->PathArcTo(c, r, top - 2.3561945f, top + 2.3561945f, 40); dl->PathStroke(P(40), 0, 3.0f);
        if (std::fabs(*v) > 0.01f) { dl->PathArcTo(c, r, std::min(top, av), std::max(top, av), 32); dl->PathStroke(P(enabled ? 255 : 90), 0, 3.0f); }
        const ImVec2 d(std::cos(av), std::sin(av));
        dl->AddLine(ImVec2(c.x + d.x * r * 0.30f, c.y + d.y * r * 0.30f), ImVec2(c.x + d.x * r * 0.82f, c.y + d.y * r * 0.82f), K(enabled ? 0.95f : 0.3f), 3.0f);
        spacedC(ImVec2(c.x, c.y + r + 22), K(enabled ? 0.9f : 0.35f), label, 12.0f, 1.4f);
        return ImGui::IsItemDeactivated();
    };
    // an instrument's two words: PIANO  GRAND (one you built goes by the name you gave it)
    auto headOf = [&](const char* t) { std::string x = t; const size_t cm = x.find(','); return up(cm == std::string::npos ? x : x.substr(0, cm)); };
    auto nameOf = [&](const MagentaSrc::Slot& s, std::string& name, std::string& var) {
        if (!s.preset.empty()) { name = "RECORDING"; var = ""; return; }
        std::string head = headOf(s.text);
        if (s.text2[0]) head += " + " + headOf(s.text2);
        if (s.name[0]) { name = up(s.name); var = head; return; }
        int g = 0;
        for (const MagBank& bk : kMagBank) { for (const char* q : bk.t) if (!strcmp(q, s.text)) { name = s.text2[0] ? "BUILT" : kFam[g]; var = head; return; } g++; }
        name = up(magLayerName(s.text)); var = head;
    };
    // the one line an instrument goes by in a list
    auto titleOf = [&](const MagentaSrc::Slot& s) { std::string nm, var; nameOf(s, nm, var); return s.name[0] || var.empty() ? nm : var; };
    auto used = [&](int k) { const MagentaSrc::Slot& s = gMagenta.slots[k]; return !s.preset.empty() || s.text[0]; };
    if (!gMyInstrLoaded) loadMyInstr();
    // the sounds there are, by family: returns the one picked
    auto pickSound = [&](const char* cur) -> const char* {
        const char* got = nullptr;
        for (const MagBank& bk : kMagBank)
            if (ImGui::BeginMenu(bk.group)) {
                for (const char* t : bk.t) if (ImGui::MenuItem(t, nullptr, cur && !strcmp(t, cur))) got = t;
                ImGui::EndMenu();
            }
        return got;
    };
    auto isDrums = composerDrums;
    // the list behind an instrument: pick a sound by family, one you built, build a new one, or describe one
    auto soundMenu = [&](int k, bool adding) {
        MagentaSrc::Slot& s = gMagenta.slots[k];
        auto fresh = [&]() { if (!s.preset.empty()) gMagenta.slotRecording(k, ""); s.leaving = false; if (adding) { const float lv = 0.5f; s = MagentaSrc::Slot(); s.target = lv; } };
        auto arrive = [&]() { gMagPick = k; gMagenta.commitPrompts(); gMagenta.save(); };
        ImGui::TextDisabled(adding ? "ADD AN INSTRUMENT" : "CHANGE THIS INSTRUMENT");
        if (const char* t = pickSound(s.text2[0] ? nullptr : s.text)) composerSound(k, t, adding);
        ImGui::Separator();
        if (!gMyInstr.empty() && ImGui::BeginMenu("My instruments")) {
            for (const MyInstr& mi : gMyInstr)
                if (ImGui::MenuItem(mi.name.c_str(), nullptr, !strcmp(s.name, mi.name.c_str()))) {
                    fresh();
                    snprintf(s.text, sizeof s.text, "%s", mi.a.c_str()); snprintf(s.text2, sizeof s.text2, "%s", mi.b.c_str());
                    snprintf(s.name, sizeof s.name, "%s", mi.name.c_str());
                    s.mix = mi.mix; s.artic = mi.artic; s.play = mi.play; for (int a = 0; a < 3; a++) s.pos[a] = mi.pos[a];
                    if (isDrums(s.text) || isDrums(s.text2)) gMagenta.drums = true;
                    arrive();
                }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(adding ? "Build a new instrument..." : "Build an instrument from this...")) {
            // two sounds melted into one: the builder opens in the middle of the page
            const bool keep = !adding && s.preset.empty() && gMagenta.shapes(k);
            char was[160]; snprintf(was, sizeof was, "%s", keep ? s.text : "singing bowls");
            fresh();
            snprintf(s.text, sizeof s.text, "%s", was);
            if (!s.text2[0]) { snprintf(s.text2, sizeof s.text2, "%s", strcmp(was, "soft choir, wordless") ? "soft choir, wordless" : "singing bowls"); s.mix = 0.5f; }
            arrive(); gShapeOpen = k;
        }
        if (s.preset.empty()) {
            ImGui::SetNextItemWidth(260);
            static char buf[160]; if (ImGui::IsWindowAppearing()) snprintf(buf, sizeof buf, "%s", adding || s.text2[0] ? "" : s.text);
            if (ImGui::InputTextWithHint("##own", "or describe any sound, then Enter", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue) && buf[0]) { fresh(); snprintf(s.text, sizeof s.text, "%s", buf); s.text2[0] = 0; s.name[0] = 0; arrive(); ImGui::CloseCurrentPopup(); }
        }
        if (!adding) {
            ImGui::Separator();
            if (ImGui::MenuItem("Remove")) {
                if (gShapeOpen == k) gShapeOpen = -1;
                gMagenta.remove(k); gMagenta.save();        // it fades out, then its place is free
            }
        }
    };

    const int st = gMagenta.state();
    const bool ready = st == MagentaSrc::Ready, playing = gMagenta.playing();
    static bool wantPlay = false;
    if (wantPlay && ready) { wantPlay = false; if (!gPlaying) startAudio(); gMagenta.play(); gPiecePlaying = true; }
    if (st == MagentaSrc::Failed) wantPlay = false;
    if (gMood == -2) magMood(2);        // a piece that never had a mood (or began from a song): start from one
    if (gMagPick < 0 || gMagPick >= NI || !used(gMagPick)) { gMagPick = 0; for (int k = 0; k < NI; k++) if (used(k)) { gMagPick = k; break; } }
    if (gShapeOpen >= NI || (gShapeOpen >= 0 && !used(gShapeOpen))) gShapeOpen = -1;

    const Shell sh = shellGeom(W_, H_);
    const float M = sh.M;       // the header (AVA · Audio Visual Artifact · settings) is the frame's: drawShellHeader
    const float top = 112.0f, bottom = H_ - 104.0f;
    const float LW = sh.LW, RW = sh.RW;
    const double len = std::max(1.0, pieceLen());
    // play / pause: the same thing the PLAY pill does (the first press loads the model)
    auto playToggle = [&]() {
        std::string why;
        if (st == MagentaSrc::Off && !gMagenta.installed(&why)) return;
        if (playing) { gMagenta.pause(); gPiecePlaying = false; }
        else if (wantPlay) wantPlay = false;
        else if (ready) { if (!gPlaying) startAudio(); if (gPieceT >= len - 0.5) pieceSeek(0); gMagenta.play(); gPiecePlaying = true; }
        else { gMagenta.power(true); wantPlay = true; }
    };

    // each instrument's colour: its band in the soundwave and the mark on its row
    auto layerCol = [](int k, int al) {
        static const unsigned char c[5][3] = {{52, 84, 214}, {120, 190, 255}, {72, 176, 160}, {206, 122, 168}, {150, 120, 230}};
        if (k >= 0 && k < 5) { const float* v = canvasCol(k); return ImGui::ColorConvertFloat4ToU32(ImVec4(v[0], v[1], v[2], al / 255.0f)); }      // an instrument has one colour everywhere
        const unsigned char* q = c[((k % 5) + 5) % 5];
        return IM_COL32(q[0], q[1], q[2], al);
    };
    // the same colour as a lit surface: sh 0 .. 1 how much light falls on it, hl its highlight
    auto shadeCol = [&](int k, float sh, float hl, int al) {
        const ImU32 c = layerCol(k, 255);
        const float r = (float)(c & 255), g = (float)((c >> 8) & 255), b = (float)((c >> 16) & 255);
        return IM_COL32((int)std::min(255.0f, 0.10f * r + 0.90f * r * sh + 255 * hl), (int)std::min(255.0f, 0.10f * g + 0.90f * g * sh + 255 * hl), (int)std::min(255.0f, 0.14f * b + 0.86f * b * sh + 255 * hl), al);
    };
    // a name as it is written, not shouted (what you typed yourself is left as it is)
    auto calmName = [&](int k) { std::string t = titleOf(gMagenta.slots[k]); bool first = true;
        if (!gMagenta.slots[k].name[0]) for (char& c : t) { if ((unsigned char)c < 128) c = (char)(first ? std::toupper((unsigned char)c) : std::tolower((unsigned char)c)); first = false; }
        return t; };
    const bool bandLive = gBand.on && !gBand.turns().empty() && (playing || getenv("AVA_BAND_DEMO"));
    // what happens next in the piece, the soonest first
    auto upcoming = [&]() -> const auto& {
        const float now = (float)(gPieceT / len);
        struct Ev { float t; char what[96]; int k; bool lead; }; static std::vector<Ev> ev; ev.clear();
        auto add = [&](float t, int k, const char* w1, const char* w2) { if (t <= now + 0.0005f) return; Ev e; e.t = t; e.k = k; e.lead = !std::strcmp(w2, " leads"); snprintf(e.what, sizeof e.what, "%s%s", w1, w2); ev.push_back(e); };
        for (int k = 0; k < NI; k++) if (used(k)) {
            const MagentaSrc::Slot& q = gMagenta.slots[k]; const std::string t = calmName(k);
            if (q.from > 0.002f) add(q.from, k, t.c_str(), " enters");
            if (q.to < 0.998f) add(q.to - gMagenta.pieceFade, k, t.c_str(), " leaves");
        }
        for (size_t i = 1; i + 1 < gCurve.size(); i++) {
            if (gCurve[i].y > gCurve[i - 1].y && gCurve[i].y >= gCurve[i + 1].y) add(gCurve[i].x, -1, "Peak", "");
            else if (gCurve[i].y < gCurve[i - 1].y && gCurve[i].y <= gCurve[i + 1].y) add(gCurve[i].x, -1, "Valley", "");
        }
        if (bandLive) for (const BandSpan& s : bandSpans()) if (s.part == AgentBand::Lead && s.t0 < 1.0f) add(s.t0, s.slot, calmName(s.slot).c_str(), " leads");
        add(1.0f, -1, gPieceLoop ? "Back to the start" : "The end", "");
        std::sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        return ev;
    };
    // ── bottom: stop · record · time · where it is · generate ──
    auto foot = [&]() {
        const float yc = H_ - 52, M0 = sh.M, M = M0 + ((gCanvasOn && gCreatePage == 1) || gCreatePage == 2 ? 118.0f : 0.0f);      // on the canvas, play and the colors stand first, in the corner
        const bool rec = gRec.on();
        ImGui::SetCursorScreenPos(ImVec2(M, yc - 18));
        if (ImGui::InvisibleButton("##crec", ImVec2(36, 36)) && (ready || rec)) {
            if (!rec) {
                time_t tt = time(nullptr); char stamp[32]; strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M%S", localtime(&tt));
                const char* home = getenv("HOME");
                const std::string root = std::string(home ? home : ".") + "/Music/AVA OS", name = std::string("Journey ") + stamp;
                gMagRecFolder.clear();
                gMagRecMsg = gRec.start(root + "/" + name, name) ? "" : "could not write to " + root;
            } else { const long lost = gRec.lost(); gMagRecFolder = gRec.stop(); gMagRecMsg = gMagRecFolder.empty() ? "too short to keep" : lost ? "saved, with gaps: the disk fell behind" : "saved to " + gMagRecFolder; }
        }
        dl->AddCircleFilled(ImVec2(M + 18, yc), rec ? 8.0f + 1.5f * (float)std::sin(glfwGetTime() * 5.0) : 7.0f, IM_COL32(240, 84, 76, ready || rec ? 255 : 90), 24);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(rec ? "stop and save the set" : "record a full set: the music and all five sections, one file each, ready for Play");
        char tm[40]; snprintf(tm, sizeof tm, "%d:%02d / %d:%02d", (int)gPieceT / 60, (int)gPieceT % 60, (int)len / 60, (int)len % 60);
        text(ImVec2(M + 52, yc - 9), K(0.95f), tm, 15.5f);      // on the bar's centre line, with the dot, the scrubber, the mic and play
        {
            char line[200]; std::string why;
            if (rec) { const int rs = (int)gRec.seconds(); snprintf(line, sizeof line, "recording %d:%02d", rs / 60, rs % 60); }
            else if (st == MagentaSrc::Off && !gMagenta.installed(&why)) snprintf(line, sizeof line, "%s", why.c_str());
            else if (playing) {
                // what it plays through, and what the leveller is doing: the first things to look at when nothing is heard
                const bool dev = gSelDevice >= 0 && gSelDevice < (int)gDevices.size();
                char gaps[32] = ""; if (gMagenta.dropped > 0) snprintf(gaps, sizeof gaps, "  \xC2\xB7  %d gap%s", gMagenta.dropped, gMagenta.dropped == 1 ? "" : "s");
                snprintf(line, sizeof line, "%s%s%s", dev ? gDevices[gSelDevice].name.c_str() : "No output chosen", dev && gDevices[gSelDevice].channels < 7 ? "  \xC2\xB7  no bed connected" : "", gaps);
            }
            else if (!gMagRecMsg.empty()) snprintf(line, sizeof line, "%s", gMagRecMsg.c_str());
            else snprintf(line, sizeof line, "%s", st == MagentaSrc::Off ? "" : gMagenta.status().c_str());
            dl->PushClipRect(ImVec2(M + 52, yc + 12), ImVec2(W_ - M0 - 270, yc + 34), true);
            text(ImVec2(M + 52, yc + 15), K(0.45f), line, 12.0f);
            dl->PopClipRect();
        }
        const float gx = W_ - M0 + 28;      // play lives in the COMPOSITION card now: the scrubber and the mic run to the edge
        float v = (float)(gPieceT / len);
        // (start over sits beside PLAY, in the COMPOSITION card)
        const float sx = M + 196, sw = gx - 44 - 56 - sx;
        if (slider("##cpos", ImVec2(sx, yc), sw, &v)) pieceSeek(v * len);
        {   // MIC: a voice or an instrument with the model's music. Right-click: the LIVE page (follow, mirror, loops, cue)
            const ImVec2 mc(gx - 46, yc);
            ImGui::SetCursorScreenPos(ImVec2(mc.x - 18, mc.y - 18));
            if (ImGui::InvisibleButton("##cmic", ImVec2(36, 36))) { setMic(!gMicOn); if (gMicOn) gCreateRight = 2; }
            const bool h = ImGui::IsItemHovered(), live = gMicOn && gIn.running();
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) gCreateRight = 2;
            if (h) {
                if (!gMicOn) ImGui::SetTooltip("mic: play or sing with the model's music (heard and felt).\nIts controls are on the LIVE page, on the right.");
                else if (live) ImGui::SetTooltip("mic on: %s\nclick to turn off  \xC2\xB7  LIVE (on the right): follow your notes, mirror a phrase, loops, cue", gInDevName.c_str());
                else ImGui::SetTooltip("mic: %s", micAuthStatus() == 1 ? "blocked by macOS (System Settings > Privacy > Microphone)" : gIn.lastError.empty() ? "starting" : gIn.lastError.c_str());
            }
            const ImU32 bg = gMicOn ? K(0.92f) : K(h ? 0.14f : 0.06f), fg = gMicOn ? kWhite : K(h ? 0.95f : 0.7f);
            if (live) { const float pk = std::min(1.0f, gIn.peak.load() * 1.6f); if (pk > 0.01f) dl->AddCircle(mc, 17 + 4 * pk, gIn.peak.load() > 0.98f ? IM_COL32(255, 120, 90, 220) : P((int)(90 + 140 * pk)), 32, 2.0f); }
            else if (gMicOn) dl->AddCircle(mc, 18, IM_COL32(255, 190, 80, 220), 32, 1.5f);
            dl->AddCircleFilled(mc, 16, bg, 32);
            dl->AddRectFilled(ImVec2(mc.x - 3, mc.y - 8), ImVec2(mc.x + 3, mc.y + 2), fg, 3);
            dl->PathArcTo(ImVec2(mc.x, mc.y - 1), 6, 0.0f, 3.1415927f, 16);
            dl->PathStroke(fg, 0, 1.5f);
            dl->AddLine(ImVec2(mc.x, mc.y + 5), ImVec2(mc.x, mc.y + 8), fg, 1.5f);
        }
    };
    {   // screenshot hooks: AVA_CREATE_AT=0..1 where the piece is · AVA_CREATE_PAGE=0 choose, 1 play, 2 tools · AVA_CREATE_AHEAD=1 what is coming
        static bool once = false;
        if (!once) { once = true;
            for (const char* e : {"RIGHT", "RANGE", "SHAPE", "SPAN", "AHEAD", "LOOP", "LOOPS", "MENU", "RENEW", "SUPPORT", "OPEN", "BUILD"}) if (getenv((std::string("AVA_CREATE_") + e).c_str())) gCreatePage = 2;
            if (const char* e = getenv("AVA_CREATE_PAGE")) gCreatePage = std::min(2, std::max(0, atoi(e)));
            if (const char* e = getenv("AVA_CREATE_AT")) { pieceSeek(atof(e) * pieceLen()); }
            if (const char* e2 = getenv("AVA_CREATE_INTENT")) { magMood(kIntent[std::min(5, std::max(0, atoi(e2)))]); if (const char* e = getenv("AVA_CREATE_AT")) pieceSeek(atof(e) * pieceLen()); }
            if (const char* e3 = getenv("AVA_CREATE_SPAN")) { float a2, b2, c2; if (sscanf(e3, "%f,%f,%f", &a2, &b2, &c2) == 3) { gMagenta.slots[0].span[0] = a2; gMagenta.slots[0].span[1] = b2; gMagenta.slots[0].span[2] = c2; } }
            if (const char* e4 = getenv("AVA_CREATE_SHAPE")) gShapeOpen = atoi(e4);      // picking a purpose closed it
            if (getenv("AVA_CREATE_LOOP")) gPieceLoop = true;
            if (const char* e = getenv("AVA_PIECE_SEC")) setPieceLen(atof(e));
            if (getenv("AVA_CREATE_AHEAD")) gScoreView = 2; }
    }
#include "create_simple.inc"
    if (gCreatePage < 2) { if (gCreatePage || playing || gRec.on()) foot();      // nothing to scrub while choosing
        ImGui::PopStyleVar(2); return; }
    plain = true;
    // ── left: the composition ──
    {
        const ImVec2 a(M, top), b(M + LW, bottom);
        card(a, b);
        const float x0 = a.x + 28, iw = LW - 56;
        float y = a.y + 22;
        // a short window: the gaps close up and the curve is lower, so the soundwave, five instruments and Cue all fit
        const bool tight = b.y - a.y < 730.0f;
        const float g16 = tight ? 10.0f : 16.0f, curveH = tight ? 56.0f : 84.0f, rowGap = tight ? 4.0f : 5.0f, footPad = tight ? 14.0f : 18.0f;
        spaced(ImVec2(x0, y + 12), K(0.95f), "COMPOSITION", 15.0f, 3.4f);
        {   // where it starts from: a mood
            const std::string jn = std::string(gMood >= 0 && gMood < kMagMoodN ? std::string(kMagMoods[gMood].name) : std::string("Blank piece"));
            const float pw = std::min(std::max(110.0f, iw - 172.0f), textW(jn.c_str(), 13.5f) + 58), ph = 40;
            const ImVec2 p(x0 + iw - pw, y);
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton("##cj", ImVec2(pw, ph))) ImGui::OpenPopup("##cjp");
            const bool hv = ImGui::IsItemHovered();
            dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph), IM_COL32(255, 255, 255, hv ? 30 : 16), ph / 2);
            dl->AddRect(p, ImVec2(p.x + pw, p.y + ph), kLine, ph / 2);
            dl->PushClipRect(p, ImVec2(p.x + pw - 30, p.y + ph), true);
            text(ImVec2(p.x + 20, p.y + (ph - 13.5f) / 2), K(0.95f), jn.c_str(), 13.5f);
            dl->PopClipRect();
            const ImVec2 cv(p.x + pw - 22, p.y + ph / 2);
            dl->AddLine(ImVec2(cv.x - 5, cv.y - 2), ImVec2(cv.x, cv.y + 3), K(0.9f), 2.0f); dl->AddLine(ImVec2(cv.x, cv.y + 3), ImVec2(cv.x + 5, cv.y - 2), K(0.9f), 2.0f);
            if (hv) ImGui::SetTooltip("start from a mood: its instruments, its length and the shape of its journey.\nWhile the music plays, it crosses over to the new mood instead of cutting.");
            if (ImGui::BeginPopup("##cjp")) {
                ImGui::TextDisabled(playing ? "CROSS OVER TO A MOOD" : "START FROM A MOOD");
                for (int j = 0; j < kMagMoodN; j++)
                    if (ImGui::MenuItem(kMagMoods[j].name, nullptr, gMood == j)) magMood(j);
                ImGui::Separator();
                if (ImGui::MenuItem("Blank piece", nullptr, gMood == -1)) magMood(-1);
                ImGui::Separator(); if (ImGui::MenuItem("Start over", nullptr, false, gMood >= 0 || playing)) { pieceSeek(0); if (st == MagentaSrc::Ready) gMagenta.restart(); }
                ImGui::EndPopup();
            }
        }
        y += 40 + g16;
        {   // play and the colors stand in the corner, exactly as on the canvas
            const ImVec2 g(M + 26, H_ - 52), q(M + 84, H_ - 52); std::string why; const bool inst = st != MagentaSrc::Off || gMagenta.installed(&why), wait = !playing && (wantPlay || st == MagentaSrc::Loading);
            ImGui::SetCursorScreenPos(ImVec2(g.x - 26, g.y - 26)); if (ImGui::InvisibleButton("##tlplay", ImVec2(52, 52)) && inst) playToggle(); const bool hp = ImGui::IsItemHovered(); if (hp) ImGui::SetTooltip("%s", !inst ? why.c_str() : wait ? "loading" : playing ? "pause this piece" : "play this piece");
            dl->AddCircleFilled(g, 26, K(!inst ? 0.3f : hp ? 0.86f : 1.0f), 48);
            if (wait) { const float t = (float)glfwGetTime() * 4; dl->PathArcTo(g, 9, t, t + 4.4f, 28); dl->PathStroke(kWhite, 0, 2.2f); }
            else if (playing) { dl->AddRectFilled(ImVec2(g.x - 7, g.y - 9), ImVec2(g.x - 2, g.y + 9), kWhite, 1.5f); dl->AddRectFilled(ImVec2(g.x + 2, g.y - 9), ImVec2(g.x + 7, g.y + 9), kWhite, 1.5f); }
            else dl->AddTriangleFilled(ImVec2(g.x - 6, g.y - 9), ImVec2(g.x - 6, g.y + 9), ImVec2(g.x + 10, g.y), kWhite);
            ImGui::SetCursorScreenPos(ImVec2(q.x - 22, q.y - 22)); if (ImGui::InvisibleButton("##tlpal", ImVec2(44, 44))) { gCvPal = (gCvPal + 1) % canvasPals(); canvasSave(); } const bool hr = ImGui::IsItemHovered(); const ImU32 rc = K(hr ? 1.0f : 0.7f); if (hr) ImGui::SetTooltip("other colors");
            dl->AddCircle(q, 21, K(hr ? 0.30f : 0.14f), 40, 1.2f); dl->PathArcTo(q, 8, -0.9f, 4.2f, 28); dl->PathStroke(rc, 0, 1.7f); const ImVec2 t(q.x + 8 * std::cos(-0.9f), q.y + 8 * std::sin(-0.9f)); dl->AddTriangleFilled(ImVec2(t.x - 5, t.y - 3), ImVec2(t.x + 3, t.y - 4), ImVec2(t.x + 1.5f, t.y + 4), rc);
        }
        static bool more = getenv("AVA_TOOLS_MORE") != nullptr;      // the card shows what is used every time; the rest is one press away
        if (more) {   // the sound as it plays: the last eight seconds of the model's music, newest at the right
            // (a mirrored loudness outline that slides by, as in Magenta's own apps; a flat line while silent)
            // Layers, one on top of the other from the floor: each instrument's part of the music in its
            // own colour (the music's level shared out by how much of each is in the blend right now: the
            // model writes one mix, so this is its recipe, not a measurement of each), then the loops, then the mic.
            static const int kWN = 320, kWL = NI + 2;         // 25 ms each · instruments, loops, mic
            static float ring[kWN][kWL] = {{0}}; static int at = 0; static float acc = 0, cur[kWL] = {0};
            static bool demo = getenv("AVA_WAVE_DEMO") != nullptr;     // screenshots: a made-up signal, nothing plays
            float nowL[kWL] = {0};
            if (playing) {
                const float lvl = std::min(1.0f, gMagenta.peak.load() * 2.0f);
                float share[NI], sum = 0;
                for (int k = 0; k < NI; k++) { share[k] = used(k) ? std::max(0.0f, gMagenta.slots[k].w * gMagenta.playGain(k)) : 0.0f; sum += share[k]; }
                for (int k = 0; k < NI; k++) nowL[k] = sum > 1e-4f ? lvl * share[k] / sum : (k == 0 ? lvl : 0.0f);
                for (int k = 0; k < LiveJam::kLoops; k++) if (gJam.loops[k].state.load() == 1) nowL[NI] = std::max(nowL[NI], std::min(1.0f, gJam.loops[k].peak.load()));
            }
            if (gMicOn && gIn.running()) nowL[NI + 1] = std::min(1.0f, gIn.peak.load());
            for (int k = 0; k < kWL; k++) cur[k] = std::max(cur[k], nowL[k]);
            acc += std::min(io.DeltaTime, 0.25f);
            if (demo) {
                for (int i = 0; i < kWN; i++) {
                    const double t = i * 0.025, beat = 0.3 + std::pow(std::fabs(std::sin(t * 3.1415927)), 4.0);
                    for (int k = 0; k < kWL; k++) ring[i][k] = 0;
                    ring[i][0] = (float)(0.22 * beat);
                    if (t > 1.6) ring[i][1] = (float)(0.16 * (0.6 + 0.4 * std::sin(t * 5.0)) * std::min(1.0, (t - 1.6) / 1.0));
                    if (t > 3.6) ring[i][2] = (float)(0.20 * (0.5 + 0.5 * std::fabs(std::sin(t * 9.0))) * std::min(1.0, (t - 3.6) / 1.2));
                    if (t > 5.0) ring[i][NI] = (float)(0.30 * beat);
                    if (t > 6.2) ring[i][NI + 1] = (float)(0.55 * std::fabs(std::sin(t * 14.0)) * std::fabs(std::sin(t * 2.2)));
                }
                at = 0; acc = 0;
            }
            else while (acc >= 0.025f) { acc -= 0.025f; for (int k = 0; k < kWL; k++) { ring[at][k] = cur[k]; cur[k] = nowL[k]; } at = (at + 1) % kWN; }
            const float wh = tight ? 36.0f : 52.0f, floorY = y + wh - 3, full = wh - 7;
            const float tagW = spacedW(gMagenta.mrt3() ? "MRT3" : "MRT2", 10.5f, 1.4f) + 26;
            const float wx0 = x0 + 6 + tagW + 8, wx1 = x0 + iw - 6;
            const float step = (wx1 - wx0) / (float)(kWN - 2), slide = demo ? 0.0f : acc / 0.025f * step;
            dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + iw, y + wh), IM_COL32(255, 255, 255, 7), 10);
            dl->PushClipRect(ImVec2(wx0, y), ImVec2(wx1, y + wh), true);
            dl->AddLine(ImVec2(wx0, floorY), ImVec2(wx1, floorY), K(0.16f), 1.0f);
            auto hgt = [&](float v) { return std::pow(std::min(1.0f, std::max(0.0f, v)), 0.7f) * full; };
            auto area = [&](ImU32 col, const std::function<float(const float*)>& top) {
                for (int i = 0; i + 1 < kWN; i++) {
                    const float ha = hgt(top(ring[(at + i) % kWN])), hb = hgt(top(ring[(at + i + 1) % kWN]));
                    if (ha < 0.4f && hb < 0.4f) continue;
                    const float xa = wx0 + i * step - slide, xb = xa + step;
                    dl->AddQuadFilled(ImVec2(xa, floorY - ha), ImVec2(xb, floorY - hb), ImVec2(xb, floorY), ImVec2(xa, floorY), col);
                }
            };
            const ImDrawListFlags wasFlags = dl->Flags;
            dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;      // the slices meet edge to edge: no seams between them
            // the instruments, stacked: the top one's whole pile first, then each lower pile over it
            for (int k = NI - 1; k >= 0; k--)
                area(layerCol(k, 255), [k](const float* r) { float c = 0; for (int j = 0; j <= k; j++) c += r[j]; return c; });
            area(IM_COL32(176, 112, 52, 215), [&](const float* r) { return r[NI]; });           // the loops
            area(IM_COL32(246, 236, 214, 235), [&](const float* r) { return r[NI + 1]; });       // the mic
            dl->Flags = wasFlags;
            dl->PopClipRect();
            ImGui::SetCursorScreenPos(ImVec2(wx0, y));
            ImGui::Dummy(ImVec2(wx1 - wx0, wh));
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextDisabled("WHAT IS BEING MADE  \xC2\xB7  THE LAST 8 SECONDS");
                auto key = [&](ImU32 c, const char* name) { const ImVec2 q = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(q.x, q.y + 3), ImVec2(q.x + 10, q.y + 13), c, 2); ImGui::Dummy(ImVec2(14, 14)); ImGui::SameLine(); ImGui::TextUnformatted(name); };
                for (int k = NI - 1; k >= 0; k--) if (used(k)) key(layerCol(k, 255), titleOf(gMagenta.slots[k]).c_str());
                key(IM_COL32(176, 112, 52, 255), "loops");
                key(IM_COL32(246, 236, 214, 255), "mic");
                ImGui::TextDisabled("Each instrument is piled on the ones under it: the pile's height is how loud\nthe music is, an instrument's band is its part of the blend (the model writes\none mix, so the bands are its recipe, not each instrument measured).\nLoops and the mic are drawn over the pile at their own level.");
                ImGui::EndTooltip();
            }
            // which model is writing it: click to change (it restarts AVA OS)
            const char* tag = gMagenta.mrt3() ? "MRT3" : "MRT2";
            const float tw = spacedW(tag, 10.5f, 1.4f) + 26, th = 20;
            const ImVec2 tp(x0 + 6, y + (wh - th) / 2);
            ImGui::SetCursorScreenPos(tp);
            if (ImGui::InvisibleButton("##cmodel", ImVec2(tw, th))) ImGui::OpenPopup("##cmodelp");
            const bool mhv = ImGui::IsItemHovered();
            dl->AddRectFilled(tp, ImVec2(tp.x + tw, tp.y + th), IM_COL32(16, 17, 20, mhv ? 255 : 225), th / 2);
            dl->AddRect(tp, ImVec2(tp.x + tw, tp.y + th), mhv ? K(0.5f) : kLine, th / 2);
            spaced(ImVec2(tp.x + 9, tp.y + 4.5f), P(235), tag, 10.5f, 1.4f);
            { const ImVec2 cv(tp.x + tw - 10, tp.y + th / 2); dl->AddLine(ImVec2(cv.x - 3, cv.y - 1), ImVec2(cv.x, cv.y + 2), K(0.7f), 1.4f); dl->AddLine(ImVec2(cv.x, cv.y + 2), ImVec2(cv.x + 3, cv.y - 1), K(0.7f), 1.4f); }
            if (mhv) ImGui::SetTooltip("the model writing the music. Click to change it.\nThe sound of the last eight seconds slides by behind.");
#ifdef __APPLE__
            if (ImGui::BeginPopup("##cmodelp")) {
                ImGui::TextDisabled("THE MUSIC MODEL");
                std::string why; const bool has3 = mrt3Available(&why);
                if (ImGui::MenuItem("MRT2", "words, key, Spotify, recordings", !gMagenta.mrt3()) && gMagenta.mrt3()) relaunchWithModel(false);
                if (ImGui::MenuItem("MRT3", "plays along with the mic (LIVE > FOLLOW)", gMagenta.mrt3(), has3) && !gMagenta.mrt3()) relaunchWithModel(true);
                ImGui::Separator();
                ImGui::TextDisabled("%s", has3 ? "Changing it restarts AVA OS. Each model keeps its own piece.\nCue (the field at the foot of this card) works with both." : why.c_str());
                ImGui::EndPopup();
            }
#endif
            y += wh + (tight ? 8.0f : 12.0f);
        }
        if (more) {   // the journey in words: it plays as one more source under the instruments
            MagentaSrc::Slot& js = gMagenta.slots[MagentaSrc::kSlots - 1];
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(20, 13));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 22.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(x0, y));
            // (start over lives in the bottom bar, beside the time)
            ImGui::SetNextItemWidth(iw);
            static char jb[160]; static std::string jbOf = "\x01";
            { const std::string cur = js.preset.empty() ? js.text : ""; if (cur != jbOf) { jbOf = cur; snprintf(jb, sizeof jb, "%s", cur.c_str()); } }
            ImGui::InputTextWithHint("##cdesc", "Describe the journey...", jb, sizeof jb);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                if (!js.preset.empty()) gMagenta.slotRecording(MagentaSrc::kSlots - 1, "");
                snprintf(js.text, sizeof js.text, "%s", jb);
                js.target = jb[0] ? 0.5f : 0.0f; if (!jb[0]) js.w = 0;
                js.text2[0] = 0; js.leaving = false;
                gMagenta.commitPrompts(); gMagenta.save();
            }
            if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("a few words for the whole piece (deep ocean at night, slow sunrise in a forest ...).\nIt colours everything the instruments play.");
            ImGui::PopStyleVar(3);
        }
        y += more ? 44 + (tight ? 14.0f : 20.0f) : 18.0f;
        spaced(ImVec2(x0, y), K(0.9f), "JOURNEY", 13.0f, 2.8f);
        // Spotify's own play and pause, here while it is open: no need to leave Create to stop the song
        const SpotifyState spNow = spotifyGet();
        auto spotifyPlayPause = [&](ImVec2 c) {
            const bool on = spNow.player == 1;
            ImGui::SetCursorScreenPos(ImVec2(c.x - 12, c.y - 12));
            if (ImGui::InvisibleButton("##spplay", ImVec2(24, 24))) spotifyCmd(kSpotifyPlayPause);
            const bool hv = ImGui::IsItemHovered();
            dl->AddCircleFilled(c, 12, on ? K(hv ? 0.9f : 1.0f) : IM_COL32(255, 255, 255, hv ? 34 : 16), 24);
            if (!on) dl->AddCircle(c, 12, kLine, 24);
            const ImU32 ic = on ? kWhite : K(0.85f);
            if (on) { dl->AddRectFilled(ImVec2(c.x - 4.5f, c.y - 5), ImVec2(c.x - 1.5f, c.y + 5), ic, 1); dl->AddRectFilled(ImVec2(c.x + 1.5f, c.y - 5), ImVec2(c.x + 4.5f, c.y + 5), ic, 1); }
            else dl->AddTriangleFilled(ImVec2(c.x - 3.5f, c.y - 5.5f), ImVec2(c.x - 3.5f, c.y + 5.5f), ImVec2(c.x + 5.5f, c.y), ic);
            if (hv) {
                if (spNow.denied) ImGui::SetTooltip("macOS is blocking AVA from controlling Spotify:\nallow it in System Settings > Privacy & Security > Automation");
                else if (!spNow.name.empty()) ImGui::SetTooltip("%s Spotify\n%s  \xC2\xB7  %s", on ? "pause" : "play", spNow.name.c_str(), spNow.artist.c_str());
                else ImGui::SetTooltip("%s Spotify", on ? "pause" : "play");
            }
        };
        if (gMagenta.mrt3() && spNow.running) spotifyPlayPause(ImVec2(x0 + spacedW("JOURNEY", 13.0f, 2.8f) + 16 + 12, y + 7));
        if (!gMagenta.mrt3()) {   // Spotify style learning uses the MRT2 bridge
            const float lx2 = x0 + spacedW("JOURNEY", 13.0f, 2.8f) + 16, lw2 = spacedW("SPOTIFY", 10.5f, 1.4f) + 22;
            if (spNow.running) spotifyPlayPause(ImVec2(lx2 + lw2 + 8 + 12, y + 7));
            const float sx2 = lx2 + lw2 + 10 + (spNow.running ? 34 : 0), sw2 = x0 + iw - 92 - sx2;
            if (sw2 > 30) {
                // the SPOTIFY button: on = the piece follows the song Spotify is playing, off = no Spotify in the piece
                static float lastInfl = 0.5f;
                const bool on = gMagenta.infl > 0.005f;
                const ImVec2 bp(lx2, y - 5);
                ImGui::SetCursorScreenPos(bp);
                if (ImGui::InvisibleButton("##spbtn", ImVec2(lw2, 24))) { if (on) { lastInfl = gMagenta.infl; gMagenta.infl = 0; } else gMagenta.infl = lastInfl; gMagenta.save(); }
                const bool bh = ImGui::IsItemHovered();
                artChoice(dl, bp, ImVec2(bp.x + lw2, bp.y + 24), on, bh, 12);
                spaced(ImVec2(bp.x + 11, bp.y + 6), artInk(on, bh), "SPOTIFY", 10.5f, 1.4f);
                if (bh) ImGui::SetTooltip(on ? "Spotify is steering the piece: click to turn it off\n%s" : "click: let the song Spotify is playing steer the piece\n%s", gSpInflMsg.c_str());
                float v = gMagenta.infl;
                if (slider("##spinfl", ImVec2(sx2, y + 7), sw2, &v, !on)) gMagenta.infl = v < 0.03f ? 0.0f : v;
                if (ImGui::IsItemDeactivated()) gMagenta.save();
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("how much the song Spotify is playing steers the piece: %.0f%%\n%s\nAll the way down = no Spotify in the piece.", gMagenta.infl * 100.0f, gSpInflMsg.c_str());
            }
        }
        {   // how long the whole piece is
            char lt[24]; snprintf(lt, sizeof lt, "%d MIN", (int)std::lround(len / 60.0));
            const float pw = spacedW(lt, 12.0f, 1.6f) + 38, ph = 26;
            const ImVec2 p(x0 + iw - pw, y - 6);
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton("##clen", ImVec2(pw, ph))) ImGui::OpenPopup("##clenp");
            const bool hv = ImGui::IsItemHovered();
            dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph), IM_COL32(255, 255, 255, hv ? 30 : 14), ph / 2);
            spaced(ImVec2(p.x + 12, p.y + 6), K(0.85f), lt, 12.0f, 1.6f);
            const ImVec2 cv(p.x + pw - 14, p.y + ph / 2);
            dl->AddLine(ImVec2(cv.x - 4, cv.y - 1.5f), ImVec2(cv.x, cv.y + 2.5f), K(0.8f), 1.6f); dl->AddLine(ImVec2(cv.x, cv.y + 2.5f), ImVec2(cv.x + 4, cv.y - 1.5f), K(0.8f), 1.6f);
            if (hv) ImGui::SetTooltip("how long the whole journey is. The curve keeps its shape and stretches.");
            if (ImGui::BeginPopup("##clenp")) {
                ImGui::TextDisabled("HOW LONG");
                static const int kMin[7] = {3, 6, 12, 20, 30, 45, 60};
                for (int mnt : kMin) { char lb[24]; snprintf(lb, sizeof lb, "%d minutes", mnt); if (ImGui::MenuItem(lb, nullptr, std::fabs(len - mnt * 60.0) < 1.0)) { setPieceLen(mnt * 60.0); savePiece(); } }
                ImGui::EndPopup();
            }
        }
        y += 28;
        const float pt = clamp01((float)(gPieceT / len));
        const bool started = playing || gPieceT > 0;
        // the curve's turning points on either side of now: what was just left, and what is coming
        int prevPt = -1, nextPt = -1;
        for (int i = 0; i < (int)gCurve.size(); i++) { if (gCurve[i].x <= pt - 0.002f) prevPt = i; if (nextPt < 0 && gCurve[i].x > pt + 0.002f) nextPt = i; }
        {   // intensity over the length of the piece: drag the points, double-click to add one
            const ImVec2 q(x0, y); const float cw = iw, ch = curveH;
            auto at = [&](ImVec2 p2) { return ImVec2(q.x + p2.x * cw, q.y + (1 - p2.y) * ch); };
            ImGui::SetCursorScreenPos(ImVec2(q.x - 9, q.y - 9));
            ImGui::InvisibleButton("##curve", ImVec2(cw + 18, ch + 18));
            const bool hv = ImGui::IsItemHovered();
            static int grab = -1;
            int hoveredPoint = -1; float best = 15.0f * 15.0f;
            if (hv) for (int i = 0; i < (int)gCurve.size(); i++) { const ImVec2 sp = at(gCurve[i]); const float d = (sp.x - io.MousePos.x) * (sp.x - io.MousePos.x) + (sp.y - io.MousePos.y) * (sp.y - io.MousePos.y); if (d < best) { best = d; hoveredPoint = i; } }
            const float mt = clamp01((io.MousePos.x - q.x) / cw), mv = clamp01(1 - (io.MousePos.y - q.y) / ch);
            if (ImGui::IsItemActivated()) grab = hoveredPoint;
            if (hv && ImGui::IsMouseDoubleClicked(0) && hoveredPoint < 0 && gCurve.size() < 24) {
                size_t i = 0; while (i < gCurve.size() && gCurve[i].x < mt) i++;
                gCurve.insert(gCurve.begin() + (long)i, ImVec2(mt, mv)); grab = (int)i; savePiece();
            }
            if (hv && ImGui::IsMouseClicked(1) && hoveredPoint > 0 && hoveredPoint < (int)gCurve.size() - 1) { gCurve.erase(gCurve.begin() + hoveredPoint); grab = -1; savePiece(); }
            if (ImGui::IsItemActive() && grab >= 0 && grab < (int)gCurve.size()) {
                gCurve[grab].y = mv;
                if (grab > 0 && grab < (int)gCurve.size() - 1) gCurve[grab].x = std::min(gCurve[grab + 1].x - 0.03f, std::max(gCurve[grab - 1].x + 0.03f, mt));
            }
            if (ImGui::IsItemDeactivated()) { grab = -1; savePiece(); }
            // the floor is near silence, the ceiling is full: a dotted line each
            for (float dx = 0; dx <= cw; dx += 6.0f) { dl->AddCircleFilled(ImVec2(q.x + dx, q.y + ch), 0.9f, K(0.26f), 6); dl->AddCircleFilled(ImVec2(q.x + dx, q.y), 0.9f, K(0.10f), 6); }
            // what has gone by is filled in bright; what is still to come is the fainter outline ahead
            const int N = 96; ImVec2 prev = at(ImVec2(0, curveAt(0)));
            for (int i = 1; i <= N; i++) {
                const float t = i / (float)N; const ImVec2 cur = at(ImVec2(t, curveAt(t)));
                const bool past = started && t <= pt + 0.5f / N;
                dl->AddQuadFilled(prev, cur, ImVec2(cur.x, q.y + ch), ImVec2(prev.x, q.y + ch), P(!started ? 46 : past ? 96 : 24));
                dl->AddLine(prev, cur, !started ? P(255) : past ? K(0.95f) : P(170), past ? 2.4f : 1.8f);
                prev = cur;
            }
            for (int i = 0; i < (int)gCurve.size(); i++) {
                const ImVec2 c2 = at(gCurve[i]);
                const bool gone = started && gCurve[i].x < pt - 0.002f;
                dl->AddCircleFilled(c2, i == hoveredPoint || i == grab ? 7.0f : 5.0f, gone ? K(0.55f) : P(255), 20);
                if (started && i == nextPt) dl->AddCircle(c2, 9.5f, K(0.85f), 24, 1.5f);          // where it is heading
            }
            if (started) {      // now
                const ImVec2 sp = at(ImVec2(pt, curveAt(pt)));
                dl->AddLine(ImVec2(sp.x, q.y - 4), ImVec2(sp.x, q.y + ch + 4), K(0.55f), 1.0f);
                dl->AddCircleFilled(sp, 10.0f, P(70), 24); dl->AddCircleFilled(sp, 4.5f, K(1), 16);
            }
            if (hv && grab < 0) ImGui::SetTooltip("how intense the music is as the journey goes by: the top is full, the bottom line is near silence.\nDrag a point  ·  double-click to add one  ·  right-click to remove one");
        }
        y += curveH + (tight ? 10.0f : 14.0f);
        if (more) {   // in words: where it is, what it just left, what is coming; and two buttons to bend it from here
            auto word = [](float c) { return c < 0.06f ? "NEAR SILENCE" : c < 0.28f ? "QUIET" : c < 0.52f ? "GENTLE" : c < 0.78f ? "STRONG" : "FULL"; };
            auto clock = [](double sec, char* out, size_t n) { const int t = (int)std::lround(std::max(0.0, sec)); snprintf(out, n, "%d:%02d", t / 60, t % 60); };
            const float c = curveAt(pt), slope = curveAt(std::min(1.0f, pt + 0.01f)) - curveAt(std::max(0.0f, pt - 0.01f));
            char l1[80], l2[120], tb[16];
            snprintf(l1, sizeof l1, "%s%s", word(c), slope > 0.004f ? ", RISING" : slope < -0.004f ? ", FALLING" : "");
            l2[0] = 0;
            if (nextPt >= 0) { clock((gCurve[nextPt].x - pt) * len, tb, sizeof tb); snprintf(l2 + strlen(l2), sizeof l2 - strlen(l2), "%s%s in %s", l2[0] ? "   \xC2\xB7   " : "", word(gCurve[nextPt].y), tb); }
            else snprintf(l2 + strlen(l2), sizeof l2 - strlen(l2), "%sthe end", l2[0] ? "   \xC2\xB7   " : "");
            for (char* ch2 = l2; *ch2; ch2++) if (*ch2 >= 'A' && *ch2 <= 'Z') *ch2 = (char)(*ch2 + 32);
            spaced(ImVec2(x0, y + 1), K(0.42f), started ? "NOW" : "STARTS", 11.5f, 1.8f);
            const float lx = x0 + spacedW(started ? "NOW" : "STARTS", 11.5f, 1.8f) + 10;
            dl->PushClipRect(ImVec2(x0, y - 4), ImVec2(x0 + iw - 70, y + 40), true);
            spaced(ImVec2(lx, y), K(0.96f), l1, 13.0f, 1.2f);
            text(ImVec2(x0, y + 21), K(0.5f), l2, 12.0f);
            dl->PopClipRect();
            // bend the journey from here on: the past stays as it was played

            for (int i = 0; i < 2; i++) {
                const ImVec2 bc(x0 + iw - 13 - (1 - i) * 34, y + 14);
                ImGui::SetCursorScreenPos(ImVec2(bc.x - 14, bc.y - 14));
                if (ImGui::InvisibleButton(i ? "##cup" : "##cdown", ImVec2(28, 28))) bendJourney(i ? 0.25f : -0.25f);
                const bool hv = ImGui::IsItemHovered();
                dl->AddCircleFilled(bc, 14, IM_COL32(255, 255, 255, hv ? 34 : 16), 28); dl->AddCircle(bc, 14, kLine, 28);
                const float sgn = i ? -1.0f : 1.0f;
                dl->AddLine(ImVec2(bc.x - 5, bc.y - 2.5f * sgn), ImVec2(bc.x, bc.y + 2.5f * sgn), K(0.92f), 2.0f); dl->AddLine(ImVec2(bc.x, bc.y + 2.5f * sgn), ImVec2(bc.x + 5, bc.y - 2.5f * sgn), K(0.92f), 2.0f);
                if (hv) ImGui::SetTooltip(i ? "pick it up from here: the journey climbs over the next moments.\nClick again for more." : "bring it down from here. Keep clicking to take it all the way to near silence.");
            }
        }
        y += more ? 40 + (tight ? 6.0f : 14.0f) : 22.0f;
        spaced(ImVec2(x0, y + 4), K(0.9f), "INSTRUMENTS", 13.0f, 2.8f);
        if (!gMagenta.mrt3()) {      // (which model it is: the tag on the soundwave, above)
            static const char* kNote[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
            char lt[40];
            if (gMagenta.key < 0) snprintf(lt, sizeof lt, "ANY KEY"); else { snprintf(lt, sizeof lt, "%s %s", kNote[gMagenta.key], MagentaSrc::modeName(gMagenta.mode)); for (char* c = lt; *c; c++) *c = (char)toupper(*c); }
            const float pw = spacedW(lt, 11.5f, 1.4f) + 36, ph = 26;
            const ImVec2 p(x0 + iw - 34 - pw, y - 2);
            ImGui::SetCursorScreenPos(p);
            if (ImGui::InvisibleButton("##ckey", ImVec2(pw, ph))) ImGui::OpenPopup("##ckeyp");
            const bool hv = ImGui::IsItemHovered();
            dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph), gMagenta.key >= 0 ? P(hv ? 70 : 50) : IM_COL32(255, 255, 255, hv ? 30 : 14), ph / 2);
            spaced(ImVec2(p.x + 12, p.y + 6), K(0.9f), lt, 11.5f, 1.4f);
            const ImVec2 cv(p.x + pw - 14, p.y + ph / 2);
            dl->AddLine(ImVec2(cv.x - 4, cv.y - 1.5f), ImVec2(cv.x, cv.y + 2.5f), K(0.8f), 1.6f); dl->AddLine(ImVec2(cv.x, cv.y + 2.5f), ImVec2(cv.x + 4, cv.y - 1.5f), K(0.8f), 1.6f);
            if (hv) ImGui::SetTooltip("the key the music is held to: its home note and its scale.\nPick the key of the instrument you play along with (a C harmonica: C major).\nThe model is pulled to the key by holding the key's own chord underneath; it is a strong pull, not a lock.");
            if (ImGui::BeginPopup("##ckeyp")) {
                ImGui::TextDisabled("HOME NOTE");
                for (int k = 0; k < 12; k++) {
                    if (k % 6) ImGui::SameLine();
                    const bool on = gMagenta.key == k;
                    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.30f));
                    char id[12]; snprintf(id, sizeof id, "%s##kn%d", kNote[k], k);
                    if (ImGui::Button(id, ImVec2(40, 0))) { gMagenta.key = k; gMagenta.save(); }
                    if (on) ImGui::PopStyleColor();
                }
                ImGui::Separator();
                ImGui::TextDisabled("SCALE");
                for (int m = 0; m < MagentaSrc::kModes; m++)
                    if (ImGui::MenuItem(MagentaSrc::modeName(m), nullptr, gMagenta.key >= 0 && gMagenta.mode == m)) { gMagenta.mode = m; if (gMagenta.key < 0) gMagenta.key = 0; gMagenta.save(); }
                ImGui::Separator();
                if (ImGui::MenuItem("Any key (the model chooses)", nullptr, gMagenta.key < 0)) { gMagenta.key = -1; gMagenta.save(); }
                if (gMagenta.key >= 0) {       // the scale's notes, and the harmonicas that fit
                    ImGui::Separator();
                    std::string notes; const int mask = MagentaSrc::modeMask(gMagenta.mode);
                    for (int i = 0; i < 12; i++) if ((mask >> i) & 1) { notes += kNote[(gMagenta.key + i) % 12]; notes += "  "; }
                    ImGui::TextDisabled("notes:  %s", notes.c_str());
                    // a diatonic harmonica plays its own major key straight, the key a fifth up crossed (mixolydian), a tone up as dorian
                    static const int kOff[MagentaSrc::kModes] = {0, 3, 10, 5, 7, 8, 3};      // semitones from the tonic to the major key with the same notes
                    const int hk = (gMagenta.key + kOff[gMagenta.mode]) % 12;
                    if (gMagenta.mode != 6) ImGui::TextDisabled("harmonica:  a %s harp has exactly these notes", kNote[hk]);
                    else ImGui::TextDisabled("harmonica:  a %s harp is the nearest (one note differs)", kNote[hk]);
                }
                ImGui::EndPopup();
            }
        }
        {
            int freeK = -1; for (int k = 0; k < NI; k++) if (!used(k)) { freeK = k; break; }
            const ImVec2 pc(x0 + iw - 10, y + 10);
            ImGui::SetCursorScreenPos(ImVec2(pc.x - 14, pc.y - 14));
            static int addK = -1;
            if (ImGui::InvisibleButton("##cadd", ImVec2(28, 28)) && freeK >= 0) { addK = freeK; ImGui::OpenPopup("##caddp"); }
            const float al = freeK < 0 ? 0.2f : ImGui::IsItemHovered() ? 1.0f : 0.85f;
            dl->AddLine(ImVec2(pc.x - 8, pc.y), ImVec2(pc.x + 8, pc.y), K(al), 2.0f); dl->AddLine(ImVec2(pc.x, pc.y - 8), ImVec2(pc.x, pc.y + 8), K(al), 2.0f);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(freeK < 0 ? "five instruments is the most: remove one first" : "add an instrument, or build a new one");
            if (ImGui::BeginPopup("##caddp")) { if (addK >= 0) soundMenu(addK, true); ImGui::EndPopup(); }
        }
        y += tight ? 30 : 32;
        // Cue sits at the foot of the card: its field, then two lines (three when there is room) of what it did
        const float cueLH = 17.0f, footTop = b.y - footPad - 39 - 2 * cueLH - 4;
        const float rh = std::min(40.0f, std::max(24.0f, (footTop - y) / 5.0f - rowGap));
        static const char* kPlayTag[MagentaSrc::kPlay] = {"", "TOUCH", "WAVES"};
        int shown = 0; int ord[16], no = 0; for (int z = 0; z < 5; z++) { const int k = chanSlot(z); if (k >= 0 && k < NI && used(k)) ord[no++] = k; } for (int k = 0; k < NI && no < 16; k++) if (used(k) && std::find(ord, ord + no, k) == ord + no) ord[no++] = k;      // head first, feet last, like the canvas
        for (int oi = 0; oi < no; oi++) { const int k = ord[oi];
            MagentaSrc::Slot& s = gMagenta.slots[k];
            ImGui::PushID(700 + k);
            const ImVec2 r0(x0, y), r1(x0 + iw, y + rh); const bool rowOver = ImGui::IsMouseHoveringRect(r0, r1);
            const bool pick = k == gMagPick;
            // the one that leads is lit in its own colour, one that rests is dim: the same as on the timeline
            const bool seat = bandLive && gBand.p[k].here && !s.leaving, leads = seat && !gBand.personLeads() && gBand.leader() == k, rests = seat && gBand.p[k].part == AgentBand::Rest;
            if (leads) dl->AddRectFilled(ImVec2(r0.x - 10, r0.y), ImVec2(r1.x + 6, r1.y), layerCol(k, 60), 12);
            if (shown) dl->AddLine(ImVec2(x0, y - rowGap / 2), ImVec2(x0 + iw, y - rowGap / 2), K(0.06f), 1);
            dl->AddCircleFilled(ImVec2(x0 + 4, y + rh / 2), 3.5f, layerCol(k, s.leaving ? 90 : 255), 16);
            const float my = y + rh / 2, ink = s.leaving ? 0.35f : rests ? 0.45f : 0.96f;
            const float bx = r1.x - 24, sw = std::min(92.0f, iw * 0.26f), sx = bx - 14 - sw;
            const std::string title = calmName(k);
            ImGui::SetCursorScreenPos(r0);
            ImGui::InvisibleButton("##row", ImVec2(sx - 14 - r0.x, rh));
            if (ImGui::IsItemClicked(0)) { if (pick) ImGui::OpenPopup("##snd"); else gMagPick = k; }
            if (ImGui::IsItemClicked(1)) { gMagPick = k; ImGui::OpenPopup("##snd"); }
            if (ImGui::IsItemHovered()) {
                if (s.leaving) ImGui::SetTooltip("fading out");
                else if (!s.preset.empty()) ImGui::SetTooltip("a recording%s", pick ? "\nclick to change it" : "");
                else if (s.text2[0]) ImGui::SetTooltip("built from: %s\nand: %s%s", s.text, s.text2, pick ? "\nclick to change it" : "");
                else ImGui::SetTooltip("%s%s", s.text, pick ? "\nclick to change it" : "");
            }
            const float tagW = s.play ? spacedW(kPlayTag[s.play], 11.0f, 1.2f) + 10 : 0;
            dl->PushClipRect(r0, ImVec2(sx - 14 - tagW, r1.y), true);
            text(ImVec2(x0 + 18, my - 8.0f), K(ink), title.c_str(), 15.0f);
            dl->PopClipRect();
            if (s.play) spaced(ImVec2(sx - 14 - tagW + 4, my - 6), P(230), kPlayTag[s.play], 11.0f, 1.2f);
            // what of it is in the music right now (a TOUCH or WAVES instrument comes and goes)
            if (playing && s.play && s.w > 0.005f) dl->AddRectFilled(ImVec2(sx, my + 9), ImVec2(sx + sw * clamp01(s.w * gMagenta.playGain(k)), my + 11), P(200), 1.0f);
            float v = s.target;
            if (slider("##lvl", ImVec2(sx, my), sw, &v, s.leaving) && !s.leaving) composerWeight(k, v);
            if (ImGui::IsItemDeactivated()) gMagenta.save();
            ImGui::SetCursorScreenPos(ImVec2(bx, my - 15));
            if (ImGui::InvisibleButton("##more", ImVec2(30, 30))) { gShapeOpen = gShapeOpen == k ? -1 : k; gMagPick = k; }
            const bool mh = ImGui::IsItemHovered(), open = gShapeOpen == k;
            if (open || mh) dl->AddCircleFilled(ImVec2(bx + 15, my), 14, open ? K(1) : IM_COL32(255, 255, 255, 30), 32); (void)rowOver;
            if (!open) dl->AddCircle(ImVec2(bx + 15, my), 15, kLine, 32);
            for (int d = -1; d <= 1; d++) dl->AddCircleFilled(ImVec2(bx + 15 + d * 5.5f, my), 1.7f, open ? kWhite : K(0.9f), 8);
            if (mh) ImGui::SetTooltip("open this instrument: what it is made of, how it is played, when it sounds, its shape");
            if (ImGui::BeginPopup("##snd")) {
                if (gBand.on && gBand.p[k].here) {
                    AgentBand::Player& q = gBand.p[k];
                    ImGui::TextDisabled("TAKING TURNS");
                    if (ImGui::MenuItem("Lead next", nullptr, false, bandLive && q.ask != AgentBand::SitOut)) gBand.callLead(k);
                    if (ImGui::MenuItem("Takes its turn", nullptr, q.ask == 0)) q.ask = 0;
                    if (ImGui::MenuItem("Always plays", nullptr, q.ask == 1)) q.ask = 1;
                    if (ImGui::MenuItem("Sits out", nullptr, q.ask == 2)) q.ask = 2;
                    ImGui::Separator();
                }
                soundMenu(k, false); ImGui::EndPopup(); }
            ImGui::PopID();
            y += rh + rowGap; shown++;
        }
        { const char* mt = more ? "Less" : "More"; const float mw = textW(mt, 13.0f); const ImVec2 q(x0 + iw - mw, b.y - 30); ImGui::SetCursorScreenPos(ImVec2(q.x - 10, q.y - 8)); if (ImGui::InvisibleButton("##cmore", ImVec2(mw + 20, 30))) more = !more; text(q, K(ImGui::IsItemHovered() ? 1.0f : 0.5f), mt, 13.0f); }
        if (!shown) text(ImVec2(x0, y + 8), K(0.45f), "press + to add the first instrument", 14.0f);
#if defined(__APPLE__) && defined(__arm64__)
        {   // Cue works the same controls in MRT2 and MRT3: it is drawn for both
            const float lh = cueLineH();
            const int lines = std::min(3, (int)std::floor((b.y - footPad - 39 - (y + 2)) / lh));
            const bool compact = lines < 1;      // a very short window: Cue opens from a button instead
            if (compact) {
                ImGui::SetCursorScreenPos(ImVec2(x0, b.y - 42));
                if (ImGui::Button("Cue music")) ImGui::OpenPopup("##cuePopup");
            }
            if (!compact || ImGui::BeginPopup("##cuePopup")) {
                if (!compact) ImGui::SetCursorScreenPos(ImVec2(x0, b.y - footPad - 39 - lines * lh));
                drawCueField(compact ? 320.0f : iw, compact ? 3 : lines);
                if (compact) ImGui::EndPopup();
            }
            pollMusicCue();
        }
#endif
    }

    // ── the middle: the bed, or the shape of the instrument that is open ──
    const float ax0 = M + LW + 28, ax1 = W_ - M - RW - 28;
    const ImVec2 C = sh.C;       // the bed: the same place and size on every page
    static float lv[NZONES] = {0};
    {
        const MagHist& h = gMagHist[(gMagHistAt + kMagHistN - 1) % kMagHistN];
        for (int z = 0; z < NZONES; z++) {
            const float t = std::max(playing ? std::min(1.0f, std::sqrt(h.z[z]) * 1.6f) : 0.0f, std::min(1.0f, gEngine.meter[2 + z].load()));
            lv[z] += (t - lv[z]) * (t > lv[z] ? 0.5f : 0.08f);
        }
    }
    // ── the score: who plays when, and what is coming ──
    auto drawScore = [&](ImVec2 p0, ImVec2 p1, ImVec2 cen, float bedR, bool playing) {
        const double len = std::max(1.0, pieceLen()); const float now = (float)(gPieceT / len);
        auto clk = [](double sec, char* o, size_t z) { const int t = (int)std::max(0.0, sec); snprintf(o, z, "%d:%02d", t / 60, t % 60); };
        const auto& ev = upcoming();
        auto nextLine = [&](size_t i, char* o, size_t z) { if (i >= ev.size()) { o[0] = 0; return; } char c[16]; clk((ev[i].t - now) * len, c, sizeof c); snprintf(o, z, "%s  in %s", ev[i].what, c); };
        const bool room = p1.y - p0.y > 60.0f && gShapeOpen < 0;
        if (gShapeOpen >= 0) return;                        // the instrument's own panel has the middle of the page
        char l1[128], l2[128]; nextLine(0, l1, sizeof l1); nextLine(1, l2, sizeof l2);
        if (!room) return;
        const bool ahead = gScoreView == 2 || (gScoreView == 0 && playing);
        {   // one switch and one menu: the instruments take turns, and everything else about the timeline
            const float py = p0.y - 8, tw = textW("Take turns", 13.0f); static float kn = 1;
            const ImVec2 mc(p1.x - 12, py + 11), sp(p1.x - 24 - 14 - 36, py + 1);
            ImGui::SetCursorScreenPos(ImVec2(sp.x - tw - 14, py - 6));
            if (ImGui::InvisibleButton("##scturns", ImVec2(tw + 14 + 42, 34))) { gBand.on = !gBand.on; saveLive(); }
            const bool hv = ImGui::IsItemHovered();
            if (hv) ImGui::SetTooltip(gBand.on ? "one instrument leads while the others support or rest.\nClick: they all play all the time" : "click: the instruments take turns leading");
            kn += ((gBand.on ? 1.0f : 0.0f) - kn) * std::min(1.0f, io.DeltaTime * 14);
            text(ImVec2(sp.x - tw - 10, py + 4), K(hv ? 0.95f : 0.7f), "Take turns", 13.0f);
            dl->AddRectFilled(sp, ImVec2(sp.x + 36, sp.y + 20), K(0.16f), 10); dl->AddRectFilled(sp, ImVec2(sp.x + 36, sp.y + 20), P((int)(255 * kn)), 10);
            dl->AddCircleFilled(ImVec2(sp.x + 10 + 16 * kn, sp.y + 10), 8.0f, IM_COL32(255, 255, 255, 255), 28);
            ImGui::SetCursorScreenPos(ImVec2(mc.x - 14, mc.y - 16));
            if (ImGui::InvisibleButton("##scmore", ImVec2(28, 32))) ImGui::OpenPopup("##scmenu");
            { static bool shot = getenv("AVA_CREATE_MENU") != nullptr; if (shot) { shot = false; ImGui::OpenPopup("##scmenu"); } }      // screenshots
            const bool mh = ImGui::IsItemHovered();
            dl->AddCircleFilled(mc, 12, IM_COL32(255, 255, 255, mh ? 34 : 16), 28);
            for (int d = -1; d <= 1; d++) dl->AddCircleFilled(ImVec2(mc.x + d * 4.8f, mc.y), 1.5f, K(0.9f), 8);
            if (mh) ImGui::SetTooltip("the whole piece, a circle, loop, and how the turns go");
            if (ImGui::BeginPopup("##scmenu")) {
#include "score_menu.inc"
                ImGui::EndPopup();
            }
        }
        // lanes. t0 .. t1 = the stretch of the piece that is shown
        const float t0 = ahead ? now - (float)(12.0 / len) : 0.0f, t1 = ahead ? now + (float)(120.0 / len) : 1.0f;
        const float W3 = p1.x - p0.x; auto X = [&](float t) { return p0.x + (t - t0) / (t1 - t0) * W3; };
        {   // who leads now, and the one thing that comes next
            const float xe = p1.x - 190; float nx = p0.x; const int l = bandLive ? gBand.leader() : -1;
            std::string nowS = !bandLive ? "" : gBand.personLeads() ? "You lead" : l >= 0 ? calmName(l) + (gBand.answering >= 0 ? " answers" : " leads") : "All together";
            dl->PushClipRect(ImVec2(p0.x, p0.y - 8), ImVec2(xe, p0.y + 16), true);
            if (!nowS.empty()) {
                if (l >= 0 && !gBand.personLeads()) { dl->AddCircleFilled(ImVec2(nx + 5, p0.y + 5), 5, layerCol(l, 255), 24); nx += 18; }
                text(ImVec2(nx, p0.y - 3), K(0.96f), nowS.c_str(), 15.0f); nx += textW(nowS.c_str(), 15.0f) + 18;
            }
            const std::string nextS = std::string("Next: ") + l1;
            if (nx + textW(nextS.c_str(), 13.0f) <= xe) text(ImVec2(nx, p0.y - 2), K(0.55f), nextS.c_str(), 13.0f);      // whole or not at all
            dl->PopClipRect();
        }
        const float y0 = p0.y + 20, y1 = p1.y; int nl = 0; for (int k = 0; k < NI; k++) nl += used(k);
        dl->PushClipRect(ImVec2(p0.x, y0 - 2), ImVec2(p1.x, y1 + 2), true);
        for (int i = 0; i < 120; i++) {         // the journey behind them
            const float a = t0 + (t1 - t0) * i / 120.0f, b2 = t0 + (t1 - t0) * (i + 1) / 120.0f; if (b2 < 0 || a > 1) continue;
            dl->AddRectFilled(ImVec2(X(a), y1 - (y1 - y0) * curveHeard(clamp01(a))), ImVec2(X(b2), y1), P(a < now ? 16 : 34));
        }
        const float lh = std::min(13.0f, (y1 - y0) / std::max(1, nl)); float ly = y0;
        for (int k = 0; k < NI; k++) if (used(k)) {
            MagentaSrc::Slot& q = gMagenta.slots[k]; const float xa = std::max(p0.x - 20, X(q.from)), xb = std::min(p1.x + 20, X(q.to)), fd = (X(gMagenta.pieceFade) - X(0));
            if (xb > xa) {
                const int al = (int)(215 * (0.22f + 0.78f * std::min(1.0f, q.target * 2.5f)));      // a sound turned down is faint here too
                const ImU32 c1 = layerCol(k, al), c0 = layerCol(k, al / 6); const float f = std::min(fd, (xb - xa) / 2);
                const float la = q.from > 0.002f ? xa + f : xa, lb = q.to < 0.998f ? xb - f : xb, ya = ly + 1, yb = ly + lh - 1;
                if (la > xa) dl->AddRectFilledMultiColor(ImVec2(xa, ya), ImVec2(la, yb), c0, c1, c1, c0);
                dl->AddRectFilled(ImVec2(la, ya), ImVec2(lb, yb), c1);
                if (lb < xb) dl->AddRectFilledMultiColor(ImVec2(lb, ya), ImVec2(xb, yb), c1, c0, c0, c1);
                const float xn = X(now); if (xn > xa) dl->AddRectFilled(ImVec2(xa, ya), ImVec2(std::min(xn, xb), yb), IM_COL32(0, 0, 0, 110));
            }
            if (bandLive) for (const BandSpan& s : bandSpans()) if (s.slot == k && s.part != AgentBand::Lead) {      // bright leads, dim supports, empty rests
                const float ba = std::max(X(std::max(now, s.t0)), xa), bb = std::min(X(s.t1), xb); if (bb <= ba) continue;
                dl->AddRectFilled(ImVec2(ba, ly), ImVec2(bb, ly + lh), s.part == AgentBand::Rest ? IM_COL32(5, 5, 6, 225) : IM_COL32(5, 5, 6, 150));
            }
            if (bandLive) {      // further on than the turns are written: nobody leads there yet
                float te = now; for (const BandSpan& s : bandSpans()) te = std::max(te, s.t1);
                const float ba = std::max(X(te), xa); if (ba < xb) dl->AddRectFilled(ImVec2(ba, ly), ImVec2(xb, ly + lh), IM_COL32(5, 5, 6, 150));
            }
            // drag an end to say when it comes in or goes out; drag the middle to move it
            ImGui::PushID(7700 + k); static float g0 = 0, g1 = 0;
            for (int e = 0; e < 3; e++) {
                const float hx = e == 0 ? X(q.from) : e == 1 ? X(q.to) : 0;
                ImVec2 bp, bs; if (e < 2) { const float hc = std::min(p1.x - 6, std::max(p0.x + 6, hx)); if (std::fabs(hc - hx) > 12) continue; bp = ImVec2(hc - 6, ly); bs = ImVec2(12, lh); }
                else { if (xb - xa < 14) continue; const float ba = std::max(p0.x, xa), bb = std::min(p1.x, xb); if (bb - ba < 2) continue; bp = ImVec2(ba, ly); bs = ImVec2(bb - ba, lh); }
                ImGui::SetCursorScreenPos(bp); ImGui::InvisibleButton(e == 0 ? "##in" : e == 1 ? "##out" : "##mv", bs);
                if (ImGui::IsItemActivated()) { g0 = q.from; g1 = q.to; gMagPick = k; }
                const bool ac = ImGui::IsItemActive(), hv = ImGui::IsItemHovered();
                if (ac) { const float d = ImGui::GetMouseDragDelta(0, 0).x / W3 * (t1 - t0);
                    if (e == 0) { q.from = std::min(q.to - 0.03f, std::max(0.0f, g0 + d)); if (q.from < 0.008f) q.from = 0; }
                    else if (e == 1) { q.to = std::max(q.from + 0.03f, std::min(1.0f, g1 + d)); if (q.to > 0.992f) q.to = 1; }
                    else if (g0 > 0.002f || g1 < 0.998f) { const float dd = std::min(1.0f - g1, std::max(-g0, d)); q.from = g0 + dd; q.to = g1 + dd; } }
                if (ImGui::IsItemDeactivated()) gMagenta.save();
                if ((ac || hv) && e < 2) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW); dl->AddRectFilled(ImVec2(bp.x + 5, ly), ImVec2(bp.x + 8, ly + lh), K(1)); }
                if (ac || hv) { char a1[16], a2[16]; clk(q.from * len, a1, sizeof a1); clk(q.to * len, a2, sizeof a2); ImGui::SetTooltip("%s   %s to %s", calmName(k).c_str(), a1, a2); }
            }
            ImGui::PopID();
            ly += lh;
        }
        dl->AddLine(ImVec2(X(now), y0 - 2), ImVec2(X(now), y1 + 2), K(1), 1.5f);
        dl->PopClipRect();
    };
    auto zoneCol = [&](int z, float t, int a = 255) { (void)z; return IM_COL32((int)(34 + (120 - 34) * t), (int)(34 + (190 - 34) * t), (int)(38 + (255 - 38) * t), a); };
    auto zoneOn = [&](int z) { return !gZoneMute[z] && (gZoneSolo < 0 || gZoneSolo == z); };
    drawScore(ImVec2(M + LW + 28, C.y + sh.R * 0.87f + 14), ImVec2(W_ - M - RW - 28, H_ - 78), C, sh.R * 0.87f, playing);
    if (gShapeOpen < 0) {
        { gBedCore = false; drawOctagon(dl, C, sh.R); gBedCore = true; }      // the same glass as on every other page
        { canvasStep(std::min(io.DeltaTime, 0.1f), playing && !gCvBody, false); float mc[3], lvl = 0; const float R1 = sh.R * 0.88f, sz = R1 * 0.60f; const GLuint t = canvasCore(170, std::max(1.0f, io.DisplayFramebufferScale.x), mc, lvl);
          for (int g = 12; g > 0; g--) dl->AddCircleFilled(C, R1 * (0.16f + 0.0145f * g), IM_COL32(4, 4, 9, 70), 64); for (int g = 12; g > 0; g--) dl->AddCircleFilled(C, R1 * (0.06f + 0.024f * g), ImGui::ColorConvertFloat4ToU32(ImVec4(mc[0], mc[1], mc[2], 0.008f + 0.020f * lvl)), 64);
          if (t) { dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { glBlendFunc(GL_SRC_ALPHA, GL_ONE); }, nullptr); dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(C.x - sz / 2, C.y - sz / 2), ImVec2(C.x + sz / 2, C.y + sz / 2), ImVec2(0, 1), ImVec2(1, 0)); dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr); } }
    } else {
        // ── one instrument, opened: what it is made of, how it is played, when it sounds, its shape ──
        const int ks = gShapeOpen;
        MagentaSrc::Slot& s = gMagenta.slots[ks];
        const float cwd = std::min(ax1 - ax0, 720.0f), chd = std::min(bottom - top, 610.0f);
        const ImVec2 a(std::floor(C.x - cwd / 2), std::floor(C.y - chd / 2)), b(a.x + cwd, a.y + chd);
        for (int i = 6; i >= 1; i--) dl->AddRectFilled(ImVec2(a.x - i * 4, a.y - i * 3 + 10), ImVec2(b.x + i * 4, b.y + i * 5 + 6), IM_COL32(0, 0, 0, 22), 30 + i * 4);
        dl->AddRectFilled(a, b, IM_COL32(20, 20, 23, 255), 30); dl->AddRect(a, b, kLine, 30);
        std::string nm, var; nameOf(s, nm, var);
        {
            float x = a.x + 44; const float ty = a.y + 36;
            spaced(ImVec2(x, ty), K(0.96f), nm.c_str(), 17.0f, 3.6f); x += spacedW(nm.c_str(), 17.0f, 3.6f) + 16;
            if (!var.empty()) {
                dl->AddLine(ImVec2(x, ty + 9), ImVec2(x + 22, ty + 9), K(0.9f), 1.5f); x += 38;
                dl->PushClipRect(ImVec2(x, a.y), ImVec2(b.x - 330, b.y), true);
                spaced(ImVec2(x, ty + 2), K(0.6f), var.c_str(), 13.5f, 2.2f);
                dl->PopClipRect();
            }
            {   // how fine the picture of the music is: the highest degree of spherical harmonic in the sum
                const float sw2 = 110, sx2 = b.x - 96 - sw2 - 24;
                spaced(ImVec2(sx2 - spacedW("DETAIL", 11.5f, 2.0f) - 16, ty + 3), K(0.5f), "DETAIL", 11.5f, 2.0f);
                float v = gMagenta.shDeg / 8.0f;
                if (slider("##shdeg", ImVec2(sx2, ty + 9), sw2, &v)) gMagenta.shDeg = v * 8.0f;
                if (ImGui::IsItemDeactivated()) gMagenta.save();
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("highest degree of spherical harmonic: %.1f of 8\nThe form is the sum of spherical harmonics up to this degree, one degree for each band of the music\n(lowest sounds = the broadest shapes). Lower = rounder, higher = finer detail.", gMagenta.shDeg);
                char dg[8]; snprintf(dg, sizeof dg, "%.0f", gMagenta.shDeg);
                text(ImVec2(sx2 + sw2 + 10, ty + 1), K(0.9f), dg, 14.0f);
            }
            const ImVec2 xc(b.x - 50, a.y + 44);
            ImGui::SetCursorScreenPos(ImVec2(xc.x - 16, xc.y - 16));
            if (ImGui::InvisibleButton("##cshx", ImVec2(32, 32))) gShapeOpen = -1;
            const float al = ImGui::IsItemHovered() ? 1.0f : 0.85f;
            dl->AddLine(ImVec2(xc.x - 8, xc.y - 8), ImVec2(xc.x + 8, xc.y + 8), K(al), 2.0f); dl->AddLine(ImVec2(xc.x - 8, xc.y + 8), ImVec2(xc.x + 8, xc.y - 8), K(al), 2.0f);
        }
        const bool can = gMagenta.shapes(ks);
        const float footH = gBuildOpen ? 124.0f : 22.0f, headH = 78.0f;      // the builder, when unfolded, takes the foot and the left column
        const float midY = a.y + headH + (chd - headH - footH) / 2;
        if (gBuildOpen) {   // how it is played
            const float pw = 100, ph = 34, gp = 12, x = a.x + 28, y0 = midY - (5 * ph + 4 * gp) / 2 + 10;
            spacedC(ImVec2(x + pw / 2, y0 - 22), K(0.5f), "PLAYED", 11.5f, 2.0f);
            for (int i = 0; i < MagentaSrc::kArtic; i++) {
                const ImVec2 p(x, y0 + i * (ph + gp));
                ImGui::SetCursorScreenPos(p);
                char id[16]; snprintf(id, sizeof id, "##pl%d", i);
                if (ImGui::InvisibleButton(id, ImVec2(pw, ph)) && can) { s.artic = s.artic == i ? -1 : i; gMagenta.save(); }
                const bool on = s.artic == i, hv = ImGui::IsItemHovered();
                dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph), K(0), ph / 2); artChoice(dl, p, ImVec2(p.x + pw, p.y + ph), on, hv, ph / 2);
                spacedC(ImVec2(p.x + pw / 2, p.y + ph / 2), on ? artInk(true) : K(can ? 0.92f : 0.35f), kPlayed[i], 13.0f, 2.0f);
                if (hv) ImGui::SetTooltip(can ? "how the instrument is played. Click again to let it play as it comes." : "a sound described in your own words plays as it comes");
            }
        }
        const float lx0 = gBuildOpen ? a.x + 28 + 100 : a.x + 14;      // where the picture starts
        const float rx = b.x - 28;
        const ImVec2 sc(std::floor((lx0 + rx) / 2), midY + 2);
        const float Rs = std::min((rx - (lx0)) / 2 - 16, (chd - headH - footH) / 2 - 8) / 1.5f;
        {   // the instrument's shape as a solid form, standing in the sound space (a dotted plane and its three directions)
            {   // the panel always opens looking straight down on the grid: the square you can move in, flat and whole
                static int wasOpen = -1;
                if (wasOpen < 0 && gShapeOpen >= 0) { gGridViewTurn = 0; gMagenta.viewTilt = 1.5708f; gMagenta.viewDepth = 60.0f; }
                wasOpen = gShapeOpen;
            }
            {   // screenshot hook (with AVA_SHOT): AVA_GRID_VIEW=above | front
                static bool once = false;
                if (!once) { once = true; if (const char* e = getenv("AVA_GRID_VIEW")) { gGridViewTurn = 0; gMagenta.viewTilt = e[0] == 'f' ? 0.0f : 1.5708f; gMagenta.viewDepth = 60.0f; } }
            }
            // the eye: turned round the grid (gGridViewTurn) and lifted over it (viewTilt: 0 = level with it, a quarter turn = straight down on it)
            const float cva = std::cos(gGridViewTurn), sva = std::sin(gGridViewTurn), cvb = std::cos(-gMagenta.viewTilt), svb = std::sin(-gMagenta.viewTilt);
            const float V[9] = {cva, 0, sva, svb * sva, cvb, -svb * cva, -cvb * sva, svb, cvb * cva};
            auto view = [&](const float* p, float* o) { o[0] = V[0] * p[0] + V[1] * p[1] + V[2] * p[2]; o[1] = V[3] * p[0] + V[4] * p[1] + V[5] * p[2]; o[2] = V[6] * p[0] + V[7] * p[1] + V[8] * p[2]; };
            const float Dp = gMagenta.viewDepth;      // how far the eye is: what is nearer is drawn larger
            auto scr = [&](const float* v) { const float k = Dp / (Dp + v[2]); return ImVec2(sc.x + v[0] * Rs * k, sc.y - v[1] * Rs * k); };
            // The solid is the music itself: a sum of spherical harmonics. Each band of what the model is playing
            // (lowest to highest) feeds one degree (0 .. 8): the band's level is that degree's amount, shared between
            // its orders by how hard the band is striking (held notes sit in the rings around the axis, strikes move
            // out into the lobes), and each order's phase turns at a speed set by the band's level and the stereo
            // width. Everything is eased, so the form only ever changes continuously.
            // (the sum itself is kept up every frame by shTick, so the bed can feel it while this panel is shut)
            // only < 0: the whole sum, as instrument `ss` wears it (amp = how much of the music's detail and size it gets).
            // only = l: that one degree alone, as its own solid.
            auto radG = [&](const float* m, int only, const MagentaSrc::Slot& ss, float amp) {
                const float f = shSum(m, only);
                if (only >= 0) return 0.62f * std::min(1.4f, std::max(0.10f, 0.40f + 0.30f * shE[only] + 0.55f * f / (1.0f + 0.25f * only)));
                const float ln = 1.0f + 0.38f * (m[0] * ss.pos[0] + m[1] * ss.pos[1] + m[2] * ss.pos[2]);
                return 0.62f * std::min(1.5f, std::max(0.10f, (shBase + 0.25f * shA[0][0] + 0.30f * f * amp) * ln * (0.45f + 0.55f * amp)));
            };
            auto radius = [&](const float* m) { return radG(m, -1, s, 1.0f); };
            // one small solid of the stack: degree `only` alone, or the whole sum as instrument `slot` wears it
            auto solid = [&](ImVec2 cen, float unit, int only, int slot, float amp, int alpha) {
                const MagentaSrc::Slot& ss = gMagenta.slots[slot];
                const int NT = 16, NP = 26;
                struct SV { float v[3]; ImVec2 p; float r; };
                static std::vector<SV> sv; static std::vector<ImU32> scol; static std::vector<std::pair<float, int>> sf;
                sv.resize((size_t)(NT + 1) * NP); scol.resize(sv.size()); sf.clear();
                for (int it = 0; it <= NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const float th = it / (float)NT * 3.1415927f, ph = ip / (float)NP * 6.2831853f;
                        const float m[3] = {std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph)};
                        float w3[3]; const float r = radG(m, only, ss, amp);
                        MagentaSrc::spin(ss.rotAxis, only >= 0 ? 0.0f : ss.rot, m, w3);
                        SV& o = sv[(size_t)it * NP + ip];
                        for (float& q2 : w3) q2 *= r;
                        view(w3, o.v); o.r = r;
                        const float kk = Dp / (Dp + o.v[2]);
                        o.p = ImVec2(cen.x + o.v[0] * unit * kk, cen.y - o.v[1] * unit * kk);
                    }
                const float Lx = -0.42f, Ly = 0.68f, Lz = -0.60f;
                for (int it = 0; it <= NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const SV& o = sv[(size_t)it * NP + ip];
                        const SV& u0 = sv[(size_t)std::max(0, it - 1) * NP + ip], &u1 = sv[(size_t)std::min(NT, it + 1) * NP + ip];
                        const SV& w0 = sv[(size_t)it * NP + (ip + NP - 1) % NP], &w1 = sv[(size_t)it * NP + (ip + 1) % NP];
                        const float e1[3] = {u1.v[0] - u0.v[0], u1.v[1] - u0.v[1], u1.v[2] - u0.v[2]}, e2[3] = {w1.v[0] - w0.v[0], w1.v[1] - w0.v[1], w1.v[2] - w0.v[2]};
                        float nn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                        float nl = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                        if (nl < 1e-7f) { nn[0] = o.v[0]; nn[1] = o.v[1]; nn[2] = o.v[2]; nl = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]) + 1e-9f; }
                        const float sgn = (nn[0] * o.v[0] + nn[1] * o.v[1] + nn[2] * o.v[2]) < 0 ? -1.0f / nl : 1.0f / nl;
                        for (float& q2 : nn) q2 *= sgn;
                        const float diff = std::max(0.0f, nn[0] * Lx + nn[1] * Ly + nn[2] * Lz), rim = std::pow(1.0f - std::min(1.0f, std::fabs(nn[2])), 3.0f);
                        const float sh2 = (0.14f + 0.86f * diff) * (0.58f + 0.42f * std::min(1.0f, o.r * 1.4f)), hl = std::pow(diff, 16.0f) * 0.5f + rim * 0.28f;
                        scol[(size_t)it * NP + ip] = shadeCol(slot, sh2, hl, alpha);
                    }
                for (int it = 0; it < NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const int i0 = it * NP + ip, i1 = it * NP + (ip + 1) % NP, i2 = (it + 1) * NP + (ip + 1) % NP, i3 = (it + 1) * NP + ip;
                        sf.push_back({(sv[i0].v[2] + sv[i1].v[2] + sv[i2].v[2] + sv[i3].v[2]) * 0.25f, i0});
                    }
                std::sort(sf.begin(), sf.end(), [](const std::pair<float, int>& x2, const std::pair<float, int>& y2) { return x2.first > y2.first; });
                const ImVec2 uv = dl->_Data->TexUvWhitePixel;
                for (const auto& fq : sf) {
                    const int i0 = fq.second, it = i0 / NP, ip = i0 % NP, i1 = it * NP + (ip + 1) % NP, i2 = (it + 1) * NP + (ip + 1) % NP, i3 = (it + 1) * NP + ip;
                    dl->PrimReserve(6, 4);
                    const ImDrawIdx b0 = (ImDrawIdx)dl->_VtxCurrentIdx;
                    dl->PrimWriteIdx(b0); dl->PrimWriteIdx((ImDrawIdx)(b0 + 1)); dl->PrimWriteIdx((ImDrawIdx)(b0 + 2));
                    dl->PrimWriteIdx(b0); dl->PrimWriteIdx((ImDrawIdx)(b0 + 2)); dl->PrimWriteIdx((ImDrawIdx)(b0 + 3));
                    dl->PrimWriteVtx(sv[i0].p, uv, scol[i0]); dl->PrimWriteVtx(sv[i1].p, uv, scol[i1]);
                    dl->PrimWriteVtx(sv[i2].p, uv, scol[i2]); dl->PrimWriteVtx(sv[i3].p, uv, scol[i3]);
                }
            };
            {   // which picture: the sum, its degrees stacked, or the instruments stacked
                static const char* kV[3] = {"SUM", "DEGREES", "INSTRUMENTS"};
                static const char* kVTip[3] = {"the form: every degree of spherical harmonic added into one solid, on its grid",
                    "the same sum taken apart: one solid for each degree, stacked from the lowest band (bottom) to the highest (top).\nAdded together they are the form. DETAIL sets how many there are.",
                    "every instrument's form, stacked in the order of the list.\nThe model plays one mix, so they all read the same music: each is sized by its own level,\nleans by its place on its grid and is turned by its own rotation."};
                float tw = 0; for (const char* t : kV) tw += spacedW(t, 10.5f, 1.4f) + 22;
                float vx0 = rx - 14 - tw; const float vy = a.y + headH + 2;
                dl->AddRectFilled(ImVec2(vx0, vy), ImVec2(vx0 + tw, vy + 24), IM_COL32(255, 255, 255, 16), 12);
                dl->AddRect(ImVec2(vx0, vy), ImVec2(vx0 + tw, vy + 24), kLine, 12);
                for (int i = 0; i < 3; i++) {
                    const float w1 = spacedW(kV[i], 10.5f, 1.4f) + 22;
                    ImGui::SetCursorScreenPos(ImVec2(vx0, vy));
                    char id[16]; snprintf(id, sizeof id, "##shv%d", i);
                    if (ImGui::InvisibleButton(id, ImVec2(w1, 24))) gShView = i;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kVTip[i]);
                    if (gShView == i) dl->AddRectFilled(ImVec2(vx0, vy), ImVec2(vx0 + w1, vy + 24), K(1), 12);
                    spaced(ImVec2(vx0 + 11, vy + 6), gShView == i ? kWhite : K(ImGui::IsItemHovered() ? 1.0f : 0.75f), kV[i], 10.5f, 1.4f);
                    vx0 += w1;
                }
            }
            const float buildW = spacedW("BUILD", 10.5f, 1.4f) + 22;
            {   // BUILD: unfold how it is played, what it is made of, when it sounds, and keeping it
                const ImVec2 bp(lx0 + 14, a.y + headH + 2);
                ImGui::SetCursorScreenPos(bp);
                if (ImGui::InvisibleButton("##buildtg", ImVec2(buildW, 24))) gBuildOpen = !gBuildOpen;
                const bool bh = ImGui::IsItemHovered();
                dl->AddRectFilled(bp, ImVec2(bp.x + buildW, bp.y + 24), gBuildOpen ? K(bh ? 0.9f : 1.0f) : IM_COL32(255, 255, 255, bh ? 34 : 16), 12);
                if (!gBuildOpen) dl->AddRect(bp, ImVec2(bp.x + buildW, bp.y + 24), kLine, 12);
                spaced(ImVec2(bp.x + 11, bp.y + 6), gBuildOpen ? kWhite : K(0.8f), "BUILD", 10.5f, 1.4f);
                if (bh) ImGui::SetTooltip(gBuildOpen ? "fold the builder away" : "build the instrument: how it is played, a second sound melted in, when it sounds, and keeping it");
            }
            {   // RANGE: the instrument's part. Its role, the notes it keeps between, its own note, how much it plays, and the box it travels in
                const float gridW = spacedW("GRID", 10.5f, 1.4f) + 22, fw0 = spacedW("FEEL", 10.5f, 1.4f) + 22, rw = spacedW("RANGE", 10.5f, 1.4f) + 22;
                const ImVec2 rp(lx0 + 14 + buildW + 8 + (gShView == 0 ? gridW + 8 : 0) + fw0 + 8, a.y + headH + 2);
                static const char* kNn[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
                auto nn = [&](int n, char* o, size_t z) { snprintf(o, z, "%s%d", kNn[((n % 12) + 12) % 12], n / 12 - 1); };
                const bool set = s.role >= 0 || s.lo > 24 || s.hi < 96 || s.home >= 0 || s.dens != 0 || s.span[0] > 0 || s.span[1] > 0 || s.span[2] > 0;
                ImGui::SetCursorScreenPos(rp);
                static bool rangeHook = getenv("AVA_CREATE_RANGE") != nullptr;
                if (ImGui::InvisibleButton("##rangeset", ImVec2(rw, 24)) || rangeHook) { rangeHook = false; ImGui::OpenPopup("##rangep"); }
                const bool rh = ImGui::IsItemHovered();
                dl->AddRectFilled(rp, ImVec2(rp.x + rw, rp.y + 24), set ? K(rh ? 0.9f : 1.0f) : IM_COL32(255, 255, 255, rh ? 34 : 16), 12);
                if (!set) dl->AddRect(rp, ImVec2(rp.x + rw, rp.y + 24), kLine, 12);
                spaced(ImVec2(rp.x + 11, rp.y + 6), set ? kWhite : K(0.8f), "RANGE", 10.5f, 1.4f);
                if (rh) ImGui::SetTooltip("this instrument's part: its role, the notes it keeps between, a note of its own,\nhow much it plays, and the range it travels in on the grid");
                ImGui::SetNextWindowPos(ImVec2(rp.x, rp.y + 30), ImGuiCond_Appearing);
                if (ImGui::BeginPopup("##rangep")) {
                    bool ch = false;
                    ImGui::TextDisabled("ITS ROLE");
                    for (int r = -1; r < MagentaSrc::kRoles; r++) {
                        if (r >= 0 && r != 3) ImGui::SameLine();
                        const bool on = s.role == r;
                        if (on) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(120, 190, 255, 150));
                        char id[24]; snprintf(id, sizeof id, "%s##role%d", MagentaSrc::roleName(r), r);
                        if (ImGui::SmallButton(id)) { s.role = r; ch = true; }
                        if (on) ImGui::PopStyleColor();
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("THE NOTES IT KEEPS BETWEEN");
                    char a1[8], a2[8]; nn(s.lo, a1, sizeof a1); nn(s.hi, a2, sizeof a2);
                    ImGui::SetNextItemWidth(240);
                    if (ImGui::DragIntRange2("##notes", &s.lo, &s.hi, 0.25f, 24, 96, a1, a2)) { s.lo = std::min(95, std::max(24, s.lo)); s.hi = std::min(96, std::max(s.lo + 1, s.hi)); if (s.home >= 0) s.home = std::min(s.hi, std::max(s.lo, s.home)); }
                    ch |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::SameLine(); ImGui::TextDisabled(s.lo <= 24 && s.hi >= 96 ? "no limit" : s.hi <= 52 ? "low: felt on the bed" : s.lo >= 60 ? "high: heard, not felt" : "");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("C1 is 33 Hz and C2 is 65 Hz: the bed's rings play 10 to 80 Hz, so a part kept under about C3 is one you feel");
                    bool own = s.home >= 0;
                    if (ImGui::Checkbox("holds a note of its own", &own)) { s.home = own ? std::min(s.hi, std::max(s.lo, gMagenta.key >= 0 ? 36 + gMagenta.key : 36)) : -1; ch = true; }
                    if (own) {
                        char hn[8]; nn(s.home, hn, sizeof hn);
                        ImGui::SameLine(); ImGui::SetNextItemWidth(110);
                        ImGui::SliderInt("##home", &s.home, s.lo, s.hi, hn);
                        ch |= ImGui::IsItemDeactivatedAfterEdit();
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("this note is held for the model whenever this instrument sounds, like a key held down:\nthe music is built on it. The one control here that is a real note, not a lean.");
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("HOW MUCH IT PLAYS");
                    ImGui::SetNextItemWidth(240);
                    ImGui::SliderFloat("##dens", &s.dens, -1.0f, 1.0f, s.dens < -0.33f ? "a note now and then" : s.dens > 0.33f ? "busy" : "as it comes");
                    ch |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::Separator();
                    ImGui::TextDisabled("ITS RANGE ON THE GRID  (option-drag on the grid draws it)");
                    static const char* kAx[3] = {"soft / intense", "still / moving", "close / vast"};
                    for (int ax = 0; ax < 3; ax++) {
                        ImGui::SetNextItemWidth(240);
                        char id[32]; snprintf(id, sizeof id, "%s##span%d", kAx[ax], ax);
                        ImGui::SliderFloat(id, &s.span[ax], 0.0f, 1.0f, s.span[ax] < 0.004f ? "stays put" : "%.2f each way");
                        ch |= ImGui::IsItemDeactivatedAfterEdit();
                    }
                    ImGui::SetNextItemWidth(240);
                    ImGui::SliderFloat("one crossing (s)", &s.roam, 3.0f, 300.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
                    ch |= ImGui::IsItemDeactivatedAfterEdit();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how long the sound takes to travel across its range and back: short is a ripple, long is a tide");
                    ImGui::Separator();
                    if (!gMagenta.ranges()) ImGui::TextDisabled("role, notes and how much it plays need range.f32 and role.f32\n(tools/make_sound_axes.py): they are not installed");
                    else if (!can) ImGui::TextDisabled("a sound typed in your own words plays as it comes: only its own note applies");
                    else ImGui::TextDisabled("The model plays one mix, so role, notes and how much\nare leans on its style, not locks. Its own note is held for real.");
                    if (ImGui::SmallButton("Back to free")) { s.role = -1; s.lo = 24; s.hi = 96; s.home = -1; s.dens = 0; s.span[0] = s.span[1] = s.span[2] = 0; s.roam = 24; ch = true; }
                    if (ch) gMagenta.save();
                    ImGui::EndPopup();
                }
            }
            if (gShView == 0) {   // TOP / FRONT: the two flat views of the grid, one click each
                static const char* kVw[2] = {"TOP", "FRONT"};
                float vx = lx0 + 14; const float vy = b.y - footH - 30;
                for (int i = 0; i < 2; i++) {
                    const float w1 = spacedW(kVw[i], 10.5f, 1.4f) + 22;
                    const bool on = std::fabs(gGridViewTurn) < 0.01f && std::fabs(gMagenta.viewTilt - (i ? 0.0f : 1.5708f)) < 0.01f;
                    ImGui::SetCursorScreenPos(ImVec2(vx, vy));
                    char id[16]; snprintf(id, sizeof id, "##vw%d", i);
                    if (ImGui::InvisibleButton(id, ImVec2(w1, 24))) { gGridViewTurn = 0; gMagenta.viewTilt = i ? 0.0f : 1.5708f; gMagenta.viewDepth = 60.0f; gMagenta.save(); }
                    const bool hv = ImGui::IsItemHovered();
                    artChoice(dl, ImVec2(vx, vy), ImVec2(vx + w1, vy + 24), on, hv, 12);
                    spaced(ImVec2(vx + 11, vy + 6), artInk(on, hv), kVw[i], 10.5f, 1.4f);
                    if (hv) ImGui::SetTooltip(i ? "from the front: SOFT left, INTENSE right, STILL down, MOVING up" : "from above: SOFT left, INTENSE right, CLOSE near, VAST far");
                    vx += w1 + 8;
                }
            }
            {   // FEEL: the bed feels this form. The body lies down one side of it; turning walks it round to another side
                const float gridW = spacedW("GRID", 10.5f, 1.4f) + 22, fw = spacedW("FEEL", 10.5f, 1.4f) + 22;
                const ImVec2 fp(lx0 + 14 + buildW + 8 + (gShView == 0 ? gridW + 8 : 0), a.y + headH + 2);
                ImGui::SetCursorScreenPos(fp);
                if (ImGui::InvisibleButton("##feelset", ImVec2(fw, 24))) ImGui::OpenPopup("##feelp");
                const bool fh = ImGui::IsItemHovered(), fon = gMagenta.feel;
                artChoice(dl, fp, ImVec2(fp.x + fw, fp.y + 24), fon, fh, 12);
                spaced(ImVec2(fp.x + 11, fp.y + 6), artInk(fon, fh), "FEEL", 10.5f, 1.4f);
                if (fh) ImGui::SetTooltip("feel this form on the bed: the body lies down one side of it, head at the top, feet at the bottom,\nand every zone is as strong as the form reaches towards it. One mix has no direction of its own:\nthis gives it one, and TURN lets you feel the same music from another side.");
                if (ImGui::BeginPopup("##feelp")) {
                    if (ImGui::Checkbox("feel the form on the bed", &gMagenta.feel)) gMagenta.save();
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderAngle("turn", &gMagenta.feelTurn, -180.0f, 180.0f, "%.0f deg");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("which side of the form the body lies on: the perspective it is felt from");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderFloat("depth", &gMagenta.feelDepth, 0.0f, 1.0f, "%.2f");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how much of the form is felt: 0 = every zone alike, 1 = the hollows go nearly silent.\nIt only ever turns zones down, never up.");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    ImGui::Separator();
                    ImGui::TextDisabled("THE BODY NOW");
                    for (int z = 0; z < NZONES; z++) { ImGui::ProgressBar(gFeelGain[z], ImVec2(160, 5), ""); ImGui::SameLine(); ImGui::TextUnformatted(kZoneNames[z]); }
                    ImGui::EndPopup();
                }
            }
            if (gShView != 0) {
                // the stack: solids standing on top of each other in one column
                static const char* kBandShort[MagentaSrc::kBands] = {"under 60 Hz", "60-120 Hz", "120-250 Hz", "250-500 Hz", "0.5-1 kHz", "1-2 kHz", "2-4 kHz", "4-8 kHz", "over 8 kHz"};
                int item[9], n = 0;
                if (gShView == 1) { const int top2 = std::min(SHL, (int)std::ceil(gMagenta.shDeg)); for (int l = top2; l >= 0; l--) item[n++] = l; }      // top of the column first
                else for (int k = 0; k < NI; k++) if (used(k)) item[n++] = k;
                const float yT = a.y + headH + 38, yB = b.y - footH - 6;
                const float cell = std::min(150.0f, (yB - yT) / std::max(1, n)), unit = std::min(Rs * 1.5f, cell / 2 / 0.40f);      // a plain one just touches the ones above and under it
                const float y0s = (yT + yB) / 2 - cell * n / 2;
                for (int q2 = n - 1; q2 >= 0; q2--) {          // from the bottom up, so each one stands in front of the one under it
                    const ImVec2 cen(sc.x, y0s + cell * (q2 + 0.5f));
                    const int it = item[q2];
                    char l1[48], l2[48];
                    float lvl;
                    if (gShView == 1) {
                        solid(cen, unit, it, ks, 1.0f, 255);
                        lvl = clamp01(shE[it]);
                        snprintf(l1, sizeof l1, "DEGREE %d", it); snprintf(l2, sizeof l2, "%s", kBandShort[it]);
                    } else {
                        const MagentaSrc::Slot& ss = gMagenta.slots[it];
                        lvl = clamp01(ss.w * gMagenta.playGain(it));
                        solid(cen, unit, -1, it, 0.25f + 0.75f * lvl, it == ks ? 255 : 215);
                        snprintf(l1, sizeof l1, "%s", titleOf(ss).c_str()); snprintf(l2, sizeof l2, "level %.0f%%", lvl * 100.0f);
                    }
                    const float tx = lx0 + 18;
                    dl->PushClipRect(ImVec2(tx, cen.y - 20), ImVec2(sc.x - unit * 0.62f - 6, cen.y + 20), true);
                    spaced(ImVec2(tx, cen.y - (cell > 60 ? 14 : 7)), K(gShView == 2 && it == ks ? 1.0f : 0.8f), l1, 11.0f, 1.4f);
                    if (cell > 60) text(ImVec2(tx, cen.y + 2), K(0.45f), l2, 12.0f);
                    dl->PopClipRect();
                    const float bx0 = rx - 14 - 70, bw2 = 70;
                    dl->AddRectFilled(ImVec2(bx0, cen.y - 1.5f), ImVec2(bx0 + bw2, cen.y + 1.5f), K(0.07f), 1.5f);
                    if (lvl > 0.01f) dl->AddRectFilled(ImVec2(bx0, cen.y - 1.5f), ImVec2(bx0 + bw2 * lvl, cen.y + 1.5f), P(255), 1.5f);
                    if (gShView == 2) {        // click a form: open that instrument
                        ImGui::SetCursorScreenPos(ImVec2(sc.x - unit * 0.6f, cen.y - cell / 2));
                        char id[16]; snprintf(id, sizeof id, "##shs%d", it);
                        if (ImGui::InvisibleButton(id, ImVec2(unit * 1.2f, cell))) { gShapeOpen = it; gMagPick = it; }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("open %s", l1);
                    }
                }
                if (!n) spacedC(sc, K(0.4f), "NO INSTRUMENTS", 12.0f, 2.0f);
            } else {
            // The grid is the instrument's own ground: ROTATION turns it (and the instrument on it) against the three
            // fixed directions of the sound space, so where the handle ends up is what is heard.
            static const char* kEnd[3][2] = {{"SOFT", "INTENSE"}, {"STILL", "MOVING"}, {"CLOSE", "VAST"}};
            auto L2W = [&](const float* p, float* o) { MagentaSrc::spin(s.rotAxis, s.rot, p, o); };
            auto W2L = [&](const float* p, float* o) { MagentaSrc::spin(s.rotAxis, -s.rot, p, o); };
            float q[3]; L2W(s.pos, q);
            int labHv = -1;
            {   // the grid's own settings
                const ImVec2 gp(lx0 + 14 + buildW + 8, a.y + headH + 2);
                const float gw = spacedW("GRID", 10.5f, 1.4f) + 22;
                ImGui::SetCursorScreenPos(gp);
                if (ImGui::InvisibleButton("##gridset", ImVec2(gw, 24))) ImGui::OpenPopup("##gridsetp");
                const bool gh = ImGui::IsItemHovered();
                dl->AddRectFilled(gp, ImVec2(gp.x + gw, gp.y + 24), IM_COL32(255, 255, 255, gh ? 34 : 16), 12);
                dl->AddRect(gp, ImVec2(gp.x + gw, gp.y + 24), kLine, 12);
                spaced(ImVec2(gp.x + 11, gp.y + 6), K(0.8f), "GRID", 10.5f, 1.4f);
                if (gh) ImGui::SetTooltip("the grid's settings: how far its edges pull the sound, how fast the sound follows, its rotation, how it is looked at");
                if (ImGui::BeginPopup("##gridsetp")) {
                    ImGui::TextDisabled("THE SOUND");
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderFloat("reach", &gMagenta.reach, 0.2f, 1.2f, "%.2f");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how far the edge of the grid pulls the sound away from the plain instrument.\nHigher = a bigger change for the same move (above about 0.8 the instrument can stop sounding like itself)");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderFloat("follow (s)", &gMagenta.followSec, 0.1f, 4.0f, "%.1f");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how long the sound takes to arrive where you moved the instrument");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    ImGui::Separator();
                    ImGui::TextDisabled("THE VIEW");
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderAngle("turn##view", &gGridViewTurn, -180.0f, 180.0f, "%.0f deg");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("walk round the grid: only the view turns, the sound stays where it is.\nRight-drag on the grid does the same");
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderFloat("tilt", &gMagenta.viewTilt, 0.0f, 1.5708f, "%.2f");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("from level with the grid to straight down on it");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderFloat("perspective", &gMagenta.viewDepth, 2.2f, 60.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("how near the eye is: low = strong perspective, high = flat");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    // straight-on views: no perspective, square to the screen
                    if (ImGui::SmallButton("From above")) { gGridViewTurn = 0; gMagenta.viewTilt = 1.5708f; gMagenta.viewDepth = 60.0f; gMagenta.save(); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("the grid flat and square: SOFT left, INTENSE right, VAST up, CLOSE down");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("From the front")) { gGridViewTurn = 0; gMagenta.viewTilt = 0.0f; gMagenta.viewDepth = 60.0f; gMagenta.save(); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("level with the grid: STILL down, MOVING up (shift-drag or scroll lifts the instrument)");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Angled")) { gGridViewTurn = -0.62f; gMagenta.viewTilt = 0.60f; gMagenta.viewDepth = 4.2f; gMagenta.save(); }
                    ImGui::Separator();
                    ImGui::TextDisabled("ROTATION");
                    ImGui::SetNextItemWidth(220);
                    ImGui::SliderAngle("turn", &s.rot, -180.0f, 180.0f, "%.0f deg");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("turn the instrument and its grid against the three directions of the sound:\nintensity becomes space, space becomes movement ...");
                    if (ImGui::IsItemDeactivatedAfterEdit()) gMagenta.save();
                    static const char* kAxN[3] = {"about the upright axis", "about the level axis", "about the diagonal"};
                    for (int i = 0; i < 3; i++) if (ImGui::RadioButton(kAxN[i], s.rotAxis == i)) { s.rotAxis = i; gMagenta.save(); }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Back to how it was")) { s.rot = 0; s.rotAxis = 0; gMagenta.reach = 0.6f; gMagenta.followSec = 0.5f; gMagenta.viewTilt = 0.60f; gMagenta.viewDepth = 4.2f; gGridViewTurn = -0.62f; gMagenta.save(); }
                    ImGui::EndPopup();
                }
            }
            for (int ax = 0; ax < 3; ax++)          // the six ends of the space: click one to take a step towards it
                for (int e = 0; e < 2; e++) {
                    float p[3] = {0, 0, 0}, v[3]; p[ax] = (e ? 1.0f : -1.0f) * 1.5f; view(p, v);
                    const ImVec2 c = scr(v);
                    ImGui::SetCursorScreenPos(ImVec2(c.x - 38, c.y - 13));
                    char id[16]; snprintf(id, sizeof id, "##end%d", ax * 2 + e);
                    if (v[0] * v[0] + v[1] * v[1] < 0.2f) continue;      // pointing at the eye: nothing to click
                    if (ImGui::InvisibleButton(id, ImVec2(76, 26)) && can) {
                        q[ax] = std::min(1.0f, std::max(-1.0f, q[ax] + (e ? 0.25f : -0.25f)));
                        W2L(q, s.pos); gMagenta.save();
                    }
                    if (ImGui::IsItemHovered()) { labHv = ax * 2 + e; if (can) ImGui::SetTooltip("click: a step towards %s", kEnd[ax][e]); }
                }
            ImGui::SetCursorScreenPos(ImVec2(sc.x - 1.5f * Rs, sc.y - 1.5f * Rs));
            ImGui::InvisibleButton("##cshape", ImVec2(3 * Rs, 3 * Rs));
            // Which grid you see and draw on: lying down (soft/intense by close/vast), or upright when you look from the front or the side (by still/moving). Flat on, it would only be a line.
            const bool upr = gMagenta.viewTilt < 0.35f;
            const int gU = upr && std::fabs(std::cos(gGridViewTurn)) < 0.707f ? 2 : 0, gW = upr ? 1 : 2, gN = 3 - gU - gW;
            auto gp = [&](float u, float w, float* o) { o[gU] = u; o[gW] = w; o[gN] = 0; };
            const bool gridHv = ImGui::IsItemHovered(), gridOn = ImGui::IsItemActive() && can, gridTip = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
            // right-drag: walk round the grid and over it. Only the view moves.
            if (gridHv && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.0f)) {
                gGridViewTurn += io.MouseDelta.x * 0.008f;
                if (gGridViewTurn > 3.14159f) gGridViewTurn -= 6.28318f; else if (gGridViewTurn < -3.14159f) gGridViewTurn += 6.28318f;
                gMagenta.viewTilt = std::min(1.5708f, std::max(0.0f, gMagenta.viewTilt + io.MouseDelta.y * 0.008f));
                gMagWheelSave = 0.6f;
            }
            {
                if (gridOn) {
                    if (io.KeyShift && io.KeyAlt) s.span[1] = std::min(1.0f, std::max(0.0f, s.span[1] - io.MouseDelta.y / (Rs * std::max(0.25f, cvb))));   // its range up and down
                    else if (io.KeyShift) s.pos[1] = std::min(1.0f, std::max(-1.0f, s.pos[1] - io.MouseDelta.y / (Rs * cvb)));   // shift: up and down
                    else {      // the point under the mouse on the grid (at the instrument's height), wherever the grid has been turned to
                        const float ev[3] = {0, 0, -Dp}, dv[3] = {(io.MousePos.x - sc.x) / Rs, -(io.MousePos.y - sc.y) / Rs, Dp};
                        float ew[3], dw[3], eo[3], dd[3];
                        for (int j = 0; j < 3; j++) { ew[j] = V[j] * ev[0] + V[3 + j] * ev[1] + V[6 + j] * ev[2]; dw[j] = V[j] * dv[0] + V[3 + j] * dv[1] + V[6 + j] * dv[2]; }
                        W2L(ew, eo); W2L(dw, dd);
                        if (std::fabs(dd[gN]) > 1e-4f) {
                            const float t = (s.pos[gN] - eo[gN]) / dd[gN];
                            const float hx = eo[gU] + t * dd[gU], hz = eo[gW] + t * dd[gW];
                            if (t > 0 && io.KeyAlt) { s.span[gU] = std::min(1.0f, std::fabs(hx - s.pos[gU])); s.span[gW] = std::min(1.0f, std::fabs(hz - s.pos[gW])); if (s.span[gU] < 0.04f) s.span[gU] = 0; if (s.span[gW] < 0.04f) s.span[gW] = 0; }   // option: draw its range from where it stands
                            else if (t > 0) { s.pos[gU] = std::min(1.0f, std::max(-1.0f, hx)); s.pos[gW] = std::min(1.0f, std::max(-1.0f, hz)); }
                        }
                    }
                }
                if (gridHv && can && io.MouseWheel != 0) { s.pos[1] = std::min(1.0f, std::max(-1.0f, s.pos[1] + io.MouseWheel * 0.04f)); gMagWheelSave = 0.6f; }
                if (gridHv && can && ImGui::IsMouseDoubleClicked(0)) s.pos[0] = s.pos[1] = s.pos[2] = 0;
                L2W(s.pos, q);
            }
            if (ImGui::IsItemDeactivated()) gMagenta.save();
            if (gMagWheelSave > 0 && (gMagWheelSave -= io.DeltaTime) <= 0) gMagenta.save();
            if (gridOn || (gridHv && io.MouseWheel != 0)) ImGui::SetTooltip("INTENSITY %+.2f  \xC2\xB7  SPACE %+.2f  \xC2\xB7  MOVEMENT %+.2f", q[0], q[2], q[1]);
            else if (gridTip) ImGui::SetTooltip(can ? "drag: move the instrument on the grid\noption-drag: draw its range (the box it travels in by itself)\nshift-drag or scroll: lift it  \xC2\xB7  double-click: centre\nright-drag: turn the view (GRID has From above / From the front)" : "a sound described in your own words plays as it comes: pick one from the list to shape it");
            // is this point of the space inside the solid? (the plane's dots are hidden there)
            auto inside = [&](const float* p) {
                const float d = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                if (d < 1e-4f) return true;
                const float u[3] = {p[0] / d, p[1] / d, p[2] / d}; float m[3];
                MagentaSrc::spin(s.rotAxis, -s.rot, u, m);
                return d < radius(m);
            };
            // the space: a dotted plane through the middle, the plain instrument's circle on it, the three directions
            struct Dot { ImVec2 p; float a, r; bool front; };
            static std::vector<Dot> dots; dots.clear();
            auto dot = [&](const float* p, float al, float r) {
                if (inside(p)) return;
                float v[3]; view(p, v);
                dots.push_back({scr(v), al, r * Dp / (Dp + v[2]), v[2] < 0});
            };
            auto dotL = [&](const float* p, float al, float r) { float w3[3]; L2W(p, w3); dot(w3, al, r); };     // a point of the grid (it turns with ROTATION)
            // the grid: the square you can move in (-1 .. 1 each way), a line every quarter, brighter at the edge and the middle
            for (int ix = -16; ix <= 16; ix++)
                for (int iz = -16; iz <= 16; iz++) {
                    const bool lx = ix % 4 == 0, lz = iz % 4 == 0;
                    if (!lx && !lz) continue;
                    const bool edge = (lx && std::abs(ix) == 16) || (lz && std::abs(iz) == 16), mid = (lx && ix == 0) || (lz && iz == 0), node = lx && lz;
                    float p[3]; gp(ix / 16.0f, iz / 16.0f, p);
                    dotL(p, edge ? 0.9f : mid ? 0.75f : node ? 0.7f : 0.42f, edge || node ? 1.7f : 1.3f);
                }
            for (int ax = 0; ax < 3; ax++)
                for (int i = -13; i <= 13; i++) { if (!i || (ax != gN && std::abs(i) <= 10)) continue; float p[3] = {0, 0, 0}; p[ax] = i * 0.1f; dot(p, 0.6f * (1.0f - std::fabs(i) / 22.0f), 1.3f); }
            if (can) {     // the two grid lines through the instrument (where it stands), and rings that leave it while it sounds
                for (int i = -32; i <= 32; i++) {
                    const float t = i / 32.0f;
                    float px[3], pz[3]; gp(t, s.pos[gW], px); gp(s.pos[gU], t, pz);
                    dotL(px, gridOn ? 1.0f : 0.85f, 1.6f);
                    dotL(pz, gridOn ? 1.0f : 0.85f, 1.6f);
                }
                // its range: the box it travels in by itself, and where it is in it right now
                if (s.span[gU] > 0.004f || s.span[gW] > 0.004f) {
                    const float x0 = std::max(-1.0f, s.pos[gU] - s.span[gU]), x1 = std::min(1.0f, s.pos[gU] + s.span[gU]), z0 = std::max(-1.0f, s.pos[gW] - s.span[gW]), z1 = std::min(1.0f, s.pos[gW] + s.span[gW]);
                    for (int i = 0; i <= 28; i++) {
                        const float t = i / 28.0f;
                        float e0[3], e1[3], e2[3], e3[3]; gp(x0 + (x1 - x0) * t, z0, e0); gp(x0 + (x1 - x0) * t, z1, e1); gp(x0, z0 + (z1 - z0) * t, e2); gp(x1, z0 + (z1 - z0) * t, e3);
                        dotL(e0, 1.0f, 2.0f); dotL(e1, 1.0f, 2.0f); dotL(e2, 1.0f, 2.0f); dotL(e3, 1.0f, 2.0f);
                    }
                    float at[3]; gMagenta.roamed(ks, at);
                    for (int i = 0; i < 14; i++) { const float an = i / 14.0f * 6.2831853f; float pp[3]; gp(at[gU] + 0.05f * std::cos(an), at[gW] + 0.05f * std::sin(an), pp); dotL(pp, 1.0f, 1.5f); }
                }
                const float live = playing ? clamp01(s.w * gMagenta.playGain(ks)) * clamp01(0.25f + 3.0f * gMagenta.peak.load()) : 0.0f;
                if (live > 0.01f)
                    for (int k = 0; k < 3; k++) {
                        const float ph = std::fmod((float)ImGui::GetTime() * 0.3f + k / 3.0f, 1.0f), rr = 0.08f + ph * 0.8f;
                        for (int i = 0; i < 40; i++) { const float an = i / 40.0f * 6.2831853f; float p[3]; gp(s.pos[gU] + rr * std::cos(an), s.pos[gW] + rr * std::sin(an), p);
                            if (std::fabs(p[gU]) <= 1 && std::fabs(p[gW]) <= 1) dotL(p, (1.0f - ph) * live, 1.3f); }
                    }
            }
            for (const Dot& d : dots) if (!d.front) dl->AddCircleFilled(d.p, d.r, IM_COL32(255, 255, 255, (int)(d.a * 255)), 6);
            // the solid: a mesh over the sphere, far faces first, lit from the upper left
            {
                const int NT = 28, NP = 44;
                struct Vx { float v[3]; ImVec2 p; float r; };
                struct Face { float z; int i0, i1, i2, i3; };
                static std::vector<Vx> vx; static std::vector<Face> fc;
                vx.resize((size_t)(NT + 1) * NP); fc.clear();
                for (int it = 0; it <= NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const float th = it / (float)NT * 3.1415927f, ph = ip / (float)NP * 6.2831853f;
                        const float m[3] = {std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph)};
                        float w3[3]; const float r = radius(m);
                        MagentaSrc::spin(s.rotAxis, s.rot, m, w3);
                        for (float& q : w3) q *= r;
                        Vx& o = vx[(size_t)it * NP + ip];
                        view(w3, o.v); o.p = scr(o.v); o.r = r;
                    }
                for (int it = 0; it < NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const int i0 = it * NP + ip, i1 = it * NP + (ip + 1) % NP, i2 = (it + 1) * NP + (ip + 1) % NP, i3 = (it + 1) * NP + ip;
                        fc.push_back({(vx[i0].v[2] + vx[i1].v[2] + vx[i2].v[2] + vx[i3].v[2]) * 0.25f, i0, i1, i2, i3});
                    }
                std::sort(fc.begin(), fc.end(), [](const Face& x, const Face& y2) { return x.z > y2.z; });
                // a colour at every corner (from the surface's own slope there), so the form reads as one smooth solid
                static std::vector<ImU32> col; col.resize(vx.size());
                const float Lx = -0.42f, Ly = 0.68f, Lz = -0.60f;
                for (int it = 0; it <= NT; it++)
                    for (int ip = 0; ip < NP; ip++) {
                        const Vx& o = vx[(size_t)it * NP + ip];
                        const Vx& u0 = vx[(size_t)std::max(0, it - 1) * NP + ip], &u1 = vx[(size_t)std::min(NT, it + 1) * NP + ip];
                        const Vx& w0 = vx[(size_t)it * NP + (ip + NP - 1) % NP], &w1 = vx[(size_t)it * NP + (ip + 1) % NP];
                        const float e1[3] = {u1.v[0] - u0.v[0], u1.v[1] - u0.v[1], u1.v[2] - u0.v[2]}, e2[3] = {w1.v[0] - w0.v[0], w1.v[1] - w0.v[1], w1.v[2] - w0.v[2]};
                        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                        float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                        if (nl < 1e-7f) { n[0] = o.v[0]; n[1] = o.v[1]; n[2] = o.v[2]; nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; }   // at a pole: straight out
                        const float sgn = (n[0] * o.v[0] + n[1] * o.v[1] + n[2] * o.v[2]) < 0 ? -1.0f / nl : 1.0f / nl;      // pointing out of the solid
                        for (float& q : n) q *= sgn;
                        const float diff = std::max(0.0f, n[0] * Lx + n[1] * Ly + n[2] * Lz), rim = std::pow(1.0f - std::min(1.0f, std::fabs(n[2])), 3.0f);
                        const float sh2 = (0.14f + 0.86f * diff) * (0.58f + 0.42f * std::min(1.0f, o.r)), hl = std::pow(diff, 16.0f) * 0.5f + rim * 0.28f;
                        col[(size_t)it * NP + ip] = shadeCol(ks, sh2, hl, can ? 255 : 150);
                    }
                const ImVec2 uv = dl->_Data->TexUvWhitePixel;
                for (const Face& f : fc) {
                    dl->PrimReserve(6, 4);
                    const ImDrawIdx i0 = (ImDrawIdx)dl->_VtxCurrentIdx;
                    dl->PrimWriteIdx(i0); dl->PrimWriteIdx((ImDrawIdx)(i0 + 1)); dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
                    dl->PrimWriteIdx(i0); dl->PrimWriteIdx((ImDrawIdx)(i0 + 2)); dl->PrimWriteIdx((ImDrawIdx)(i0 + 3));
                    dl->PrimWriteVtx(vx[f.i0].p, uv, col[f.i0]); dl->PrimWriteVtx(vx[f.i1].p, uv, col[f.i1]);
                    dl->PrimWriteVtx(vx[f.i2].p, uv, col[f.i2]); dl->PrimWriteVtx(vx[f.i3].p, uv, col[f.i3]);
                }
            }
            if (can && (s.span[gU] > 0.004f || s.span[gW] > 0.004f)) {      // its range over everything, in its own colour: the solid must not hide what you drew
                const float x0 = std::max(-1.0f, s.pos[gU] - s.span[gU]), x1 = std::min(1.0f, s.pos[gU] + s.span[gU]), z0 = std::max(-1.0f, s.pos[gW] - s.span[gW]), z1 = std::min(1.0f, s.pos[gW] + s.span[gW]);
                float cn[4][3]; gp(x0, z0, cn[0]); gp(x1, z0, cn[1]); gp(x1, z1, cn[2]); gp(x0, z1, cn[3]); for (auto& e : cn) e[gN] = s.pos[gN]; ImVec2 pc[4];
                for (int i = 0; i < 4; i++) { float w3[3], v[3]; L2W(cn[i], w3); view(w3, v); pc[i] = scr(v); }
                dl->AddConvexPolyFilled(pc, 4, layerCol(ks, 45)); dl->AddPolyline(pc, 4, K(0.95f), ImDrawFlags_Closed, 1.5f);
                float at[3], w3[3], v[3]; gMagenta.roamed(ks, at); L2W(at, w3); view(w3, v); dl->AddCircleFilled(scr(v), 5.0f, K(1), 20);
            }
            for (const Dot& d : dots) if (d.front) dl->AddCircleFilled(d.p, d.r, IM_COL32(255, 255, 255, (int)(d.a * 255)), 6);
            if (gMagenta.feel) {     // where the body lies on the form: five points, head to feet, each as bright as that zone is felt
                ImVec2 prev;
                for (int z = 0; z < NZONES; z++) {
                    float m[3], w3[3], v[3]; feelDir(z, m);
                    const float r = radius(m) + 0.03f;
                    MagentaSrc::spin(s.rotAxis, s.rot, m, w3);
                    for (float& q2 : w3) q2 *= r;
                    view(w3, v);
                    const ImVec2 pz = scr(v); const float g = clamp01(gFeelGain[z]);
                    if (z) dl->AddLine(prev, pz, IM_COL32(255, 255, 255, 70), 1.0f);
                    prev = pz;
                }
                for (int z = 0; z < NZONES; z++) {
                    float m[3], w3[3], v[3]; feelDir(z, m);
                    const float r = radius(m) + 0.03f;
                    MagentaSrc::spin(s.rotAxis, s.rot, m, w3);
                    for (float& q2 : w3) q2 *= r;
                    view(w3, v);
                    const ImVec2 pz = scr(v); const float g = clamp01(gFeelGain[z]);
                    dl->AddCircleFilled(pz, 3.0f + 5.0f * g, IM_COL32(255, 255, 255, (int)(60 + 195 * g)), 16);
                    dl->AddCircle(pz, 3.0f + 5.0f * g, IM_COL32(10, 10, 12, 255), 16, 1.2f);
                    text(ImVec2(pz.x + 12, pz.y - 7), K(0.45f + 0.5f * g), kZoneNames[z], 10.5f);
                }
            }
            for (int ax = 0; ax < 3; ax++)
                for (int e = 0; e < 2; e++) {
                    float p[3] = {0, 0, 0}, v[3]; p[ax] = (e ? 1.0f : -1.0f) * 1.5f; view(p, v);
                    if (v[0] * v[0] + v[1] * v[1] < 0.2f) continue;      // this direction points at the eye (a straight-on view): its name would sit on the instrument
                    spacedC(scr(v), K(labHv == ax * 2 + e ? 1.0f : e ? 0.62f : 0.4f), kEnd[ax][e], 11.0f, 1.4f);
                }
            if (can) {     // the handle: the instrument's point, its foot on the grid, and (fainter) where the journey has it right now
                const float footL[3] = {s.pos[0], 0, s.pos[2]}; float foot[3], vq[3], vf[3]; L2W(footL, foot); view(q, vq); view(foot, vf);
                const ImVec2 pq = scr(vq), pf = scr(vf);
                dl->AddEllipse(pf, ImVec2(9, 4.5f), K(0.8f), 0, 20, 1.4f);
                for (int i = 1; i < 8; i++) dl->AddCircleFilled(ImVec2(pf.x + (pq.x - pf.x) * i / 8.0f, pf.y + (pq.y - pf.y) * i / 8.0f), 1.2f, K(0.7f), 6);
                float pl[3], vp[3]; gMagenta.placed(ks, pl); view(pl, vp);
                const ImVec2 pp = scr(vp);
                if ((pp.x - pq.x) * (pp.x - pq.x) + (pp.y - pq.y) * (pp.y - pq.y) > 36.0f) { dl->AddLine(pq, pp, K(0.3f), 1.0f); dl->AddCircle(pp, 4.5f, K(0.6f), 16, 1.3f); }
                dl->AddCircleFilled(pq, gridOn ? 9.0f : 7.0f, IM_COL32(0, 0, 0, 140), 20);
                dl->AddCircleFilled(pq, gridOn ? 7.5f : 5.5f, K(1.0f), 20);
            }
            }       // the sum, on its grid
        }
        if (gBuildOpen) {   // the builder: what it is made of (two sounds melted together), when it sounds, and keeping it
            const float fy = b.y - footH, lx = a.x + 44, cx0 = lx + 96, cx1 = b.x - 44;
            dl->AddLine(ImVec2(a.x + 28, fy), ImVec2(b.x - 28, fy), kLine, 1.0f);
            const bool rec = !s.preset.empty();
            // row 1: MADE OF  [first sound]  ---- mix ----  [second sound]
            const float y1 = fy + 34, ph = 34, pw = std::min(190.0f, (cx1 - cx0 - 140.0f) / 2);
            spaced(ImVec2(lx, y1 - 6), K(0.5f), "MADE OF", 11.5f, 2.0f);
            auto pill = [&](const char* id, float x, const std::string& label, bool dimmed) {
                const ImVec2 p(x, y1 - ph / 2);
                ImGui::SetCursorScreenPos(p);
                const bool clicked = ImGui::InvisibleButton(id, ImVec2(pw, ph));
                const bool hv = ImGui::IsItemHovered();
                dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph), IM_COL32(255, 255, 255, hv ? 30 : 16), ph / 2);
                dl->AddRect(p, ImVec2(p.x + pw, p.y + ph), kLine, ph / 2);
                dl->PushClipRect(ImVec2(p.x + 14, p.y), ImVec2(p.x + pw - 12, p.y + ph), true);
                text(ImVec2(p.x + 16, p.y + (ph - 13.0f) / 2), K(dimmed ? 0.5f : 0.95f), label.c_str(), 13.0f);
                dl->PopClipRect();
                return clicked;
            };
            if (pill("##mka", cx0, rec ? std::string("RECORDING") : headOf(s.text), false) && !rec) ImGui::OpenPopup("##mkap");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(rec ? "a recording" : "%s\nclick to change the first sound", s.text);
            if (ImGui::BeginPopup("##mkap")) {
                ImGui::TextDisabled("DESCRIBE IT (it changes while the music plays)");
                static char lp[160] = "";
                ImGui::SetNextItemWidth(300);
                if (ImGui::InputTextWithHint("##liveprompt", "your own words, then Enter", lp, sizeof lp, ImGuiInputTextFlags_EnterReturnsTrue) && lp[0]) {
                    snprintf(s.text, sizeof s.text, "%s", lp); s.text2[0] = 0; lp[0] = 0;
                    gMagenta.commitPrompts(); gMagenta.save(); ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                ImGui::TextDisabled("THE FIRST SOUND");
                if (const char* t = pickSound(s.text)) { snprintf(s.text, sizeof s.text, "%s", t); if (isDrums(t)) gMagenta.drums = true; gMagenta.commitPrompts(); gMagenta.save(); }
                ImGui::EndPopup();
            }
            const bool two = s.text2[0] != 0;
            if (pill("##mkb", cx1 - pw, two ? headOf(s.text2) : std::string("+ A SECOND SOUND"), !two) && can) ImGui::OpenPopup("##mkbp");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(!can ? "a sound described in your own words cannot be melted with another: pick one from the list first" : two ? "%s\nclick to change the second sound" : "melt a second sound into it: that is a new instrument", s.text2);
            if (ImGui::BeginPopup("##mkbp")) {
                ImGui::TextDisabled("THE SECOND SOUND");
                if (const char* t = pickSound(s.text2)) { snprintf(s.text2, sizeof s.text2, "%s", t); if (!two) s.mix = 0.5f; if (isDrums(t)) gMagenta.drums = true; gMagenta.commitPrompts(); gMagenta.save(); }
                if (two) { ImGui::Separator(); if (ImGui::MenuItem("None: one sound only")) { s.text2[0] = 0; gMagenta.commitPrompts(); gMagenta.save(); } }
                ImGui::EndPopup();
            }
            {
                float mx = two ? s.mix : 0.0f;
                const float sx = cx0 + pw + 22, sw = cx1 - pw - 22 - sx;
                if (slider("##mkmix", ImVec2(sx, y1), sw, &mx, !two) && two) { s.mix = mx; gMagenta.rebase(ks); }
                if (ImGui::IsItemDeactivated()) gMagenta.save();
                if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip(two ? "how much of each: left is all the first sound, right is all the second" : "add a second sound to blend the two");
            }
            // row 2: SOUNDS  [always | on touch | in waves]   [name]  [keep]
            const float y2 = fy + 86;
            spaced(ImVec2(lx, y2 - 6), K(0.5f), "SOUNDS", 11.5f, 2.0f);
            static const char* kWhen[MagentaSrc::kPlay] = {"ALWAYS", "ON TOUCH", "IN WAVES"};
            static const char* kWhenTip[MagentaSrc::kPlay] = {"it plays all the way through the piece", "it only comes in while you hold a pad of the bed or a key, and fades when you let go:\nan instrument to play by hand over the piece", "it comes and goes by itself in slow waves, about half a minute each"};
            const float segW = 86, segX = cx0;
            dl->AddRectFilled(ImVec2(segX, y2 - ph / 2), ImVec2(segX + 3 * segW, y2 + ph / 2), K(0.045f), ph / 2);
            for (int i = 0; i < MagentaSrc::kPlay; i++) {
                const ImVec2 p(segX + i * segW, y2 - ph / 2);
                ImGui::SetCursorScreenPos(p);
                char id[16]; snprintf(id, sizeof id, "##mkw%d", i);
                if (ImGui::InvisibleButton(id, ImVec2(segW, ph))) { s.play = i; gMagenta.save(); }
                const bool on = s.play == i;
                if (on) artChoice(dl, p, ImVec2(p.x + segW, p.y + ph), true, false, ph / 2);
                spacedC(ImVec2(p.x + segW / 2, p.y + ph / 2), artInk(on, ImGui::IsItemHovered()), kWhen[i], 11.5f, 1.2f);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kWhenTip[i]);
            }
            const float kw = 74, nx = segX + 3 * segW + 18, nw = cx1 - kw - 10 - nx;
            static char nb[28]; static int nbOf = -1; static std::string nbWas;
            if (nbOf != ks || nbWas != s.name) { nbOf = ks; nbWas = s.name; snprintf(nb, sizeof nb, "%s", s.name); }
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 9));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 17.0f);
            ImGui::SetCursorScreenPos(ImVec2(nx, y2 - ph / 2));
            ImGui::SetNextItemWidth(nw);
            ImGui::InputTextWithHint("##mkname", "name it", nb, sizeof nb);
            if (ImGui::IsItemDeactivatedAfterEdit()) { for (char* c = nb; *c; c++) if (*c == '|') *c = ' '; snprintf(s.name, sizeof s.name, "%s", nb); nbWas = s.name; gMagenta.save(); }
            ImGui::PopStyleVar(2);
            static double keptT = -10; static int keptK = -1;
            const bool kept = keptK == ks && glfwGetTime() - keptT < 1.6;
            const ImVec2 kp(cx1 - kw, y2 - ph / 2);
            ImGui::SetCursorScreenPos(kp);
            if (ImGui::InvisibleButton("##mkkeep", ImVec2(kw, ph)) && can && !rec) {
                // kept under its name (or, without one, under what it is made of) in "My instruments"
                MyInstr mi; mi.name = nb[0] ? nb : titleOf(s);
                if (mi.name.size() > 27) mi.name.resize(27);
                snprintf(s.name, sizeof s.name, "%s", mi.name.c_str());
                mi.a = s.text; mi.b = s.text2; mi.mix = s.mix; mi.artic = s.artic; mi.play = s.play; for (int q = 0; q < 3; q++) mi.pos[q] = s.pos[q];
                bool hit = false;
                for (MyInstr& o : gMyInstr) if (o.name == mi.name) { o = mi; hit = true; }
                if (!hit) gMyInstr.push_back(mi);
                saveMyInstr(); gMagenta.save(); keptT = glfwGetTime(); keptK = ks;
            }
            const bool kh = ImGui::IsItemHovered();
            dl->AddRectFilled(kp, ImVec2(kp.x + kw, kp.y + ph), kept ? P(255) : K(can && !rec ? (kh ? 0.86f : 1.0f) : 0.25f), ph / 2);
            spacedC(ImVec2(kp.x + kw / 2, y2), kWhite, kept ? "KEPT" : "KEEP", 12.0f, 1.8f);
            if (kh) ImGui::SetTooltip("keep this instrument: it joins \"My instruments\" in the + menu, with its sounds, its mix, how it is played and its shape");
        }
    }

    // ── right: the output, and the five sections of the body ──
    {
        const float x = W_ - M - RW;
        // one container: the output on top, a hairline, then the layers / sounds / live pages
        const ImVec2 a(x, top), b(x + RW, top + 148);
        static float liveEnd = 0;                         // where the LIVE page's last row ended: its card is as tall as it needs
        {
            const float c0y = b.y - 10, rowsH0 = std::min(5 * 76.0f, bottom - c0y - 78);
            card(a, ImVec2(x + RW, std::max(bottom, gCreateRight == 2 ? liveEnd + 20 : 0.0f)));
            dl->AddLine(ImVec2(a.x + 28, b.y - 9), ImVec2(b.x - 28, b.y - 9), kLine, 1.0f);
        }
        spaced(ImVec2(a.x + 28, a.y + 34), K(0.95f), "OUTPUT", 14.0f, 3.2f);
        {
            const ImVec2 p(a.x + 28, a.y + 72); const float g = 8, w = RW - 56, h = 34, cw = (w - 2 * g) / 3;
            static const char* nmO[3] = {"MONO", "STEREO", "SPATIAL"};
            const int modeOf[3] = {2, gCircleBed ? 3 : 1, 4};
            const int em = gEngine.params.engineMode.load();
            for (int i = 0; i < 3; i++) {
                const ImVec2 q(std::round(p.x + i * (cw + g)), p.y);
                ImGui::SetCursorScreenPos(q);
                char id[16]; snprintf(id, sizeof id, "##co%d", i);
                if (ImGui::InvisibleButton(id, ImVec2(cw, h))) gEngine.params.engineMode.store(modeOf[i]);
                const bool on = em == modeOf[i];
                artChoice(dl, q, ImVec2(std::round(q.x + cw), q.y + h), on, ImGui::IsItemHovered(), 10);
                spacedC(ImVec2(q.x + cw / 2, q.y + h / 2), artInk(on, ImGui::IsItemHovered()), nmO[i], 13.0f, 1.8f);
            }
        }
        const ImVec2 c0(x, b.y - 10);
        const float rowsH = std::min(5 * 76.0f, bottom - c0.y - 78);
        const ImVec2 c1(x + RW, c0.y + 66 + rowsH + 12);
        int& rightPage = gCreateRight;                    // 0 the five layers of the body, 1 the sounds to play by hand, 2 playing along
        {
            static const char* pg[3] = {"BED", "SOUNDS", "LIVE"};
            float hx = c0.x + 28;
            for (int i = 0; i < 3; i++) {
                const float tw = spacedW(pg[i], 14.0f, 2.4f);
                ImGui::SetCursorScreenPos(ImVec2(hx - 6, c0.y + 20));
                char id[16]; snprintf(id, sizeof id, "##crp%d", i);
                if (ImGui::InvisibleButton(id, ImVec2(tw + 12, 34))) rightPage = i;
                const bool on = rightPage == i;
                spaced(ImVec2(hx, c0.y + 30), K(on ? 0.95f : ImGui::IsItemHovered() ? 0.7f : 0.38f), pg[i], 14.0f, 2.4f);
                if (on) dl->AddLine(ImVec2(hx, c0.y + 52), ImVec2(hx + tw, c0.y + 52), K(0.85f), 1.5f);
                hx += tw + 20;
            }
        }
        if (rightPage == 2) {
            // playing along: the mic, a phrase for the model, loops of what it played, the cue pair
            const float lx = c0.x + 28, lw = RW - 56;
            float ly = c0.y + 70;
            const bool micLive = gMicOn && gIn.running();
            auto pill = [&](const char* id, ImVec2 p, float w, const char* label, bool on, bool en, const char* tip) {
                ImGui::SetCursorScreenPos(p);
                const bool c = ImGui::InvisibleButton(id, ImVec2(w, 28)) && en;
                const bool hv = ImGui::IsItemHovered();
                artChoice(dl, p, ImVec2(p.x + w, p.y + 28), on, hv && en, 14);
                spacedC(ImVec2(p.x + w / 2, p.y + 14), on ? artInk(true) : K(en ? 0.85f : 0.32f), label, 10.5f, 1.4f);
                if (hv && tip) ImGui::SetTooltip("%s", tip);
                return c;
            };
            auto head = [&](const char* t, const char* right, float al = 0.55f) {
                spaced(ImVec2(lx, ly), K(0.5f), t, 11.5f, 2.0f);
                if (right && right[0]) { dl->PushClipRect(ImVec2(lx + spacedW(t, 11.5f, 2.0f) + 12, ly - 4), ImVec2(lx + lw, ly + 16), true); text(ImVec2(lx + lw - std::min(lw - 70, textW(right, 12.0f)), ly - 1), K(al), right, 12.0f); dl->PopClipRect(); }
                ly += 20;
            };
            // ── MIC ──
            {
                char nt[64] = "";
                static const char* kNn[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
                if (micLive && gFollowHz > 0) {
                    const float mf = 69.0f + 12.0f * std::log2(gFollowHz / 440.0f); const int mn = (int)std::lround(mf);
                    snprintf(nt, sizeof nt, "%s%d  %+.0f cents", kNn[((mn % 12) + 12) % 12], mn / 12 - 1, (mf - mn) * 100.0f);
                } else if (gMicOn && !micLive) snprintf(nt, sizeof nt, "%s", micAuthStatus() == 1 ? "blocked by macOS" : gIn.lastError.empty() ? "starting" : gIn.lastError.c_str());
                else if (micLive) snprintf(nt, sizeof nt, "no single note");
                head("MIC", nt, gFollowNote >= 0 ? 0.95f : 0.55f);
                float px = lx;
                if (pill("##lvon", ImVec2(px, ly), 50, micLive ? "ON" : "OFF", gMicOn, true, gMicOn ? (micLive ? gInDevName.c_str() : "the mic is not running") : "turn the mic on: a voice or an instrument joins the model's music\n(the mic itself is picked on the Audio page: right-click its mic button)")) setMic(!gMicOn);
                px += 56;
                bool hear = gOut.inToSpeakers.load();
                if (pill("##lvhear", ImVec2(px, ly), 58, "HEAR", gMicOn && hear, gMicOn, "the mic comes out of the speakers with the music.\nOff: it is only listened to (for live guidance) and felt.\nWith speakers in the same room as the mic this can feed back: turn it off, or use headphones.")) gOut.inToSpeakers.store(!hear);
                px += 64;
                bool feel = gJam.micFeel.load();
                if (pill("##lvfeel", ImVec2(px, ly), 54, "FEEL", gMicOn && feel, gMicOn, "the mic is felt on the bed together with the model's music")) { gJam.micFeel.store(!feel); saveLive(); }
                px += 60;
                if (pill("##lvfol", ImVec2(px, ly), 74, "FOLLOW", gFollow, true, gMagenta.mrt3() ? "Guide MRT3 with the live microphone before effects. Off feeds silence. Use headphones to keep the speakers out of the mic." : "the note you play or sing is held for the model, on top of the KEY, so it plays around you.\nOne note at a time: a chord is not read.\nMeasured: right 99% of the time when you are 12 dB louder than the room's music in the mic,\nabout 86% at 6 dB, not usable when the music is as loud as you. Play close to the mic.")) { gFollow = !gFollow; if (gFollow && !gMicOn) setMic(true, !gMagenta.mrt3()); saveLive(); }
                if (micLive) {      // its level, under the row
                    const float pk = std::min(1.0f, gJam.micPeak.load() * 1.4f);
                    dl->AddRectFilled(ImVec2(lx, ly + 33), ImVec2(lx + lw, ly + 35), K(0.06f), 1);
                    dl->AddRectFilled(ImVec2(lx, ly + 33), ImVec2(lx + lw * pk, ly + 35), gFollowNote >= 0 ? P(255) : K(0.6f), 1);
                }
                ly += 40;
                if (gMagenta.mrt3() && gMagenta.mrt3Native()) ly -= 22;      // its state is said beside PLAYS, below
                else if (gMagenta.mrt3()) {
                    text(ImVec2(lx, ly), K(0.65f), !gFollow ? "MRT3  /  mic guide off" :
                        !micLive ? "MRT3  /  waiting for mic" : gMagenta.guide.load() && playing ?
                        "MRT3  /  following live audio" : "MRT3  /  press Play to follow", 12.0f);
                    if (!gMagenta.mrt3Native()) text(ImVec2(lx + lw - textW("Python worker", 12.0f), ly), K(0.4f), "Python worker", 12.0f);
                } else {
                    char fl[96]; snprintf(fl, sizeof fl, "listening for: %s  \xC2\xB7  holds %.1f s", gFollowLow ? "an instrument (over 200 Hz)" : "a voice (over 60 Hz)", gFollowHold);
                    ImGui::SetCursorScreenPos(ImVec2(lx, ly - 2));
                    if (ImGui::InvisibleButton("##lvlow", ImVec2(lw, 18))) { gFollowLow = !gFollowLow; saveLive(); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("click: a voice (everything over 60 Hz) or an instrument (over 200 Hz: harmonica, flute, whistle).\nThe higher cut keeps the room's bass out of it.\nscroll: how long a note stays held after you stop (so the model has time to hear it)");
                    if (ImGui::IsItemHovered() && io.MouseWheel != 0) { gFollowHold = std::min(4.0f, std::max(0.1f, gFollowHold + io.MouseWheel * 0.1f)); saveLive(); }
                    text(ImVec2(lx, ly), K(ImGui::IsItemHovered() ? 0.8f : 0.4f), fl, 12.0f);
                }
                ly += 28;
            }
            // ── MRT3 on Google's own engine: what it plays, whose style, and when its sound lands ──
            if (gMagenta.mrt3() && gMagenta.mrt3Native()) {
                // bass 1 · drums 2 · other 4, and the role each set of them is
                static const int kRoleOf[8] = {6, 0, 1, 3, 2, 4, 5, 6}, kMaskOf[7] = {1, 2, 4, 3, 5, 6, 7};
                const bool jam = gMrt3Role == -3;
                const int shown = jam ? gJamRole : gMrt3Role;
                const int mask = shown >= 0 ? kMaskOf[shown] : shown == -1 ? 0 : (gMagenta.drums ? 7 : 5);
                char st[64];
                if (jam && gJamYou) { static const char* kYou[8] = {"", "bass", "drums", "bass + drums", "the rest", "bass + the rest", "drums + the rest", "everything"}; snprintf(st, sizeof st, "you: %s", kYou[gJamYou]); }
                else snprintf(st, sizeof st, "%s", !gFollow ? "mic guide off" : !micLive ? "waiting for mic" : gMagenta.guide.load() && playing ? (jam ? "listening for your part" : "following live audio") : "press Play to follow");
                head("PLAYS", st);
                const float pw = (lw - 18) / 4;
                float px = lx;
                if (pill("##m3auto", ImVec2(px, ly), pw, "JAM", jam, true, "AVA listens to which part you play (bass, drums, or the rest) and the model plays the others,\nso on the bed you and it are felt in different zones. It turns FOLLOW and FEEL on.\nclick again: it plays what Create's drums switch says, whatever you play")) {
                    gMrt3Role = jam ? -2 : -3;
                    if (gMrt3Role == -3) { gJamYou = 0; gJamRole = -2; gJam.micFeel.store(true); if (!gFollow) { gFollow = true; if (!gMicOn) setMic(true, false); } }
                    pushMrt3Live(); saveLive();
                }
                static const char* kPart[3] = {"DRUMS", "BASS", "OTHER"}; static const int kBit[3] = {2, 1, 4};
                for (int i = 0; i < 3; i++) {
                    px += pw + 6;
                    ImGui::PushID(i);
                    if (pill("##m3part", ImVec2(px, ly), pw, kPart[i], (mask & kBit[i]) != 0, true, "which parts it plays along with you: drums, bass, and everything else")) {
                        const int m2 = (mask ? mask : 7) ^ kBit[i];      // by hand: the jam stops choosing
                        if (m2) { gMrt3Role = kRoleOf[m2]; pushMrt3Live(); saveLive(); }      // at least one part stays
                    }
                    ImGui::PopID();
                }
                ly += 36;
                // style and offset side by side, so the loops and the headphones keep their place
                const float hw = (lw - 20) / 2, rx = lx + hw + 20;
                char mv[40]; if (gMrt3Mirror < 0.005f) snprintf(mv, sizeof mv, "instruments"); else snprintf(mv, sizeof mv, "%.0f%% heard", 100 * gMrt3Mirror);
                char ov[24]; snprintf(ov, sizeof ov, "%.0f ms", gMrt3Offset);
                spaced(ImVec2(lx, ly), K(0.5f), "STYLE", 11.5f, 2.0f);
                text(ImVec2(lx + hw - textW(mv, 12.0f), ly - 1), K(0.55f), mv, 12.0f);
                spaced(ImVec2(rx, ly), K(0.5f), "OFFSET", 11.5f, 2.0f);
                text(ImVec2(rx + hw - textW(ov, 12.0f), ly - 1), K(0.55f), ov, 12.0f);
                ly += 20;
                if (slider("##m3mir", ImVec2(lx + 4, ly + 6), hw - 8, &gMrt3Mirror)) gMagenta.mrt3Param(1, gMrt3Mirror);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("left: it plays in the style of Create's instruments and journey.\nright: it takes its style from what the mic hears (it needs FOLLOW, and a few seconds of sound)");
                if (ImGui::IsItemDeactivated()) saveLive();
                float o01 = gMrt3Offset / 200.0f;
                if (slider("##m3off", ImVec2(rx + 4, ly + 6), hw - 8, &o01)) { gMrt3Offset = std::round(o01 * 100.0f) * 2.0f; gMagenta.mrt3Param(2, gMrt3Offset); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("how early its sound is let out, so it lands in time with you.\nIt sounds late: raise it. It sounds early (it guesses instead of following): lower it.\nGoogle's app calibrates this to about 60 ms on the Mac's own mic and speakers.");
                if (ImGui::IsItemDeactivated()) saveLive();
                ly += 28;
            }
            // ── SUPPORT: how much it leads, how much it makes room for the people playing ──
            {
                JamSupport& u = gJam.sup;
                const bool out = u.layOut.load(), hears = gMicOn && u.micLive.load() && playing;
                const float y = hears ? u.you.load() : 0.0f, gd = u.gainDb.load();
                char st[64];
                if (out) snprintf(st, sizeof st, "sitting out");
                else if (!gMicOn) snprintf(st, sizeof st, "mic off: calmer, but deaf");
                else if (!hears) snprintf(st, sizeof st, "listens once it plays");
                else if (y > 0.5f) snprintf(st, sizeof st, "you play: it is %.0f dB back", -gd);
                else if (gd > 0.5f) snprintf(st, sizeof st, "answering you");
                else snprintf(st, sizeof st, "waiting for you");
                head("SUPPORT", st, y > 0.5f || out ? 0.95f : 0.55f);
                float v = u.amount.load();
                const float bw = 78, dw = 30, sw = lw - bw - dw - 26;
                if (slider("##supamt", ImVec2(lx + 8, ly + 8), sw - 8, &v)) u.amount.store(v);
                if (ImGui::IsItemDeactivated()) saveLive();
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("left: the model leads. right: it supports (%.0f%%).\nWhile you play into the mic it comes down, leaves a gap where your instrument sits,\nplays less and wanders less. When you rest it comes back and answers.", v * 100);
                text(ImVec2(lx, ly + 20), K(v < 0.34f ? 0.95f : 0.4f), "leads", 12.0f);
                text(ImVec2(lx + sw - textW("supports", 12.0f), ly + 20), K(v > 0.66f ? 0.95f : 0.4f), "supports", 12.0f);
                if (pill("##supout", ImVec2(lx + lw - bw - dw - 6, ly - 4), bw, "SIT OUT", out, true, "the model goes silent until you click again: the room is yours")) u.layOut.store(!out);
                if (pill("##supset", ImVec2(lx + lw - dw, ly - 4), dw, "...", false, true, "how it supports")) ImGui::OpenPopup("##supp");
                static bool supHook = getenv("AVA_CREATE_SUPPORT") != nullptr;
                if (supHook) { supHook = false; ImGui::OpenPopup("##supp"); }
                if (ImGui::BeginPopup("##supp")) {
                    bool ch = false;
                    auto row = [&](const char* lb, std::atomic<float>& a, float lo, float hi, const char* fmt, const char* tip) {
                        float q = a.load(); ImGui::SetNextItemWidth(190);
                        if (ImGui::SliderFloat(lb, &q, lo, hi, fmt)) a.store(q);
                        ch |= ImGui::IsItemDeactivatedAfterEdit();
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
                    };
                    ImGui::TextDisabled("WHILE YOU PLAY");
                    row("step back", u.duckDb, 0, 24, "%.0f dB", "how far its level comes down");
                    row("make room", u.roomDb, 0, 18, "%.0f dB", "how deep a gap is cut where your instrument's sound sits");
                    row("leave space", u.space, 0, 1, "%.2f", "fewer notes and less wandering. Some of it applies all the time");
                    if (ImGui::Checkbox("the drums sit out", &gSupNoDrums)) ch = true;
                    ImGui::TextDisabled("WHEN YOU REST");
                    row("come back in", u.backSec, 0.2f, 8, "%.1f s", "how long it waits to return, so it does not jump into your pauses");
                    row("answer", u.answer, 0, 1, "%.2f", "how much it comes forward after a phrase of yours (two seconds or longer)");
                    if (hears) {
                        ImGui::Separator();
                        ImGui::TextDisabled("you are %+.0f dB over the room, around %.0f Hz, %.1f notes a second", u.youDb.load(), u.centreHz.load(), u.notes.load());
                    }
                    if (ch) saveLive();
                    ImGui::EndPopup();
                }
                if (hears) { dl->AddRectFilled(ImVec2(lx, ly + 38), ImVec2(lx + lw, ly + 40), K(0.06f), 1); dl->AddRectFilled(ImVec2(lx, ly + 38), ImVec2(lx + lw * y, ly + 40), P(255), 1); }
                ly += 46;
            }
            // ── MIRROR ──
            if (!gMagenta.mrt3()) {
                const bool listening = gMirrorFrom >= 0, answering = gMagenta.infl > 0.005f && gMagenta.inflId.rfind("mic_", 0) == 0;
                const bool said = glfwGetTime() - gLiveMsgT < 8.0;
                head("MIRROR", gMagenta.listening() && !listening ? "the model is listening" : said ? gLiveMsg.c_str() : "");
                char lb[24] = "LISTEN";
                if (listening) { const int sec = (int)((gJam.micFrames() - gMirrorFrom) / 48000); snprintf(lb, sizeof lb, "0:%02d", sec); }
                float px = lx;
                if (pill("##lvlis", ImVec2(px, ly), 80, lb, listening, true, listening ? "listening to your phrase (up to 24 s): press ANSWER or CARRY ON when it is done.\nclick here to throw it away" : "play a phrase into the mic for the model: press this, play, then ANSWER or CARRY ON")) {
                    if (listening) gMirrorFrom = -1; else { if (!gMicOn) setMic(true); gMirrorFrom = gJam.micFrames(); }
                }
                px += 86;
                if (pill("##lvans", ImVec2(px, ly), 86, "ANSWER", answering, listening || answering, listening ? "the piece leans towards the style of what you just played (its own instruments, your phrase's colour)" : answering ? "the piece is answering your phrase: click to let go" : "LISTEN first")) {
                    if (listening) mirrorEnd(false); else { gMagenta.infl = 0; gMagenta.setInfluence(""); gMagenta.save(); }
                }
                px += 92;
                if (pill("##lvcon", ImVec2(px, ly), 96, "CARRY ON", false, listening, "the model listens to your phrase and plays on from it.\nWhile music is playing it takes about 40 seconds to take over (the model cannot play and listen at once,\nso it first plays ahead to cover the listening).")) mirrorEnd(true);
                ly += 44;
            }
            // ── REPEAT: how much of what it plays comes round again ──
            {
                PhraseLoop& p = gJam.phrase;
                static bool rnHook = getenv("AVA_CREATE_RENEW") != nullptr;      // screenshot hook: AVA_CREATE_RENEW=0..1 shows a phrase going round
                if (rnHook) {
                    rnHook = false; p.renew.store((float)atof(getenv("AVA_CREATE_RENEW")));
                    std::fill_n(p.store(), 2 * 8 * 48000, 0.0f); p.start(8 * 48000, 4, 120.0f, true, 0);
                    for (int i = 0; i < p.steps; i++) p.age[i].store((i * 5) % 7); p.at.store(3); p.renewing.store(true);
                }
                float v = p.renew.load();
                const bool on = p.on();
                char st[80];
                if (v >= 0.995f) snprintf(st, sizeof st, "always new");
                else if (!playing && !on) snprintf(st, sizeof st, "holds a phrase once it plays");
                else if (!on) snprintf(st, sizeof st, "%s", gPhraseMsg.empty() ? "letting go of the last phrase" : gPhraseMsg.c_str());
                else if (v < 0.005f) snprintf(st, sizeof st, "the same phrase, held");
                else snprintf(st, sizeof st, "%.0f%% new each time round", v * 100);
                head("REPEAT", st, on ? 0.8f : 0.55f);
                const float bw = 62, nw = 44, sw = lw - bw - nw - 32;
                if (slider("##rnamt", ImVec2(lx + 8, ly + 8), sw - 8, &v)) p.renew.store(v > 0.985f ? 1.0f : v < 0.015f ? 0.0f : v);
                if (ImGui::IsItemDeactivated()) saveLive();
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("left: its last %d bars go round and round, so you can learn them and play with them.\nright: it never repeats.\nbetween: each half bar has a %.0f%% chance to be new, and what is new stays.\nWhile it repeats, changes to the instruments are heard as the phrase renews: press NEW to hear them now.", gPhraseBars, v * 100);
                char bl[16]; snprintf(bl, sizeof bl, "%d BARS", gPhraseBars);
                if (pill("##rnbars", ImVec2(lx + lw - bw - nw - 6, ly - 4), bw, bl, false, true, "how long the phrase is: click for 2, 4 or 8 bars.\nWith no steady beat a bar is counted as two seconds")) { gPhraseBars = gPhraseBars == 2 ? 4 : gPhraseBars == 4 ? 8 : 2; saveLive(); }
                if (pill("##rnnew", ImVec2(lx + lw - nw, ly - 4), nw, "NEW", p.fresh.load() > 0, on, on ? "a new phrase, once: it is replaced as it comes round, then repeats again" : "nothing is repeating")) p.fresh.store(p.steps);
                // the phrase: a block for each half bar. Solid = has come round many times, outline = new
                if (on) {
                    const int N = p.steps, cur = p.at.load(); const float gp = 3, w1 = (lw - gp * (N - 1)) / N, y0 = ly + 28;
                    for (int i = 0; i < N; i++) {
                        const ImVec2 q(lx + i * (w1 + gp), y0), z(q.x + w1, y0 + 7);
                        const bool nu = i == cur && p.renewing.load();
                        dl->AddRectFilled(q, z, nu ? P(255) : K(0.10f + 0.10f * std::min(5, p.age[i].load())), 2);
                        if (i == cur) dl->AddRect(ImVec2(q.x - 1.5f, q.y - 1.5f), ImVec2(z.x + 1.5f, z.y + 1.5f), K(0.9f), 3, 0, 1.4f);
                    }
                } else {
                    text(ImVec2(lx, ly + 20), K(v < 0.34f ? 0.95f : 0.4f), "the same again", 12.0f);
                    text(ImVec2(lx + sw - textW("always new", 12.0f), ly + 20), K(v > 0.66f ? 0.95f : 0.4f), "always new", 12.0f);
                }
                ly += 54;
            }
            // ── LOOPS ──
            {
                static std::string grabMsg; static double grabT = -100;
                static bool lpHook = getenv("AVA_CREATE_LOOPS") != nullptr;      // screenshot hook: AVA_CREATE_LOOPS=1..4 shows that many loops
                if (lpHook) { lpHook = false; for (int k = 0; k < std::min(4, atoi(getenv("AVA_CREATE_LOOPS"))); k++) { LiveJam::Loop& q = gJam.loops[k]; q.buf.assign(96000, 0.0f); q.len = 48000; q.bars = 4; q.bpm = 90; q.beat = true; q.state.store(1); } }
                char hd[80] = "";
                if (glfwGetTime() - grabT < 6.0) snprintf(hd, sizeof hd, "%s", grabMsg.c_str());
                spaced(ImVec2(lx, ly), K(0.5f), "LOOPS", 11.5f, 2.0f);
                for (int bi = 0; bi < 2; bi++) {
                    const int bars = bi ? 8 : 4;
                    char id[16], lb[16]; snprintf(id, sizeof id, "##lvg%d", bi); snprintf(lb, sizeof lb, "+ %d BARS", bars);
                    if (pill(id, ImVec2(lx + lw - (bi ? 80 : 166), ly - 8), 80, lb, false, playing, playing ? "loop the last bars the model played. The tempo is found by listening;\nwith no steady beat a bar is counted as two seconds." : "press GENERATE first: there is nothing to loop yet")) {
                        const LiveJam::Grab g = gJam.grab(bars);
                        char m[120];
                        if (g.slot < 0) snprintf(m, sizeof m, "%s", g.why);
                        else if (g.beat) snprintf(m, sizeof m, "loop %d: %.0f bpm, %.1f s", g.slot + 1, g.bpm, g.seconds);
                        else snprintf(m, sizeof m, "loop %d: no steady beat, %.0f s", g.slot + 1, g.seconds);
                        grabMsg = m; grabT = glfwGetTime();
                    }
                }
                ly += 28;
                for (int k = 0; k < LiveJam::kLoops; k++) {
                    if (gJam.loops[k & ~1].state.load() != 1 && gJam.loops[k | 1].state.load() != 1) continue;      // an empty row takes no room
                    LiveJam::Loop& lp = gJam.loops[k];
                    const float cw2 = (lw - 18) / 2, lx1 = lx + (k & 1) * (cw2 + 18);      // two to a row
                    const bool has = lp.state.load() == 1;
                    const float my = ly + 11;
                    char ix[8]; snprintf(ix, sizeof ix, "%d", k + 1);
                    text(ImVec2(lx1, my - 8), K(has ? 0.9f : 0.25f), ix, 14.5f);
                    const float sx = lx1 + 22, sw = cw2 - 22 - 34;
                    if (has) {
                        float v = std::min(1.0f, lp.gain.load());
                        const float pk = std::min(1.0f, lp.peak.load() * 1.5f);
                        if (pk > 0.01f) dl->AddRectFilled(ImVec2(sx, my + 8), ImVec2(sx + sw * pk, my + 10), P(200), 1);
                        char id[16]; snprintf(id, sizeof id, "##lvl%d", k);
                        if (slider(id, ImVec2(sx, my), sw, &v)) lp.gain.store(v);
                        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip(lp.beat ? "loop %d: %d bars at %.0f bpm (%.1f s)  \xC2\xB7  level %.0f%%" : "loop %d: %d bars of two seconds, no steady beat (%.1f s)  \xC2\xB7  level %.0f%%", k + 1, lp.bars, lp.beat ? lp.bpm : (float)lp.len / 48000.0f, lp.beat ? (float)lp.len / 48000.0f : v * 100.0f, v * 100.0f);
                        const ImVec2 xc(lx1 + cw2 - 10, my);
                        ImGui::SetCursorScreenPos(ImVec2(xc.x - 12, xc.y - 12));
                        snprintf(id, sizeof id, "##lvx%d", k);
                        if (ImGui::InvisibleButton(id, ImVec2(24, 24))) gJam.removeLoop(k);
                        const float al = ImGui::IsItemHovered() ? 1.0f : 0.5f;
                        dl->AddLine(ImVec2(xc.x - 5, xc.y - 5), ImVec2(xc.x + 5, xc.y + 5), K(al), 1.6f); dl->AddLine(ImVec2(xc.x - 5, xc.y + 5), ImVec2(xc.x + 5, xc.y - 5), K(al), 1.6f);
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("remove this loop");
                    } else dl->AddLine(ImVec2(sx, my), ImVec2(sx + sw, my), K(0.08f), 1.5f);
                    if (k & 1) ly += 25;
                }
                dl->PushClipRect(ImVec2(lx, ly), ImVec2(lx + lw, ly + 16), true);
                text(ImVec2(lx, ly), K(0.45f), hd[0] ? hd : (gJam.anyLoop() ? "loops play while the piece plays" : ""), 12.0f);
                dl->PopClipRect();
                ly += 14;
            }
            // ── CUE ──
            {
                const int nch = gOut.activeChannels, cc = gOut.cueChanL.load();
                const bool cueOn = gJam.cue.load(), dropping = gJam.dropping.load();
                char op[32]; if (cc >= 0) snprintf(op, sizeof op, "OUT %d-%d", cc + 1, cc + 2); else snprintf(op, sizeof op, "NO OUTPUT");
                spaced(ImVec2(lx, ly), K(0.5f), gMagenta.mrt3() ? "HEADPHONES" : "CUE", 11.5f, 2.0f);
                const float ow = spacedW(op, 10.5f, 1.4f) + 24;
                if (pill("##lvout", ImVec2(lx + lw - ow, ly - 8), ow, op, false, true, "which pair of outputs the headphones are on (a spare pair of the interface)")) ImGui::OpenPopup("##lvoutp");
                if (ImGui::BeginPopup("##lvoutp")) {
                    ImGui::TextDisabled("HEADPHONES ON");
                    if (nch <= 2) ImGui::TextDisabled("this output has only two channels:\ncue needs an interface with a spare pair");
                    const int mu = gEngine.params.musicChanL.load(), su = gEngine.params.surrChanL.load();
                    for (int c = 0; c + 1 < nch && c < 15; c += 2) {
                        bool busy = c == mu || c == su;
                        for (int z = 0; z < NZONES; z++) { const int a1 = gEngine.params.zoneChan[z].load(), a2 = gEngine.params.zoneChan2[z].load(); if (a1 == c || a1 == c + 1 || a2 == c || a2 == c + 1) busy = true; }
                        char lb[64]; snprintf(lb, sizeof lb, "outputs %d-%d%s", c + 1, c + 2, c == mu ? "  (the room's music)" : busy ? "  (in use by the bed)" : "");
                        if (ImGui::MenuItem(lb, nullptr, cc == c, !busy)) { gOut.cueChanL.store(c); saveLive(); }
                    }
                    if (ImGui::MenuItem("none", nullptr, cc < 0)) { gOut.cueChanL.store(-1); gJam.cue.store(false); saveLive(); }
                    ImGui::EndPopup();
                }
                ly += 28;
                const bool can = cc >= 0 && cc + 1 < nch;
                if (pill("##lvcue", ImVec2(lx, ly), 60, "CUE", cueOn, can && playing, !can ? "pick the headphone outputs first (OUT, on the right)" : cueOn ? "the model is in the headphones only. Click to bring it straight back to the room." : gJam.anyLoop() ? "send the model to the headphones only: the loops hold the room while you find the next sound" : "send the model to the headphones only.\nNo loop is playing: the room will be silent. Grab a loop first.")) gJam.cue.store(!cueOn);
                if (pill("##lvdrop", ImVec2(lx + 66, ly), 66, "DROP", dropping, cueOn, "cross the model over to the room and the loops out (scroll here: how long it takes)")) gJam.drop();
                if (ImGui::IsItemHovered() && io.MouseWheel != 0) { gJam.dropSec.store(std::min(30.0f, std::max(0.5f, gJam.dropSec.load() + io.MouseWheel * 0.5f))); saveLive(); }
                float v = std::min(1.0f, gJam.cueLevel.load() / 1.5f);
                const float sx = lx + 148, sw = lw - 148 - 8;
                const float pk = std::min(1.0f, gJam.cuePeak.load() * 1.5f);
                if (pk > 0.01f) dl->AddRectFilled(ImVec2(sx, ly + 22), ImVec2(sx + sw * pk, ly + 24), P(200), 1);
                if (slider("##lvcl", ImVec2(sx, ly + 14), sw, &v, !can)) gJam.cueLevel.store(v * 1.5f);
                if (ImGui::IsItemDeactivated()) saveLive();
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("headphone level  \xC2\xB7  drop takes %.1f s  \xC2\xB7  the model is %.0f%% in the room", gJam.dropSec.load(), gJam.roomModel.load() * 100.0f);
                liveEnd = ly + 28;
            }
        }
        if (rightPage == 1) {
            // the voices and the whole-body effects, to play by hand over the composition
            ImGui::SetCursorScreenPos(ImVec2(c0.x + 24, c0.y + 66));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::BeginChild("##csounds", ImVec2(RW - 48, c1.y - c0.y - 66 - 18), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
            drawSoundsBody(ImGui::GetContentRegionAvail().x, 0);
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        const float rh = rowsH / 5;
        bool touched = false;
        for (int z = 0; z < NZONES && rightPage == 0; z++) {
            ImGui::PushID(800 + z);
            const float my = c0.y + 66 + z * rh + rh / 2;
            const bool on = zoneOn(z);
            const ImVec2 dc(c0.x + 46, my);
            ImGui::SetCursorScreenPos(ImVec2(dc.x - 15, dc.y - 15));
            if (ImGui::InvisibleButton("##zm", ImVec2(30, 30))) { gZoneMute[z] = !gZoneMute[z]; touched = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(gZoneMute[z] ? "muted: click to bring it back" : "the form of the sound as this part of the body faces it:\nwhere it swells towards this section, the surface comes forward.\nclick to mute this section");
            if (gZoneMute[z]) dl->AddCircle(dc, 12, zoneCol(z, 1.0f), 32, 2.0f);
            else {
                // the form of the sound as this part of the body faces it: the same solid, seen from here.
                // Where it swells towards this section the surface comes forward and is lit.
                float fw[3]; feelDir(z, fw);
                { const float n = std::sqrt(fw[0] * fw[0] + fw[1] * fw[1] + fw[2] * fw[2]); if (n > 1e-5f) for (float& q : fw) q /= n; else { fw[0] = 0; fw[1] = 1; fw[2] = 0; } }
                const float ax[3] = {std::fabs(fw[1]) > 0.9f ? 1.0f : 0.0f, std::fabs(fw[1]) > 0.9f ? 0.0f : 1.0f, 0.0f};
                float rt[3] = {ax[1] * fw[2] - ax[2] * fw[1], ax[2] * fw[0] - ax[0] * fw[2], ax[0] * fw[1] - ax[1] * fw[0]};
                { const float n = std::sqrt(rt[0] * rt[0] + rt[1] * rt[1] + rt[2] * rt[2]); for (float& q : rt) q /= n; }
                float up[3] = {fw[1] * rt[2] - fw[2] * rt[1], fw[2] * rt[0] - fw[0] * rt[2], fw[0] * rt[1] - fw[1] * rt[0]};
                {   // it moves: the eye circles the place it looks from (wider and faster the louder this section is),
                    // and the picture turns slowly, each section at its own pace, so the form is seen all round
                    static float ph[NZONES] = {0, 1.3f, 2.6f, 3.9f, 5.2f}, sp[NZONES] = {0, 0, 0, 0, 0};
                    const float dtv = std::min(0.05f, io.DeltaTime), act = on ? lv[z] : 0.0f;
                    ph[z] += dtv * (0.55f + 2.6f * act);
                    sp[z] += dtv * (0.22f + 0.05f * z + 0.9f * act);
                    const float wob = 0.38f + 0.45f * act, cx = wob * std::cos(ph[z]), sy = wob * std::sin(ph[z] * 0.83f + z);
                    float f2[3]; for (int i = 0; i < 3; i++) f2[i] = fw[i] + cx * rt[i] + sy * up[i];
                    const float n2 = std::sqrt(f2[0] * f2[0] + f2[1] * f2[1] + f2[2] * f2[2]);
                    for (int i = 0; i < 3; i++) fw[i] = f2[i] / n2;
                    float r2[3] = {up[1] * fw[2] - up[2] * fw[1], up[2] * fw[0] - up[0] * fw[2], up[0] * fw[1] - up[1] * fw[0]};
                    const float n3 = std::sqrt(r2[0] * r2[0] + r2[1] * r2[1] + r2[2] * r2[2]);
                    for (float& q : r2) q /= n3;
                    const float u2[3] = {fw[1] * r2[2] - fw[2] * r2[1], fw[2] * r2[0] - fw[0] * r2[2], fw[0] * r2[1] - fw[1] * r2[0]};
                    const float cs = std::cos(sp[z]), sn = std::sin(sp[z]);
                    for (int i = 0; i < 3; i++) { rt[i] = cs * r2[i] + sn * u2[i]; up[i] = -sn * r2[i] + cs * u2[i]; }
                }
                const int topL = (int)std::ceil(std::min((float)SHL, std::max(0.0f, gMagenta.shDeg)));
                const float R = (18.0f + 4.0f * lv[z]) * (0.8f + 0.2f * std::min(1.0f, shE[0] * 1.6f)), dimA = on ? 1.0f : 0.25f;
                enum { NA = 7, NB = 20 };
                ImVec2 pt[NA + 1][NB]; float br[NA + 1][NB];
                for (int ia = 0; ia <= NA; ia++)
                    for (int ib = 0; ib < NB; ib++) {
                        const float an = ia / (float)NA * 1.5707963f, bn = ib / (float)NB * 6.2831853f;
                        const float ca = std::cos(an), sa = std::sin(an), cb = std::cos(bn), sb = std::sin(bn);
                        const float d[3] = {ca * fw[0] + sa * (cb * rt[0] + sb * up[0]), ca * fw[1] + sa * (cb * rt[1] + sb * up[1]), ca * fw[2] + sa * (cb * rt[2] + sb * up[2])};
                        float f = 0;
                        for (int l = 1; l <= topL; l++) f += shSum(d, l) / (1.0f + 0.5f * l);
                        const float bump = std::tanh(f * (1.4f + 1.6f * lv[z])), r = 0.72f + (0.22f + 0.10f * lv[z]) * bump;     // louder: the form stands out further
                        pt[ia][ib] = ImVec2(dc.x + R * r * sa * cb, dc.y - R * r * sa * sb);
                        br[ia][ib] = (0.12f + 0.62f * ca * ca + 0.34f * bump) * (0.6f + 0.4f * lv[z]);
                    }
                const ImDrawListFlags was = dl->Flags;
                dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;      // no seams between the faces
                dl->PushClipRectFullScreen();
                for (int ia = NA - 1; ia >= 0; ia--)          // rim first, the middle (nearest) last
                    for (int ib = 0; ib < NB; ib++) {
                        const int jb = (ib + 1) % NB;
                        const float bq = 0.25f * (br[ia][ib] + br[ia][jb] + br[ia + 1][ib] + br[ia + 1][jb]);
                        dl->AddQuadFilled(pt[ia][ib], pt[ia][jb], pt[ia + 1][jb], pt[ia + 1][ib], zoneCol(z, std::min(1.0f, std::max(0.08f, bq)) * dimA));
                    }
                dl->PopClipRect();
                dl->Flags = was;
            }
            {   // how hard this part of the bed is being driven right now, 0 to 10 (its own output, which is kept to what is felt)
                static bool feltDemo = getenv("AVA_FELT_DEMO") != nullptr; static const float kFd[NZONES] = {0.21f, 0.58f, 0.62f, 0.79f, 0.66f};
                const float ft = feltDemo ? kFd[z] : lv[z]; const bool show = on && (playing || feltDemo);
                text(ImVec2(c0.x + 82, my - (show ? 16 : 8)), K(on ? 0.96f : 0.4f), kArtZone[z], 15.5f);
                if (show) { char fb[24]; if (ft < 0.03f) snprintf(fb, sizeof fb, "still"); else snprintf(fb, sizeof fb, "felt %.1f", 10 * std::min(1.0f, ft)); text(ImVec2(c0.x + 82, my + 3), ft < 0.03f ? K(0.4f) : P(230), fb, 12.0f); }
            }
            const float sx = c0.x + 158, sw = c1.x - 36 - sx;
            float v = clamp01(gZoneLvl[z]);
            // live: what this layer is doing right now, a bright line rising and falling under its level
            if (lv[z] > 0.01f) dl->AddRectFilled(ImVec2(sx, my + 9), ImVec2(sx + sw * std::min(1.0f, lv[z]), my + 12), zoneCol(z, 0.45f + 0.55f * lv[z]), 1.5f);
            dl->AddRectFilled(ImVec2(sx, my + 9), ImVec2(sx + sw, my + 12), K(0.05f), 1.5f);
            if (slider("##zl", ImVec2(sx, my), sw, &v, !on)) gZoneLvl[z] = v;
            if (ImGui::IsItemDeactivated()) touched = true;
            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("%s: %.0f%%", kZoneName[z], clamp01(gZoneLvl[z]) * 100.0f);
            if (rh >= 56) {   // the degrees as this section gets them: nine marks, lowest band on the left, each reaching up where
                              // that degree swells towards this part of the body and down where it is hollow there
                static const char* kBandOf[SHL + 1] = {"under 60 Hz", "60-120 Hz", "120-250 Hz", "250-500 Hz", "0.5-1 kHz", "1-2 kHz", "2-4 kHz", "4-8 kHz", "over 8 kHz"};
                float m[3]; feelDir(z, m);
                const float y0 = my + 27, hh = std::min(11.0f, rh / 2 - 27), cw = sw / (SHL + 1);
                const int top = (int)std::ceil(std::min((float)SHL, std::max(0.0f, gMagenta.shDeg)));
                dl->AddLine(ImVec2(sx, y0), ImVec2(sx + sw, y0), K(0.06f), 1.0f);
                int hov = -1; float hv = 0;
                for (int l = 0; l <= SHL; l++) {
                    const float val = l ? shSum(m, l) / (1.0f + 0.5f * l) : shE[0];
                    const float t = l ? std::tanh(val * 4.5f) : std::min(1.0f, val * 1.6f), x0 = sx + l * cw + 2, x1 = sx + (l + 1) * cw - 2;
                    if (l > top) { dl->AddRectFilled(ImVec2(x0, y0 - 0.5f), ImVec2(x1, y0 + 0.5f), K(0.04f)); continue; }      // above DETAIL: not in the picture
                    const float a2 = (on ? 1.0f : 0.3f) * (gMagenta.feel ? 1.0f : 0.6f);
                    if (std::fabs(t) * hh >= 0.6f)
                        dl->AddRectFilled(ImVec2(x0, t > 0 ? y0 - t * hh : y0 + 1), ImVec2(x1, t > 0 ? y0 : y0 + 1 - t * hh), zoneCol(z, (t > 0 ? 0.35f + 0.65f * t : 0.25f) * a2), 1.5f);
                    else dl->AddRectFilled(ImVec2(x0, y0 - 0.5f), ImVec2(x1, y0 + 0.5f), K(0.12f));
                    if (io.MousePos.x >= x0 - 2 && io.MousePos.x < x1 + 2 && io.MousePos.y >= y0 - hh - 2 && io.MousePos.y <= y0 + hh + 2) { hov = l; hv = t; }
                }
                if (hov >= 0) ImGui::SetTooltip("degree %d (%s) at the %s: %s\nThe nine marks are the nine degrees of the form, lowest band on the left, as this part of the body gets them.\n%s", hov, kBandOf[hov], kZoneName[z],
                    hov == 0 ? "the size of the whole form, the same everywhere" : hv > 0.08f ? "swells towards it" : hv < -0.08f ? "hollow here" : "level here",
                    gMagenta.feel ? "FEEL is on: the bed follows them." : "FEEL (in an instrument's panel) makes the bed follow them.");
            }
            ImGui::PopID();
        }
        if (touched) savePiece();
    }

    foot();
    ImGui::PopStyleVar(2);
}

// part 0: one column. part 1: the voices. part 2: the whole-body effects (the two side cards).
static void drawSoundsBody(float w, int part) {
    buildVfx();
    double tnow = glfwGetTime();
    int cur = gEngine.params.padPatch.load();
    ImDrawList* pdl = ImGui::GetWindowDrawList();
    const float gapX = 8, gapY = 8, tileH = 88;
    const int cols = w < 350.0f ? 2 : 3;
    const float tileW = std::floor((w - (cols - 1) * gapX) / (float)cols);
    int col = 0;

    auto section = [&](const char* title, const char* note, bool first) {
        if (col != 0) { ImGui::NewLine(); col = 0; }
        if (!first) ImGui::Dummy(ImVec2(0, 14));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%s", title);
        ImGui::SameLine(0, 10);
        ImGui::TextColored(ImVec4(1, 1, 1, 0.22f), "%s", note);
        if (gFontSmall) ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 2));
    };
    auto tile = [&](const char* id, int icon, const char* name, const char* hint, bool sel,
                    float progress, bool hot) -> bool {
        if (col > 0) ImGui::SameLine(0, gapX);
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1(p0.x + tileW, p0.y + tileH);
        bool pressed = ImGui::InvisibleButton(id, ImVec2(tileW, tileH));
        bool h = ImGui::IsItemHovered();
        pdl->AddRectFilled(p0, p1, sel ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, h ? 16 : 8), 9);
        if (sel) pdl->AddRect(p0, p1, IM_COL32(255, 255, 255, 110), 9);
        if (progress > 0.0f)
            pdl->AddRectFilled(ImVec2(p0.x + 8, p1.y - 4), ImVec2(p0.x + 8 + (tileW - 16) * progress, p1.y - 2),
                               hot ? IM_COL32(255, 150, 70, 220) : IM_COL32(255, 255, 255, 160), 1);
        pdl->PushClipRect(p0, p1, true);
        float cx = p0.x + tileW / 2;
        drawIcon(pdl, icon, ImVec2(cx, p0.y + 24), 17.0f, W(sel ? 0.95f : (h ? 0.85f : 0.6f)));
        ImVec2 ns = ImGui::CalcTextSize(name);
        pdl->AddText(ImVec2(cx - ns.x / 2, p0.y + 44), W(sel ? 0.97f : 0.88f), name);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 hs = ImGui::CalcTextSize(hint);
        pdl->AddText(ImVec2(cx - std::min(hs.x, tileW - 12) / 2, p0.y + 64), W(0.42f), hint);
        if (gFontSmall) ImGui::PopFont();
        pdl->PopClipRect();
        col = (col + 1) % cols;
        if (col == 0) ImGui::Dummy(ImVec2(0, gapY - 4));
        return pressed;
    };

    // header: what is armed, and a way to silence everything
    {
        ImVec2 h0 = ImGui::GetCursorScreenPos();
        char armed[64];
        snprintf(armed, sizeof(armed), "armed: %s", kPadPatches[std::min(std::max(cur, 0), NPATCHES - 1)].name);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImGui::TextDisabled("%s", part == 2 ? "whole body" : armed);
        if (gFontSmall) ImGui::PopFont();
        bool anyOn = !gSeq.empty();
        for (int z = 0; z < NZONES; z++) anyOn |= gEngine.params.padGate[z].load() != 0;
        if (part != 1) {                                  // one STOP, with the effects
        ImGui::SameLine(w - 60);
        ImGui::SetCursorScreenPos(ImVec2(h0.x + w - 60, h0.y - 4));
        if (ImGui::InvisibleButton("##stopall", ImVec2(60, 22))) stopVfx();
        bool sh = ImGui::IsItemHovered();
        ImVec2 b0 = ImGui::GetItemRectMin();
        pdl->AddRectFilled(ImVec2(b0.x + 6, b0.y + 7), ImVec2(b0.x + 14, b0.y + 15), W(anyOn ? 0.9f : (sh ? 0.6f : 0.3f)), 1);
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        pdl->AddText(ImVec2(b0.x + 20, b0.y + 4), W(anyOn ? 0.9f : (sh ? 0.6f : 0.3f)), "STOP");
        if (gFontSmall) ImGui::PopFont();
        }
        ImGui::SetCursorScreenPos(ImVec2(h0.x, h0.y + 24));
    }

    ImGui::BeginChild("##soundscroll", ImVec2(w, ImGui::GetContentRegionAvail().y - 6), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    pdl = ImGui::GetWindowDrawList();
    static const char* catTitle[NCATS] = {"PADS", "CINEMATIC", "DRUM"};
    static const char* catNote[NCATS] = {"keys 1-8", "keys Q-I", "keys A-K"};
    for (int cat = 0; cat < NCATS && part != 2; cat++) {
        section(catTitle[cat], catNote[cat], cat == 0);
        for (int p = 0; p < NPATCHES; p++) {
            if (kPadPatches[p].cat != cat) continue;
            char id[24]; snprintf(id, sizeof(id), "##snd%d", p);
            bool playing = false;
            for (int z = 0; z < NZONES; z++)
                if (gEngine.params.padPatchZ[z].load() == p && gEngine.params.padGate[z].load()) playing = true;
            if (tile(id, kPadPatches[p].icon, kPadPatches[p].name, kPadPatches[p].hint, p == cur, playing ? 1.0f : 0.0f, false)) {
                gEngine.params.padPatch.store(p);
                auditionVoice(p);
            }
        }
    }
    for (int pass = 0; pass < 2 && part != 1; pass++) {
        bool wantTuner = pass == 1;
        section(wantTuner ? "HARDER" : "VFX", wantTuner ? "the same, pushed" : "whole body · keys Z-,", part == 2 && pass == 0);
        for (int i = 0; i < (int)gVfx.size(); i++) {
            if (gVfx[i].tuner != wantTuner) continue;
            char id[24]; snprintf(id, sizeof(id), "##vfx%d", i);
            float prog = 0.0f;
            if (gVfxLast == i) {
                float el = (float)(tnow - gVfxLastT);
                if (el < gVfx[i].length) prog = el / gVfx[i].length;
            }
            if (tile(id, gVfx[i].icon, gVfx[i].name, gVfx[i].hint, gVfxLast == i && prog > 0, prog, wantTuner))
                fireVfx(i);
        }
    }
    if (col != 0) ImGui::NewLine();
    ImGui::Dummy(ImVec2(0, 8));
    ImGui::EndChild();
}

// ── ARTIFACT mode: the octagon becomes a sound launcher ──
// Same glass geometry, but every slice carries one sound: the three inner
// rings are the voices (PADS, CINEMATIC, DRUM, each ring topped up with two
// matching presets), the outer ring is the VFX, the centre fires the armed
// voice through the whole body. Tap = play.
static int vfxIndex(const char* name) {
    buildVfx();
    for (int i = 0; i < (int)gVfx.size(); i++) if (std::strcmp(gVfx[i].name, name) == 0) return i;
    return -1;
}
static LaunchSlot launchSlot(int ring, int k) {
    static const int voices[3][6] = {
        {PAD_PURE, PAD_WHALE, PAD_QUAKE, PAD_HEART, PAD_PURR, PAD_DROP},
        {PAD_RISER, PAD_BRAAM, PAD_SWELL, PAD_IMPACT, PAD_THUNDER, PAD_TENSION},
        {PAD_KICK, PAD_TOM, PAD_BOOM, PAD_SNARE, PAD_ROLL, PAD_CLAP}};
    static const char* extra[3][2] = {
        {"HEARTBEAT", "WHALE SURGE"}, {"THUNDER ROLL", "BRAAM HIT"}, {"DRUM SWEEP", "CASCADE"}};
    static const char* outer[8] = {"WAVE UP", "WAVE DOWN", "RIPPLE", "BOUNCE", "EARTHQUAKE",
                                   "RISE & DROP", "FULL BODY SLAM", "TSUNAMI"};
    if (ring < 3) {
        if (k < 6) return {0, voices[ring][k]};
        return {1, vfxIndex(extra[ring][k - 6])};
    }
    return {1, vfxIndex(outer[k])};
}
static void drawOctagonLauncher(ImDrawList* dl, ImVec2 c, float R) {
    if (gCircleBed) { drawCircleBed(dl, c, R); return; }
    const int ringZone[4] = {ROOT, BELLY, HEART, HEAD};
    const float bounds[5] = {0.36f, 0.50f, 0.65f, 0.80f, 0.96f};
    float roundR = std::max(5.0f, R * 0.030f);
    double now = glfwGetTime();
    auto vert = [&](float r, int k) {
        float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4;
        return ImVec2(c.x + r * R * std::cos(a), c.y + r * R * std::sin(a));
    };
    int hoverZone = -1, hoverK = 0;
    float hoverFrac = 0.5f;
    if (!ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive())
        hoverZone = octagonPadAt(c, R, ImGui::GetIO().MousePos, &hoverK, &hoverFrac);
    int hoverRing = -1;
    for (int r = 0; r < 4; r++) if (ringZone[r] == hoverZone) hoverRing = r;
    bool clicked = ImGui::IsMouseClicked(0);
    if (hoverZone >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    int cur = std::min(std::max(gEngine.params.padPatch.load(), 0), NPATCHES - 1);

    auto playing = [&](LaunchSlot sl) -> float { // 0 = idle, else brightness
        if (sl.kind == 0) {
            for (int z = 0; z < NZONES; z++)
                if (gEngine.params.padPatchZ[z].load() == sl.idx && gEngine.params.padGate[z].load()) return 1.0f;
            return 0.0f;
        }
        if (sl.kind == 1 && gVfxLast == sl.idx) {
            float el = (float)(now - gVfxLastT);
            if (el < gVfx[sl.idx].length) return 1.0f - 0.5f * el / gVfx[sl.idx].length;
        }
        return 0.0f;
    };

    for (int ring = 3; ring >= 0; ring--) {
        for (int k = 0; k < 8; k++) {
            LaunchSlot sl = launchSlot(ring, k);
            ImVec2 raw[4] = {vert(bounds[ring + 1], k), vert(bounds[ring + 1], k + 1),
                             vert(bounds[ring], k + 1), vert(bounds[ring], k)};
            ImVec2 q[4];
            insetConvexPoly(raw, 4, std::max(3.0f, R * 0.011f), q);
            ImVec2 ctr((q[0].x + q[1].x + q[2].x + q[3].x) / 4, (q[0].y + q[1].y + q[2].y + q[3].y) / 4);
            bool hov = hoverRing == ring && hoverK == k;
            float play = playing(sl);
            bool armed = sl.kind == 0 && sl.idx == cur;
            // quiet glass; voices a touch brighter than presets, armed voice outlined,
            // playing slices light up
            int a = sl.kind == 0 ? 40 : 26;
            if (hov) a += 30;
            a = (int)(a + play * 150);
            roundedPolyFill(dl, q, 4, roundR, IM_COL32(255, 255, 255, std::min(a, 240)),
                            armed ? IM_COL32(255, 255, 255, 190) : IM_COL32(255, 255, 255, 22),
                            armed ? 1.6f : 1.0f);
            int icon = sl.kind == 0 ? kPadPatches[sl.idx].icon : (sl.idx >= 0 ? gVfx[sl.idx].icon : -1);
            float isz = std::max(16.0f, R * 0.075f);
            ImU32 icol = play > 0.0f ? IM_COL32(0, 0, 0, 230) : W(hov || armed ? 0.95f : 0.72f);
            if (icon >= 0) drawIcon(dl, icon, ctr, isz, icol);
            if (hov) {
                const char* nm = sl.kind == 0 ? kPadPatches[sl.idx].name : gVfx[sl.idx].name;
                const char* ht = sl.kind == 0 ? kPadPatches[sl.idx].hint : gVfx[sl.idx].hint;
                ImGui::SetTooltip("%s\n%s", nm, ht);
                if (clicked) {
                    if (sl.kind == 0) { gEngine.params.padPatch.store(sl.idx); auditionVoice(sl.idx); }
                    else fireVfx(sl.idx);
                }
            }
        }
    }
    // centre: the armed voice through every ring
    {
        ImVec2 raw[8], pts[8];
        for (int k = 0; k < 8; k++) raw[k] = vert(bounds[0], k);
        insetConvexPoly(raw, 8, std::max(3.0f, R * 0.011f), pts);
        bool hov = hoverZone == FEET;
        bool play = false;
        for (int z = 0; z < NZONES; z++) play |= gEngine.params.padGate[z].load() != 0;
        int a = hov ? 235 : 205;
        roundedPolyFill(dl, pts, 8, roundR * 1.4f, IM_COL32(255, 255, 255, a),
                        IM_COL32(0, 0, 0, 26), 1.0f);
        drawIcon(dl, kPadPatches[cur].icon, c, std::max(22.0f, R * 0.12f), IM_COL32(0, 0, 0, play ? 255 : 200));
        if (gFontSmall) ImGui::PushFont(gFontSmall);
        ImVec2 ts = ImGui::CalcTextSize(kPadPatches[cur].name);
        dl->AddText(ImVec2(c.x - ts.x / 2, c.y + R * 0.09f), IM_COL32(0, 0, 0, 170), kPadPatches[cur].name);
        if (gFontSmall) ImGui::PopFont();
        if (hov) {
            ImGui::SetTooltip("%s through every ring", kPadPatches[cur].name);
            if (clicked) {
                for (int z = 0; z < NZONES; z++) {
                    midiStrikeZone(z, 1.0f, kPadPatches[cur].baseHz > 0 ? kPadPatches[cur].baseHz : gTuneHz[z], cur);
                    gTestPulse[z] = std::max(gTestPulse[z], kPadPatches[cur].cat == CAT_DRUM ? 0.3f : 1.5f);
                }
            }
        }
    }
}

static int runRouteTest(const char* devSub);
static int runShaderTest();
static int runPing(int argc, char** argv);
static int runAirTest();
static int runBedTest(const char* devName);
static int runStereoTest();
static int runInputTest(const char* devName);
static int runPadTest();
static int runSoundTest();
static int runSplitTest(const char* wavPath);

// ── the interface's look. Two of them: the soft glass one the app grew up
// with, and Hairline (Settings > BED > Interface), after the hairline figure:
// controls drawn as outlines in five greys, one stroke, no fills.
static bool gUiHairline = false;
// A scrolling region inside a rounded card ends in a soft fade into the
// card's colour instead of a hard, square cut, and shows how far it has
// scrolled with a thin pill that stays clear of the rounded corners.
// Call it last inside the scrolling window.
// `round` is the corner radius when the scrolling window is itself the rounded
// card (the fade then follows the corners); 0 for a plain region inside a card.
static void scrollEdgeFade(ImU32 cardRGB, float insetRight, float round = 0.0f) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    const float sy = ImGui::GetScrollY(), smax = ImGui::GetScrollMaxY();
    if (smax <= 0.5f) return;
    const ImU32 rgb = cardRGB & 0x00FFFFFF;
    const float fh = 34.0f;
    const float band = round > 0 ? 8.0f : 0.0f;     // solid strip that follows the rounded corners
    const float mx = round > 0 ? 8.0f : 0.0f;       // the straight fade stays inside the corners
    const float x0 = wp.x + mx, x1 = wp.x + ws.x - mx, yT = wp.y, yB = wp.y + ws.y;
    d->PushClipRect(wp, ImVec2(wp.x + ws.x + 14, yB), false);
    const float aB = std::min(1.0f, (smax - sy) / fh), aT = std::min(1.0f, sy / fh);
    if (aB > 0.01f) {
        const ImU32 s2 = rgb | ((ImU32)(255 * aB) << 24);
        d->AddRectFilledMultiColor(ImVec2(x0, yB - band - fh), ImVec2(x1, yB - band), rgb, rgb, s2, s2);
        if (round > 0) {
            d->PushClipRect(ImVec2(wp.x, yB - band), ImVec2(wp.x + ws.x, yB), true);
            d->AddRectFilled(ImVec2(wp.x + 1, yB - 3 * round), ImVec2(wp.x + ws.x - 1, yB - 1), s2, round - 1, ImDrawFlags_RoundCornersBottom);
            d->PopClipRect();
        }
    }
    if (aT > 0.01f) {
        const ImU32 s2 = rgb | ((ImU32)(255 * aT) << 24);
        d->AddRectFilledMultiColor(ImVec2(x0, yT + band), ImVec2(x1, yT + band + fh), s2, s2, rgb, rgb);
        if (round > 0) {
            d->PushClipRect(ImVec2(wp.x, yT), ImVec2(wp.x + ws.x, yT + band), true);
            d->AddRectFilled(ImVec2(wp.x + 1, yT + 1), ImVec2(wp.x + ws.x - 1, yT + 3 * round), s2, round - 1, ImDrawFlags_RoundCornersTop);
            d->PopClipRect();
        }
    }
    // the position pill
    const float trackT = yT + 26, trackB = yB - 26, trackH = trackB - trackT;
    if (trackH > 40) {
        const float ph = std::max(28.0f, trackH * ws.y / (ws.y + smax));
        const float py = trackT + (trackH - ph) * (sy / smax);
        const float px = wp.x + ws.x - insetRight;
        d->AddRectFilled(ImVec2(px - 3, py), ImVec2(px, py + ph), IM_COL32(255, 255, 255, 46), 1.5f);
    }
    d->PopClipRect();
}
static void applyUiStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    // arcs and curves are cut into straight pieces; the stock tolerance is in
    // points, so on a Retina display every rounded corner showed its facets
    st.CircleTessellationMaxError = 0.10f;
    st.CurveTessellationTol = 0.50f;
    st.WindowRounding = 0;
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0.016f, 0.016f, 0.018f, 1.0f);
    st.Colors[ImGuiCol_PopupBg] = ImVec4(0.06f, 0.06f, 0.065f, 0.98f);
    st.Colors[ImGuiCol_Text] = ImVec4(1, 1, 1, 0.92f);
    st.Colors[ImGuiCol_Button] = ImVec4(1, 1, 1, 0.06f);
    st.Colors[ImGuiCol_ButtonHovered] = ImVec4(1, 1, 1, 0.12f);
    st.Colors[ImGuiCol_ButtonActive] = ImVec4(1, 1, 1, 0.20f);
    st.Colors[ImGuiCol_FrameBg] = ImVec4(1, 1, 1, 0.06f);
    st.Colors[ImGuiCol_FrameBgHovered] = ImVec4(1, 1, 1, 0.10f);
    st.Colors[ImGuiCol_Header] = ImVec4(1, 1, 1, 0.10f);
    st.Colors[ImGuiCol_HeaderHovered] = ImVec4(1, 1, 1, 0.16f);
    st.Colors[ImGuiCol_SliderGrab] = ImVec4(1, 1, 1, 0.90f);
    st.Colors[ImGuiCol_SliderGrabActive] = ImVec4(1, 1, 1, 1.0f);
    st.Colors[ImGuiCol_CheckMark] = ImVec4(1, 1, 1, 0.95f);
    st.Colors[ImGuiCol_FrameBgActive] = ImVec4(1, 1, 1, 0.14f);
    st.Colors[ImGuiCol_TextDisabled] = ImVec4(1, 1, 1, 0.32f);
    st.Colors[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.10f);
    st.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    st.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.14f);
    st.Colors[ImGuiCol_TitleBg] = ImVec4(0.06f, 0.06f, 0.065f, 1.0f);
    st.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    st.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.06f, 0.06f, 0.065f, 1.0f);
    st.PopupRounding = 14;
    st.FrameRounding = 10;
    st.GrabRounding = 10;
    st.WindowPadding = ImVec2(14, 12);
    st.PopupBorderSize = 1.0f;
    st.Colors[ImGuiCol_Border] = ImVec4(1, 1, 1, 0.08f);
    st.FrameBorderSize = 0.0f;
    if (!gUiHairline) return;
    const ImVec4 HI(0.816f, 0.839f, 0.878f, 1.0f), EDGE(0.357f, 0.365f, 0.392f, 1.0f), MID(0.243f, 0.243f, 0.267f, 1.0f), LO(0.161f, 0.161f, 0.176f, 1.0f);
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0.016f, 0.016f, 0.018f, 1.0f);
    st.Colors[ImGuiCol_PopupBg] = ImVec4(0.031f, 0.035f, 0.039f, 0.99f);
    st.Colors[ImGuiCol_Text] = ImVec4(HI.x, HI.y, HI.z, 0.96f);
    st.Colors[ImGuiCol_TextDisabled] = ImVec4(0.52f, 0.53f, 0.57f, 1.0f);
    st.Colors[ImGuiCol_Button] = ImVec4(0, 0, 0, 0);
    st.Colors[ImGuiCol_ButtonHovered] = ImVec4(1, 1, 1, 0.05f);
    st.Colors[ImGuiCol_ButtonActive] = ImVec4(1, 1, 1, 0.11f);
    st.Colors[ImGuiCol_FrameBg] = ImVec4(0, 0, 0, 0);
    st.Colors[ImGuiCol_FrameBgHovered] = ImVec4(1, 1, 1, 0.04f);
    st.Colors[ImGuiCol_FrameBgActive] = ImVec4(1, 1, 1, 0.08f);
    st.Colors[ImGuiCol_Header] = ImVec4(1, 1, 1, 0.06f);
    st.Colors[ImGuiCol_HeaderHovered] = ImVec4(1, 1, 1, 0.10f);
    st.Colors[ImGuiCol_SliderGrab] = HI;
    st.Colors[ImGuiCol_SliderGrabActive] = ImVec4(1, 1, 1, 1);
    st.Colors[ImGuiCol_CheckMark] = HI;
    st.Colors[ImGuiCol_Separator] = LO;
    st.Colors[ImGuiCol_ScrollbarGrab] = MID;
    st.Colors[ImGuiCol_Border] = MID;
    st.FrameBorderSize = 1.0f;
    (void)EDGE;
}

// ── the phone app as a remote ──
// AVA OS answers the same small HTTP API as the bed's own controller
// (GET /api/state, POST /api/config, /api/test, /api/stoptest on port 8080), so
// the iPhone app controls a bed that is wired to this computer: touching a
// section pulses that channel, the tuner plays tones, the sliders move ours.
// It also answers to the name "ava-halo.local", one of the names the app looks for.
#ifndef _WIN32
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/select.h>
#ifdef __APPLE__
#include <dns_sd.h>
#endif
static const char* kRemoteZone[4] = {"outer top left", "inner top left", "inner bottom right", "outer bottom right"};
static const int kRemoteSlices[4][2] = {{4, 7}, {0, 3}, {1, 2}, {5, 6}};
static std::atomic<bool> gRemoteMute{false};
static std::atomic<bool> gRemoteZoneMute[4];
static std::atomic<float> gRemoteZoneLevel[4];
static std::atomic<long long> gRemoteSeenMs{0};
static bool jFind(const std::string& s, const char* key, size_t& pos) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = s.find(k);
    if (p == std::string::npos) return false;
    p = s.find(':', p + k.size());
    if (p == std::string::npos) return false;
    p++;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\t' || s[p] == '\r')) p++;
    pos = p;
    return p < s.size();
}
static bool jNum(const std::string& s, const char* key, double& out) {
    size_t p;
    if (!jFind(s, key, p)) return false;
    char* end = nullptr;
    double v = strtod(s.c_str() + p, &end);
    if (end == s.c_str() + p) return false;
    out = v;
    return true;
}
static bool jBool(const std::string& s, const char* key, bool& out) {
    size_t p;
    if (!jFind(s, key, p)) return false;
    if (s.compare(p, 4, "true") == 0) { out = true; return true; }
    if (s.compare(p, 5, "false") == 0) { out = false; return true; }
    double v; if (jNum(s, key, v)) { out = v != 0; return true; }
    return false;
}
static bool jStr(const std::string& s, const char* key, std::string& out) {
    size_t p;
    if (!jFind(s, key, p) || s[p] != '"') return false;
    size_t e = s.find('"', p + 1);
    if (e == std::string::npos) return false;
    out = s.substr(p + 1, e - p - 1);
    return true;
}
// the {...} that follows a key, and the text with it taken out
static std::string jObj(const std::string& s, const char* key, std::string* rest = nullptr) {
    if (rest) *rest = s;
    size_t p;
    if (!jFind(s, key, p) || s[p] != '{') return "";
    int depth = 0; size_t e = p;
    for (; e < s.size(); e++) { if (s[e] == '{') depth++; else if (s[e] == '}' && --depth == 0) break; }
    if (e >= s.size()) return "";
    if (rest) *rest = s.substr(0, p) + "0" + s.substr(e + 1);
    return s.substr(p, e - p + 1);
}
static int remoteDevChan(int bedCh) {
    if (bedCh < 0 || bedCh > 3) return -1;
    int c = gEngine.params.circChan[kRemoteSlices[bedCh][0]].load();
    return (c >= 0 && c < gOut.activeChannels) ? c : -1;
}
static std::string remoteState() {
    auto& P = gEngine.params;
    double db[4]; bool test[4]; double lvl[4];
    for (int b = 0; b < 4; b++) {
        int c = remoteDevChan(b);
        float pk = (c >= 0 && gOut.running()) ? gOut.chanPeak[c].load() : 0.0f;
        db[b] = pk > 1e-5f ? 20.0 * std::log10((double)pk) : -100.0;
        test[b] = c >= 0 && (gOut.toneLeft[c].load() > 0 || gOut.pingChan.load() == c);
        lvl[b] = gRemoteZoneMute[b].load() ? gRemoteZoneLevel[b].load() : P.circTrim[kRemoteSlices[b][0]].load();
    }
    std::string dev = (gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) ? gDevices[gSelDevice].name : "no output";
    for (char& ch : dev) if (ch == '"' || ch == '\\' || (unsigned char)ch < 32) ch = ' ';
    char host[128] = "this Mac"; gethostname(host, sizeof(host));
    if (char* dot = strchr(host, '.')) *dot = 0;
    for (char* q = host; *q; q++) if (*q == '"' || *q == '\\') *q = ' ';
    char buf[512]; std::string o = "{";
    snprintf(buf, sizeof buf, "\"live\":true,\"sender\":\"%s\",\"bt\":{\"live\":false,\"device\":\"\",\"error\":\"\"},", host); o += buf;
    o += "\"engine\":{\"ok\":true,\"zones\":[";
    for (int b = 0; b < 4; b++) { o += b ? ",\"" : "\""; o += kRemoteZone[b]; o += "\""; }
    o += "],\"level_db\":{";
    for (int b = 0; b < 4; b++) { snprintf(buf, sizeof buf, "%s\"%s\":%.1f", b ? "," : "", kRemoteZone[b], db[b]); o += buf; }
    snprintf(buf, sizeof buf, "}},\"device\":{\"name\":\"%s\",\"outputs\":4,\"error\":\"%s\",\"xruns\":0},", dev.c_str(), gOut.running() ? "" : "output stopped"); o += buf;
    snprintf(buf, sizeof buf, "\"out_db\":[%.1f,%.1f,%.1f,%.1f],\"testing_zones\":[", db[0], db[1], db[2], db[3]); o += buf;
    bool first = true;
    for (int b = 0; b < 4; b++) if (test[b]) { o += first ? "\"" : ",\""; o += kRemoteZone[b]; o += "\""; first = false; }
    o += "],\"testing\":["; first = true;
    for (int b = 0; b < 4; b++) if (test[b]) { snprintf(buf, sizeof buf, "%s%d", first ? "" : ",", b); o += buf; first = false; }
    snprintf(buf, sizeof buf, "],\"cfg\":{\"master\":%.3f,\"mute\":%s,\"bed\":\"circle\",\"vibe\":{\"on\":%s,\"amount\":%.3f,\"tone\":%.3f,\"breath\":%.3f,\"momentum\":%.3f,\"punch\":%.3f,\"club\":%.3f,\"zones\":{",
             gMasterVol, gRemoteMute.load() ? "true" : "false", P.vibOn.load() ? "true" : "false",
             2.0 * P.intensity.load(), P.waveWarmth.load(), P.breath.load(), P.momentum.load(), P.punch.load(), P.club.load()); o += buf;
    for (int b = 0; b < 4; b++) {
        snprintf(buf, sizeof buf, "%s\"%s\":{\"freq\":55,\"level\":%.3f,\"mute\":%s}", b ? "," : "", kRemoteZone[b], lvl[b], gRemoteZoneMute[b].load() ? "true" : "false"); o += buf;
    }
    o += "}}}}";
    return o;
}
static void remoteConfig(const std::string& body) {
    auto& P = gEngine.params;
    std::string top, vtop;
    std::string vibe = jObj(body, "vibe", &top);
    std::string zones = jObj(vibe, "zones", &vtop);
    double v; bool b;
    if (jNum(top, "master", v)) { gMasterVol = (float)std::min(1.0, std::max(0.0, v)); if (!gRemoteMute.load()) P.masterVolume.store(gMasterVol); }
    if (jBool(top, "mute", b)) { gRemoteMute.store(b); P.masterVolume.store(b ? 0.0f : gMasterVol); }
    if (!vibe.empty()) {
        if (jBool(vtop, "on", b)) P.vibOn.store(b ? 1 : 0);
        if (jNum(vtop, "amount", v)) P.intensity.store((float)std::min(1.0, std::max(0.0, v / 2.0)));
        if (jNum(vtop, "tone", v)) P.waveWarmth.store((float)std::min(1.0, std::max(0.0, v)));
        if (jNum(vtop, "breath", v)) P.breath.store((float)std::min(1.0, std::max(0.0, v)));
        if (jNum(vtop, "momentum", v)) P.momentum.store((float)std::min(1.0, std::max(0.0, v)));
        if (jNum(vtop, "smooth", v)) P.clubSmooth.store((float)std::min(1.0, std::max(0.0, v)));
        if (jNum(vtop, "lead", v)) P.clubLeadMs.store((float)std::min(250.0, std::max(-1.0, v)));
        if (jNum(vtop, "club", v)) P.club.store((float)std::min(1.0, std::max(0.0, v)));
        if (jNum(vtop, "punch", v)) P.punch.store((float)std::min(1.0, std::max(0.0, v)));
    }
    for (int z = 0; z < 4 && !zones.empty(); z++) {
        std::string zo = jObj(zones, kRemoteZone[z]);
        if (zo.empty()) continue;
        const int k0 = kRemoteSlices[z][0], k1 = kRemoteSlices[z][1];
        if (jNum(zo, "level", v)) {
            float l = (float)std::min(1.0, std::max(0.0, v));
            gRemoteZoneLevel[z].store(l);
            if (!gRemoteZoneMute[z].load()) { P.circTrim[k0].store(l); P.circTrim[k1].store(l); }
        }
        if (jBool(zo, "mute", b)) {
            if (b && !gRemoteZoneMute[z].load()) gRemoteZoneLevel[z].store(P.circTrim[k0].load());
            gRemoteZoneMute[z].store(b);
            float l = b ? 0.0f : gRemoteZoneLevel[z].load();
            P.circTrim[k0].store(l); P.circTrim[k1].store(l);
        }
    }
}
static void remoteTest(const std::string& body) {
    double secs = 2.0, hz = 55.0, out = -1;
    jNum(body, "seconds", secs); jNum(body, "freq", hz);
    std::string zone; int bedCh = -1;
    if (jStr(body, "zone", zone)) { for (int z = 0; z < 4; z++) if (zone == kRemoteZone[z]) bedCh = z; }
    else if (jNum(body, "out", out)) bedCh = (int)out;
    double dev = -1;
    if (jNum(body, "dev", dev)) {          // diagnostics: a raw device output, 0-based
        int dc = (int)dev;
        fprintf(stderr, "[remote] tone device channel %d, %.0f Hz, %.1f s\n", dc + 1, hz, secs);
        if (dc >= 0 && dc < gOut.activeChannels) gOut.tone(dc, (float)secs, (float)hz);
        return;
    }
    int c = remoteDevChan(bedCh);
    fprintf(stderr, "[remote] tone bed channel %d -> device channel %d, %.0f Hz, %.1f s\n", bedCh + 1, c + 1, hz, secs);
    if (c >= 0) gOut.tone(c, (float)secs, (float)hz);
}
static void remoteServe(int fd) {
    struct timeval tv = {2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int one = 1;
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    (void)one;
    std::string req; char buf[2048]; size_t hdrEnd = std::string::npos; size_t need = 0;
    while (req.size() < 65536) {
        ssize_t n = recv(fd, buf, sizeof buf, 0);
        if (n <= 0) break;
        req.append(buf, (size_t)n);
        if (hdrEnd == std::string::npos) {
            hdrEnd = req.find("\r\n\r\n");
            if (hdrEnd != std::string::npos) {
                std::string h = req.substr(0, hdrEnd);
                for (char& ch : h) ch = (char)tolower((unsigned char)ch);
                size_t cl = h.find("content-length:");
                need = cl == std::string::npos ? 0 : (size_t)atoi(h.c_str() + cl + 15);
            }
        }
        if (hdrEnd != std::string::npos && req.size() >= hdrEnd + 4 + need) break;
    }
    if (hdrEnd == std::string::npos) return;
    std::string body = req.substr(hdrEnd + 4);
    std::string line = req.substr(0, req.find("\r\n"));
    std::string out = "{\"ok\":true}"; const char* status = "200 OK";
    if (!gCircleBed && line.find("/api/") != std::string::npos) { out = "{\"error\":\"AVA OS is not set to the circle bed\"}"; status = "503 Service Unavailable"; }
    else if (line.compare(0, 14, "GET /api/state") == 0) out = remoteState();
    else if (line.compare(0, 14, "GET /api/debug") == 0) {
        auto& P = gEngine.params; char b[1100];
        snprintf(b, sizeof b, "{\"raw\":%.4f,\"low\":%.4f,\"thresh\":%.4f,\"floor\":%.4f,\"openAt\":%.4f,\"mode\":%d,\"vibOn\":%d,\"listen\":%d,\"inputOn\":%d,\"inPeak\":%.4f,\"inGate\":%.2f,"
                 "\"padGate\":[%d,%d,%d,%d,%d],\"drone\":[%d,%d,%d,%d,%d],\"meter\":[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f],"
                 "\"chan\":[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f],\"master\":%.2f,\"humHz\":%.0f,\"total\":%.5f,\"hz50\":%.5f,\"hz60\":%.5f,\"hz100\":%.5f,\"hz120\":%.5f,\"hz180\":%.5f,\"hz240\":%.5f,\"hz75\":%.5f,\"hz90\":%.5f}",
                 gIn.rawPeakDbg.load(), gIn.lowPeakDbg.load(), gIn.gateThresh.load(), gIn.floorDbg.load(), gIn.openAtDbg.load(),
                 P.engineMode.load(), P.vibOn.load(), gListenOn.load() ? 1 : 0, gInOn ? 1 : 0, gIn.peak.load(), gIn.gateOpen.load(),
                 P.padGate[0].load(), P.padGate[1].load(), P.padGate[2].load(), P.padGate[3].load(), P.padGate[4].load(),
                 (int)gTuneDrone[0], (int)gTuneDrone[1], (int)gTuneDrone[2], (int)gTuneDrone[3], (int)gTuneDrone[4],
                 gEngine.meter[0].load(), gEngine.meter[1].load(), gEngine.meter[2].load(), gEngine.meter[3].load(), gEngine.meter[4].load(), gEngine.meter[5].load(), gEngine.meter[6].load(),
                 gOut.chanPeak[0].load(), gOut.chanPeak[1].load(), gOut.chanPeak[2].load(), gOut.chanPeak[3].load(), gOut.chanPeak[4].load(), gOut.chanPeak[5].load(),
                 P.masterVolume.load(), gIn.humHz.load(), gIn.totalDbg.load(), gIn.humDbg[0].load(), gIn.humDbg[1].load(), gIn.humDbg[2].load(), gIn.humDbg[3].load(),
                 gIn.humDbg[4].load(), gIn.humDbg[5].load(), gIn.humDbg[6].load(), gIn.humDbg[7].load());
        out = b;
        out.pop_back(); out += ",\"inputs\":[";
        for (int k = 0; k < 16 && k < gIn.deviceChannels; k++) { char t[24]; snprintf(t, sizeof t, "%s%.5f", k ? "," : "", gIn.chRmsDbg[k].load()); out += t; }
        out += "]"; { char t[80]; snprintf(t, sizeof t, ",\"clubHits\":%d,\"bpm\":%.1f}", gOut.clubHits.load(), gOut.clubBpm.load()); out += t; }
    }
    else if (line.compare(0, 14, "POST /api/gate") == 0) { double t; if (jNum(body, "thresh", t)) gIn.gateThresh.store((float)std::min(0.5, std::max(0.0, t))); }
    else if (line.compare(0, 13, "POST /api/mic") == 0) { double t; if (jNum(body, "on", t)) gRemoteMicWant.store(t > 0.5 ? 1 : 0); else gRemoteMicWant.store(body.find("true") != std::string::npos ? 1 : 0); }
    else if (line.compare(0, 15, "POST /api/input") == 0) { double t; if (jNum(body, "ch", t)) { int c = (int)std::min(16.0, std::max(1.0, t)) - 1; gIn.chanL.store(c); gIn.chanR.store(c); } }
    else if (line.compare(0, 13, "POST /api/hum") == 0) { double t; if (jNum(body, "hz", t)) gIn.humHz.store((float)(t < 20.0 ? 0.0 : std::min(70.0, t))); }
    else if (line.compare(0, 15, "POST /api/panic") == 0) {     // everything held lets go
        for (int z = 0; z < NZONES; z++) { gEngine.params.padGate[z].store(0); gTuneDrone[z] = false; }
        gOut.stopTones();
    }
    else if (line.compare(0, 16, "POST /api/config") == 0) remoteConfig(body);
    else if (line.compare(0, 18, "POST /api/stoptest") == 0) gOut.stopTones();
    else if (line.compare(0, 14, "POST /api/test") == 0) remoteTest(body);
    else { out = "{\"error\":\"not found\"}"; status = "404 Not Found"; }
    {
        using namespace std::chrono;
        long long now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        if (now - gRemoteSeenMs.exchange(now) > 5000) fprintf(stderr, "[remote] a phone is connected\n");
    }
    char head[256];
    int hn = snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n", status, out.size());
    send(fd, head, (size_t)hn, 0);
    send(fd, out.data(), out.size(), 0);
}
static uint32_t remoteLocalIP() {          // this computer's address on the local network (network byte order)
    uint32_t ip = 0;
    struct ifaddrs* ifs = nullptr;
    if (getifaddrs(&ifs) != 0) return 0;
    for (struct ifaddrs* i = ifs; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        if (!(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_BROADCAST)) continue;
        uint32_t a = ((struct sockaddr_in*)i->ifa_addr)->sin_addr.s_addr;
        if ((ntohl(a) >> 16) == 0xA9FE) continue;                 // self-assigned
        if (!ip || strncmp(i->ifa_name, "en0", 3) == 0) ip = a;
    }
    freeifaddrs(ifs);
    return ip;
}
#ifdef __APPLE__
static void remoteNameReply(DNSServiceRef, DNSRecordRef, DNSServiceFlags, DNSServiceErrorType err, void*) {
    if (err) fprintf(stderr, "[remote] the name ava-halo.local is taken on this network (%d)\n", (int)err);
    else fprintf(stderr, "[remote] answering as ava-halo.local\n");
}
#endif
static void startRemote() {
    std::thread([] {
        int s = socket(AF_INET, SOCK_STREAM, 0);
        int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        struct sockaddr_in a; memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(8080);
        if (s < 0 || bind(s, (struct sockaddr*)&a, sizeof a) != 0 || listen(s, 8) != 0) {
            fprintf(stderr, "[remote] port 8080 is in use: the phone app cannot reach AVA OS\n");
            if (s >= 0) close(s);
            return;
        }
        fprintf(stderr, "[remote] listening for the phone app on port 8080\n");
        for (;;) {
            int c = accept(s, nullptr, nullptr);
            if (c < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }
            remoteServe(c);
            close(c);
        }
    }).detach();
#ifdef __APPLE__
    std::thread([] {
        DNSServiceRef ref = nullptr; uint32_t cur = 0;
        for (;;) {
            uint32_t ip = remoteLocalIP();
            if (ip != cur) {
                if (ref) { DNSServiceRefDeallocate(ref); ref = nullptr; }
                cur = ip;
                if (ip && DNSServiceCreateConnection(&ref) == kDNSServiceErr_NoError) {
                    DNSRecordRef rec = nullptr;
                    DNSServiceRegisterRecord(ref, &rec, kDNSServiceFlagsUnique, 0, "ava-halo.local", kDNSServiceType_A,
                                             kDNSServiceClass_IN, 4, &ip, 120, remoteNameReply, nullptr);
                }
            }
            if (ref) {
                int fd = DNSServiceRefSockFD(ref);
                fd_set rs; FD_ZERO(&rs); FD_SET(fd, &rs);
                struct timeval tv = {5, 0};
                if (select(fd + 1, &rs, nullptr, nullptr, &tv) > 0) {
                    if (DNSServiceProcessResult(ref) != kDNSServiceErr_NoError) { DNSServiceRefDeallocate(ref); ref = nullptr; cur = 0; }
                }
            } else std::this_thread::sleep_for(std::chrono::seconds(5));
        }
    }).detach();
#endif
}
#else
static void startRemote() {}
#endif

int main(int argc, char** argv) {
#if defined(__APPLE__) && defined(__arm64__)
    if (argc > 1 && std::strcmp(argv[1], "--mrt3test") == 0) return runMrt3Test(argc > 2 && std::strcmp(argv[2], "--long") == 0);
#endif
    if (argc > 1 && std::strcmp(argv[1], "--selftest") == 0) return runSelfTest();
    if (argc > 2 && std::strcmp(argv[1], "--routetest") == 0) return runRouteTest(argv[2]);
    if (argc > 2 && std::strcmp(argv[1], "--ping") == 0) return runPing(argc - 2, argv + 2);
    if (argc > 1 && std::strcmp(argv[1], "--bedtest") == 0) return runBedTest(argc > 2 ? argv[2] : nullptr);
    if (argc > 1 && std::strcmp(argv[1], "--stereotest") == 0) return runStereoTest();
    if (argc > 1 && std::strcmp(argv[1], "--intest") == 0) return runInputTest(argc > 2 ? argv[2] : nullptr);
    if (argc > 1 && std::strcmp(argv[1], "--padtest") == 0) return runPadTest();
    if (argc > 1 && std::strcmp(argv[1], "--airtest") == 0) return runAirTest();
    if (argc > 1 && std::strcmp(argv[1], "--soundtest") == 0) return runSoundTest();
    if (argc > 1 && std::strcmp(argv[1], "--splittest") == 0) return runSplitTest(argc > 2 ? argv[2] : nullptr);
    if (argc > 1 && std::strcmp(argv[1], "--shadertest") == 0) return runShaderTest();
    if (argc > 1 && std::strcmp(argv[1], "--apptaptest") == 0) return runAppTapTest(argc > 2 ? argv[2] : "com.spotify.client", argc > 3 ? (float)atof(argv[3]) : 8.0f);

    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    int winW = 1500, winH = 860; if (const char* e = getenv("AVA_WIN")) sscanf(e, "%d,%d", &winW, &winH);      // screenshots at another size
    static const bool silentTest = getenv("AVA_PULL") != nullptr;      // a test run stays behind and is deaf to the keyboard and the mouse: whoever is at the computer cannot press pause in it
    if (silentTest) { gMagenta.noSave = true; glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE); glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE); }
    GLFWwindow* win = glfwCreateWindow(winW, winH, "AVA OS", nullptr, nullptr);
    // drop a set folder (or one of its stems) anywhere on the window to load it
    glfwSetDropCallback(win, [](GLFWwindow*, int count, const char** paths) {
        if (count < 1) return;
        if (gMode == 2 && gArtifactTab == 3 && gMagenta.state() == MagentaSrc::Ready && !std::filesystem::is_directory(paths[0])) {
            if (gMagenta.mrt3()) { gMagRecMsg = "MRT3 uses LIVE > FOLLOW for audio input. File continuation needs MRT2."; return; }
            gMagenta.continueFromFile(paths[0]);      // Create: the music carries on from the dropped track
            return;
        }
        if (gPlayer.load(paths[0])) { gPlayerMsg = "loaded " + gPlayer.name; gMode = 0; gPlayOpen = true; }
        else gPlayerMsg = gPlayer.lastError;
    });
    glfwMakeContextCurrent(win);
    glplatInit(); // no-op on macOS; loads GL entry points on Windows
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    static ImFontGlyphRangesBuilder grb;
    static ImVector<ImWchar> granges;
    grb.AddRanges(io.Fonts->GetGlyphRangesDefault());
    grb.AddRanges(io.Fonts->GetGlyphRangesGreek());
    grb.BuildRanges(&granges);
    // Coolvetica rides in the bundle (Resources); Helvetica if it's missing
    std::string fontPath = "/System/Library/Fonts/Helvetica.ttc";
    {
#ifdef __APPLE__
        char exe[2048]; uint32_t sz = sizeof(exe);
        if (_NSGetExecutablePath(exe, &sz) == 0) {
            std::string cand = std::string(dirname(exe)) + "/../Resources/Coolvetica.ttf";
            struct stat st{};
            if (stat(cand.c_str(), &st) == 0) fontPath = cand;
#ifdef AVA_ASSETS_DIR
            else if (stat(AVA_ASSETS_DIR "/Coolvetica.ttf", &st) == 0) fontPath = AVA_ASSETS_DIR "/Coolvetica.ttf";
#endif
        }
#endif
    }
    const bool coolvetica = fontPath.find("Coolvetica") != std::string::npos;
    // Glyphs are drawn at the screen's real pixel density. On a Retina display
    // a point is two pixels; an atlas drawn at one pixel per point is stretched
    // to twice its size on the way to the screen, which is what made the type
    // soft next to native apps. (Windows scales the window itself, so there
    // the atlas is already 1:1.)
    ImFontConfig fcfg;
#ifdef __APPLE__
    {
        float dens = 1.0f, xs = 1.0f, ys = 1.0f;
        glfwGetWindowContentScale(win, &xs, &ys);
        dens = std::max(dens, xs);
        int nmon = 0;
        if (GLFWmonitor** mons = glfwGetMonitors(&nmon))
            for (int i = 0; i < nmon; i++) { glfwGetMonitorContentScale(mons[i], &xs, &ys); dens = std::max(dens, xs); }
        fcfg.RasterizerDensity = std::min(dens, 3.0f);
    }
#endif
    // Coolvetica runs small and tight for its size: a touch larger than Helvetica was
    ImFont* fontM = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), coolvetica ? 17.0f : 15.0f, &fcfg, granges.Data);
    if (!fontM) io.Fonts->AddFontDefault();
    gFontSmall = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), coolvetica ? 13.5f : 12.0f, &fcfg, granges.Data);
    gFontBig = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 26.0f, &fcfg, io.Fonts->GetGlyphRangesDefault());
    ImGui_ImplGlfw_InitForOpenGL(win, !silentTest);
    ImGui_ImplOpenGL3_Init("#version 150");

    if (FILE* f = fopen(appSupportFile("ui_hairline.txt").c_str(), "r")) { int v = 0; if (fscanf(f, "%d", &v) == 1) gUiHairline = v == 1; fclose(f); }
    applyUiStyle();

    gEngine.init();
    gRing.init(48000); // 1 s
    gOut.player = &gPlayer;
    gOut.bed = &gBed;
    gOut.omni = &gOmni; loadOmni();
    gOut.orbits = &gOrb; loadOrbits();
    gOut.genRead = MagentaSrc::readCb;
    gOut.genCtx = &gMagenta; gOut.chan = gMagenta.nature.feel = &gChanFeel;
    gOut.jam = &gJam;
    loadJames();
    gMagenta.mic = &gJam;
    gOut.rec = &gRec;
#ifdef __APPLE__
    modelPrefAtLaunch();
    { std::string d = appSupportFile("magenta"); mkdir(d.c_str(), 0755); gMagenta.setDirs(d); }
#endif
    loadLive();
    canvasLoad();
    if (gMagenta.mrt3()) gFollow = false; // opt into audio guidance each launch
    gMagenta.load(); gMagenta.infl = 0;      // a song that steered another day does not steer today: turn it on again in the tools
    loadMagMidi();
    loadPiece(); if (gMood == kNature) { gMagenta.nature.on.store(true); gMagenta.nature.load(natureDir()); }
    gDevices = listOutputDevices();
    { std::lock_guard<std::mutex> lk(gDevMx); gDevScan = gDevices; }
    startDeviceScanner();
    // AVA_SHOT=<file.ppm>: draw the interface for a moment, save the frame and
    // quit. Nothing audible is started (no tap, no audio, no MIDI, no remote),
    // so it can run beside a live AVA OS.
    const char* shotPath = getenv("AVA_SHOT");
    if (shotPath) gMagenta.noSave = true;      // a screenshot run never writes the piece (its hooks move the view, and the piece is saved on the way out)
    if (!shotPath) startRemote();
    // default: first device with >=7 out channels (the interface); otherwise
    // the OS default output — on a laptop the tap mutes the music apps, so we
    // must be on the device the person is listening to or the music vanishes
    for (int i = 0; i < (int)gDevices.size(); i++)
        if (gDevices[i].channels >= 7 && gDevices[i].id != air::kDeviceId) { gSelDevice = i; break; }   // the bed over Wi-Fi is never picked for you
    if (gSelDevice < 0) {
        unsigned def = defaultOutputDevice();
        for (int i = 0; i < (int)gDevices.size(); i++)
            if (def && gDevices[i].id == def) { gSelDevice = i; break; }
    }
    if (gSelDevice < 0 && !gDevices.empty()) gSelDevice = 0;
    loadIO();
    if (const char* o = getenv("AVA_OUT")) {   // automation: output device by name
        // the bed over Wi-Fi announces itself once a second, so it may not be
        // in the first listing: look again for a few seconds
        bool hit = false;
        for (int tries = 0; tries < 8 && !hit; tries++) {
            for (int i = 0; i < (int)gDevices.size(); i++)
                if (gDevices[i].name.find(o) != std::string::npos) { gSelDevice = i; hit = true; break; }
            if (!hit) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                gDevices = listOutputDevices();
                std::lock_guard<std::mutex> lk(gDevMx); gDevScan = gDevices;
            }
        }
    }
    applyPreset(kTabPreset[0]);
    // screenshot / automation hooks: start on a given mode + artifact sub-tab
    if (const char* m = getenv("AVA_MODE")) gMode = std::min(std::max(atoi(m), 0), 4);
    if (const char* t = getenv("AVA_OMNI_RING")) gOmRing = std::min(4, std::max(-1, atoi(t)));
    if (const char* t = getenv("AVA_ARTIFACT_TAB")) gArtifactTab = std::min(std::max(atoi(t), 0), 3);
    if (const char* t = getenv("AVA_VISUAL_TAB")) gVisualTab = std::min(std::max(atoi(t), 0), 1);
    if (getenv("AVA_SETTINGS")) gShowHealth = true;
    if (const char* t = getenv("AVA_CREATE_SHAPE")) gShapeOpen = atoi(t);
    if (getenv("AVA_CREATE_BUILD")) gBuildOpen = true;
    if (const char* t = getenv("AVA_FEEL")) { gMagenta.noSave = true; gMagenta.feel = true; gMagenta.feelTurn = (float)atof(t) * 0.01745329f; }   // AVA_FEEL=<turn in degrees>: FEEL on for a screenshot, nothing saved
    if (const char* t = getenv("AVA_SH_VIEW")) gShView = std::min(2, std::max(0, atoi(t)));
    if (const char* t = getenv("AVA_CREATE_RIGHT")) gCreateRight = std::min(2, std::max(0, atoi(t)));
    if (getenv("AVA_MINI")) setMini(win, true);
    if (const char* vp = getenv("AVA_VIDEO")) { loadVids(); const int i = vidAdd(vp); if (i >= 0) vidChoose(i); else fprintf(stderr, "[video] %s\n", gVidErr.c_str()); }
    if (const char* sh = getenv("AVA_SHADER")) { gShaders.loadLibrary(shaderLibraryDir()); gShaders.load(atoi(sh)); }
    signal(SIGTERM, onQuitSignal);
    signal(SIGINT, onQuitSignal);
    // AVA only takes the music over when it otherwise would not reach the
    // bed's interface: the interface is selected but the Mac is playing
    // through something else. If the interface already is the Mac's output,
    // or there is no interface, AVA just listens like a speaker would.
    {
        bool iface = gSelDevice >= 0 && gSelDevice < (int)gDevices.size() && gDevices[gSelDevice].channels >= 7;
        bool ifaceIsDefault = iface && defaultOutputDevice() == gDevices[gSelDevice].id;
        if (!shotPath) setTakeOver(iface && !ifaceIsDefault);
    }
    loadListen();
    loadSpotifyOnly();
    if (!shotPath) spotifyStart();
    loadBed();
    loadRouting();
    loadTransducerOnStereo();
    if (!shotPath) {
    startTapAsync();
    startAudio(); // live on launch
    }
    if (const char* m = getenv("AVA_MIC")) {   // automation: mic on (a name picks that input)
        for (auto& d : listInputDevices()) if (d.name.find(m) != std::string::npos) { gMicDevId = d.id; break; }
        setMic(true);
    }
#ifdef __APPLE__
    loadMidiPrefs(); // MIDI in/out switches + ignored devices (before connecting)
    if (!shotPath) gMidi.start(); // any pad controller auto-connects (2 s hot-plug rescan)
    if (gOutOn && !shotPath) gMidiOut.start(); // publish the "AVA OS Octagon" virtual MIDI source
#endif
    for (auto& row : gOutCcLast) for (int& v : row) v = -1;
    loadTunerState();
    loadDeletedShaders();
    loadLayerFx();
    loadSweep();
    loadMicFx();
    loadMicChoice();

    // shader background library — bundled copy first, dev checkout as fallback
    gShaders.loadLibrary(shaderLibraryDir());
    gShaderT0 = glfwGetTime();

    while (!glfwWindowShouldClose(win) && !gQuit.load()) {
        glfwPollEvents();
        followSpotifyTap();

        // Escape: close the projector output first, else leave fullscreen
        {
            static bool escPrev = false;
            bool esc = glfwGetKey(win, GLFW_KEY_ESCAPE) == GLFW_PRESS;
            for (auto* e : gExtWins) esc |= glfwGetKey(e, GLFW_KEY_ESCAPE) == GLFW_PRESS;
            bool popupOpen = ImGui::GetCurrentContext() &&
                             ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId |
                                                        ImGuiPopupFlags_AnyPopupLevel);
            if (esc && !escPrev && !popupOpen) {
                bool anyDrone = false;
                for (int z = 0; z < NZONES; z++) anyDrone |= gTuneDrone[z];
                if (anyDrone) {
                    for (int z = 0; z < NZONES; z++) setDrone(z, false);
                } else if (gMini) {
                    setMini(win, false);
                } else if (!gExtWins.empty()) {
                    closeProjectors(win);
                } else if (macWindowIsFullscreen(win)) {
                    macWindowExitFullscreen(win);
                }
            }
            escPrev = esc;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        if (silentTest) {
            static const char* script = getenv("AVA_MOUSE"); bool moved = false;      // tests: a hand of its own, "seconds,x,y,down;..."
            if (script) { float pt = 0, px = 0, py = 0; int pd = 0; const float now = (float)glfwGetTime(); std::string all = script; for (size_t i = 0; i < all.size();) { const size_t j = std::min(all.find(';', i), all.size()); float t, x, y; int d; if (sscanf(all.c_str() + i, "%f,%f,%f,%d", &t, &x, &y, &d) == 4) { if (now < t) { if (pt > 0) { const float u = (now - pt) / std::max(0.01f, t - pt); px += (x - px) * u; py += (y - py) * u; } break; } pt = t; px = x; py = y; pd = d; } i = j + 1; } if (pt > 0) { ImGui::GetIO().AddMousePosEvent(px, py); ImGui::GetIO().AddMouseButtonEvent(0, pd != 0); moved = true; } }
            if (script) { static int sec = -1; if ((int)(glfwGetTime() * 5) != sec) { sec = (int)(glfwGetTime() * 5); const auto& q = ImGui::GetIO(); if (q.MouseDown[0]) fprintf(stderr, "\n[hand] t %.1f at %.0f %.0f down\n", glfwGetTime(), q.MousePos.x, q.MousePos.y); } }
            if (!moved) ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
        if (static const char* drag = getenv("AVA_CANVAS_DRAG"); drag && getenv("AVA_SHOT")) {      // screenshots: a hand on the mouse. x,y,dx,dy: press at x,y, move by dx,dy over 10 frames, let go
            static int f = 0; float x, y, dx, dy; if (++f > 14 && sscanf(drag, "%f,%f,%f,%f", &x, &y, &dx, &dy) == 4) { const float u = std::min(1.0f, std::max(0.0f, (f - 18) / 10.0f)); ImGui::GetIO().AddMousePosEvent(x + dx * u, y + dy * u); if (f == 17) ImGui::GetIO().AddMouseButtonEvent(0, true); if (f == 29) ImGui::GetIO().AddMouseButtonEvent(0, false); static const int again = getenv("AVA_CLICK2") ? atoi(getenv("AVA_CLICK2")) : 0; if (again && (f == 29 + again || f == 33 + again)) ImGui::GetIO().AddMouseButtonEvent(0, f == 29 + again); }      // AVA_CLICK2=n: a second click n frames later
        }
        if (static const char* key = getenv("AVA_KEY"); key && getenv("AVA_SHOT")) {      // tests: r = right arrow, l = left, e = Return, one every six frames
            static int f = 0; const int q = ++f - 18; if (q >= 0 && q / 6 < (int)strlen(key) && (q % 6 == 0 || q % 6 == 3)) { const char c = key[q / 6]; ImGui::GetIO().AddKeyEvent(c == 'r' ? ImGuiKey_RightArrow : c == 'l' ? ImGuiKey_LeftArrow : ImGuiKey_Enter, q % 6 == 0); }
        }
        ImGui::NewFrame();
        { int w = gRemoteMicWant.exchange(-1); if (w >= 0) setMic(w == 1); }

        processMidi(glfwGetTime(), ImGui::GetIO().DeltaTime);
        magentaTick(ImGui::GetIO().DeltaTime);
        keyboardLauncher();
        omTick(); obTick();
        // screenshots: the planets move with no device open (AVA_ORBIT_DEMO=1)
        if (static const bool demo = getenv("AVA_ORBIT_DEMO") && getenv("AVA_SHOT"); demo) { gOrb.run = true; static float b[7][800]; memset(b, 0, sizeof b); float* zz[5] = {b[2], b[3], b[4], b[5], b[6]}; gOrb.render(b[0], b[1], zz, 800); }
        // screenshots: the lights travel with no device open (AVA_OMNI_DEMO=1)
        if (static const bool demo = getenv("AVA_OMNI_DEMO") && getenv("AVA_SHOT"); demo) { gOmni.orbit.store(atoi(getenv("AVA_OMNI_DEMO")) == 1); static float b[7][800]; memset(b, 0, sizeof b); float* zz[5] = {b[2], b[3], b[4], b[5], b[6]}; gOmni.render(b[0], b[1], zz, 800); }
        { static double tIn = 0; double tn = glfwGetTime();
          static float inPkMax = 0; inPkMax = std::max(inPkMax, gIn.peak.load());   // hold the 2 s max: speech is gone by the time a sample lands
          if (gIn.running() && tn - tIn > 2.0) { tIn = tn;
            if (inPkMax > 0.01f) fprintf(stderr, "[input] peak %.2f\n", inPkMax); inPkMax = 0; if (gOut.linkOn.load()) fprintf(stderr, "[james] Audio Link level %.3f\n", gOut.linkPeak.load()); } }

        // TEST ALL sweep: when the current zone's pulse ends, fire the next,
        // so each amp/transducer can be verified by feel in order
        if (gSweepZone >= 0 && gTestPulse[gSweepZone] <= 0.0f) {
            gSweepZone++;
            if (gSweepZone >= NZONES) gSweepZone = -1;
            else fireZonePulse(gSweepZone);
        }
        // hot-plug: if the bed's interface appears while we are on a stereo
        // device (it was plugged in after launch), move to it — otherwise the
        // bed silently never moves and the music plays from the laptop
        {
            static int seenGen = 0;
            int gen = gDevScanGen.load();
            bool onStereo = gSelDevice < 0 || gSelDevice >= (int)gDevices.size() || gDevices[gSelDevice].channels < 7;
            if (onStereo && gen != seenGen && gAudioBusy.load() == 0) {
                seenGen = gen;
                auto devs = devicesSnapshot();
                for (int i = 0; i < (int)devs.size(); i++)
                    if (devs[i].channels >= 7 && devs[i].id != air::kDeviceId) {
                        gDevices = devs;
                        gSelDevice = i;
                        fprintf(stderr, "[output] interface appeared: %s — switching\n", devs[i].name.c_str());
                        setTakeOver(defaultOutputDevice() != devs[i].id);
                        restartAudioAsync();
                        break;
                    }
            }
        }
        // remember when each interface channel last carried real signal
        {
            double tnow = glfwGetTime();
            for (int c = 0; c < OutputUnit::kMaxCh; c++)
                if (gOut.chanPeak[c].load() > 0.004f) gChanLastLive[c] = tnow;
        }

        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);
        ImGui::Begin("##root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoBackground);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float W_ = vp->Size.x, H_ = vp->Size.y;
        if (gMini) {
            drawMiniFrame(win, dl, vp);
        } else {

        // ── header: the floaters, alive on the music, + name ──
        drawFloatersMark(dl, ImVec2(44, 42), 20.0f);
        dl->AddText(ImVec2(74, 32), W(0.95f), "AVA OS");

        if (gShowHealth) {
            double tnow = glfwGetTime();
            // presence check every 2 s: is the selected interface still on USB?
            if (tnow - gHealthScanT > 2.0) {
                gHealthScanT = tnow;
                gDevPresent = false;
                if (gSelDevice >= 0 && gSelDevice < (int)gDevices.size())
                    for (auto& d : devicesSnapshot())
                        if (d.id == gDevices[gSelDevice].id) { gDevPresent = true; break; }
            }
            // Settings takes over the whole right card: same rounded card,
            // same place, its own header row with a close ×, scrolls inside
            {
                float rW = std::min(700.0f, W_ * 0.46f), lW = W_ - rW;
                ImGui::SetNextWindowPos(ImVec2(lW - 6, 18), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(rW - 18, H_ - 36), ImGuiCond_Always);
            }
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 22.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 20));   // x kept small: the rows use absolute SameLine offsets
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(16 / 255.0f, 16 / 255.0f, 18 / 255.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 0.07f));
            bool settingsOpen = ImGui::Begin("SETTINGS", nullptr,
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                 ImGuiWindowFlags_NoScrollbar);   // the stock bar poked out of the rounded corner; scrollEdgeFade draws the position
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);
            if (settingsOpen) {
                ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
                ImDrawList* hdl = ImGui::GetWindowDrawList();
                {
                    // header: SETTINGS · ×
                    ImVec2 hp = ImGui::GetCursorScreenPos();
                    float hw = ImGui::GetContentRegionAvail().x;
                    ImGui::Dummy(ImVec2(hw, 30));
                    hdl->AddText(ImVec2(hp.x, hp.y + 4), W(0.95f), "SETTINGS");
                    ImVec2 xc(hp.x + hw - 12, hp.y + 13);
                    ImGui::SetCursorScreenPos(ImVec2(xc.x - 12, xc.y - 12));
                    if (ImGui::InvisibleButton("##closeSettings", ImVec2(24, 24))) gShowHealth = false;
                    bool xh = ImGui::IsItemHovered();
                    if (xh) hdl->AddCircleFilled(xc, 12, W(0.08f), 24);
                    hdl->AddLine(ImVec2(xc.x - 4.5f, xc.y - 4.5f), ImVec2(xc.x + 4.5f, xc.y + 4.5f), W(xh ? 0.95f : 0.5f), 1.5f);
                    hdl->AddLine(ImVec2(xc.x - 4.5f, xc.y + 4.5f), ImVec2(xc.x + 4.5f, xc.y - 4.5f), W(xh ? 0.95f : 0.5f), 1.5f);
                    ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + 34));
                }
                bool devOk = gSelDevice >= 0 && gSelDevice < (int)gDevices.size();
                // sections are rounded cards: the card's background is drawn
                // behind the section once its height is known (channel 0)
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 5));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 7));
                hdl->ChannelsSplit(2);
                hdl->ChannelsSetCurrent(1);
                static ImVec2 cardP0;
                static bool cardOpen = false;
                const float cardPad = 8, cardRight = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x - 12;
                auto endCard = [&]() {
                    if (!cardOpen) return;
                    ImVec2 e = ImGui::GetCursorScreenPos();
                    hdl->ChannelsSetCurrent(0);
                    hdl->AddRectFilled(ImVec2(cardP0.x - cardPad, cardP0.y - 10), ImVec2(cardRight, e.y + 4),
                                       IM_COL32(255, 255, 255, 9), 14);
                    hdl->ChannelsSetCurrent(1);
                    cardOpen = false;
                };
                auto head = [&](const char* t, bool first = false) {
                    endCard();
                    ImGui::Dummy(ImVec2(0, first ? 2 : 16));
                    cardP0 = ImGui::GetCursorScreenPos();
                    cardOpen = true;
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    ImGui::TextDisabled("%s", t);
                    if (gFontSmall) ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0, 4));
                };
                // Every row reads: a label in one column, then its control. A switch
                // carries one quiet line under it saying what it does.
                const float labX = 96;
                auto rowLabel = [&](const char* t) { ImGui::AlignTextToFramePadding(); ImGui::Text("%s", t); ImGui::SameLine(labX); };
                auto note = [&](const char* t) {
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
                    ImGui::TextDisabled("%s", t);
                    if (gFontSmall) ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0, 3));
                };
                // ── BED: which bed this Mac is driving ──
                head("BED", true);
                {
                    rowLabel("Shape");
                    for (int b = 0; b < 2; b++) {
                        bool on = gCircleBed == (b == 1);
                        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
                        if (ImGui::Button(b ? "Circle##bed" : "Octagon##bed", ImVec2(96, 0))) setBed(b == 1);
                        if (on) ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip(b ? "AVA Circle: the round bed, 8 transducers (inner + outer, four quadrants).\nKeeps its own channel wiring."
                                                : "The octagon bed: five body rings, head to feet.");
                        if (!b) ImGui::SameLine();
                    }
                    rowLabel("Interface");
                    if (ImGui::Checkbox("Hairline style", &gUiHairline)) {
                        applyUiStyle();
                        if (FILE* f = fopen(appSupportFile("ui_hairline.txt").c_str(), "w")) { fprintf(f, "%d\n", gUiHairline ? 1 : 0); fclose(f); }
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Controls drawn as fine outlines, after the Hairline bed drawing.");
                    if (gCircleBed) {
                        rowLabel("Layout");
                        for (int b = 0; b < 5; b++) {
                            static const char* nm[5]  = {"Two rings##lay", "Centre disc##lay", "Dots##lay", "Grill##lay", "Hairline##lay"};
                            static const char* tip[5] = {"The bed as a line drawing, seen at an angle: eight cushions on a fluted\nplinth, each lifting clear over its transducer.","The eight sections as a grill of bars: each section's bars\nlight with its transducer.","Inner and outer rings, each split into four.",
                                                         "One round pane in the centre over the four inner transducers,\nwith the four outer quarters around it.",
                                                         "A sunburst of dots: each dot lights with the transducer beneath it."};
                            const int tipOf[5] = {2, 3, 4, 1, 0};
                            bool on = gCircLay == b;
                            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
                            if (ImGui::Button(nm[b], ImVec2(86, 0))) {
                                gCircLay = b;
                                if (FILE* f = fopen(appSupportFile("circle_center.txt").c_str(), "w")) { fprintf(f, "%d\n", gCircLay); fclose(f); }
                            }
                            if (on) ImGui::PopStyleColor();
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip[tipOf[b]]);
                            if (b == 2) ImGui::SetCursorPosX(labX);      // second row of choices
                            else if (b < 4) ImGui::SameLine();
                        }
                        rowLabel("View");
                        if (ImGui::Checkbox("Turn slowly on screen", &gCircSpin)) {
                            if (!gCircSpin) gCircTurn = 0;   // off: back to the straight view
                            if (FILE* f = fopen(appSupportFile("circle_spin.txt").c_str(), "w")) { fprintf(f, "%d\n", gCircSpin ? 1 : 0); fclose(f); }
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The picture only: the wiring and the sound stay put.");
                    }
                }
                // ── OUTPUT: the device, its status, its hardware knob ──
                head("OUTPUT");
                {
                    rowLabel("Device");
                    const char* cur = devOk ? gDevices[gSelDevice].name.c_str() : "No output device";
                    ImGui::SetNextItemWidth(280);
                    if (ImGui::BeginCombo("##setdev", cur)) {
                        for (int i = 0; i < (int)gDevices.size(); i++) {
                            char row[300];
                            snprintf(row, sizeof(row), "%s  ·  %d out", gDevices[i].name.c_str(), gDevices[i].channels);
                            if (ImGui::Selectable(row, i == gSelDevice)) {
                                gSelDevice = i; saveIO();
                                restartAudioAsync();
                            }
                        }
                        if (ImGui::Selectable("Rescan")) gDevices = devicesSnapshot();
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine();
                    if (!devOk) ImGui::TextColored(ImVec4(1, 0.35f, 0.3f, 1), "none");
                    else if (!gDevPresent) ImGui::TextColored(ImVec4(1, 0.35f, 0.3f, 1), "unplugged");
                    else if (!gOut.running()) ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "stopped");
                    else ImGui::TextColored(ImVec4(0.4f, 1, 0.5f, 1), "live");
                    if (devOk) {
                        gHwVolWantId.store(gDevices[gSelDevice].id);
                        float hw = gHwVolScan.load();
                        if (hw >= 0) {
                            rowLabel("Volume");
                            ImGui::Text("%.0f%%", hw * 100.0f);
                            ImGui::SameLine();
                            ImGui::TextDisabled("on the interface");
                            if (hw < 0.999f) {
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Set to max")) maxDeviceHwVolume(gDevices[gSelDevice].id);
                            }
                        }
                    }
                    rowLabel("Check");
                    if (ImGui::Button("Max every level")) maxAllLevels();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("master, music, surround, every ring trim and the interface knob to full");
                    ImGui::SameLine();
                    bool sweeping = gSweepZone >= 0;
                    if (ImGui::Button(sweeping ? "Testing..." : "Test every ring") && !sweeping) {
                        gSweepZone = 0;
                        fireZonePulse(0);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("a pulse through each ring in turn, to feel that all of them work");
                    if (sweeping) {
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(0.55f, 0.92f, 1, 1), "%s", kZoneNames[gSweepZone]);
                    }
                    if (devOk && gDevices[gSelDevice].channels <= 2) {
                        ImGui::Dummy(ImVec2(0, 2));
                        bool tr = gEngine.params.transducerOnStereo.load() != 0;
                        if (ImGui::Checkbox("A transducer is on this output", &tr)) setTransducerOnStereo(tr);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("An amp + transducer on a headphone jack or other stereo output:\n"
                                              "every ring plays through it (keys, pads, the bed), with the ring trims and solo.");
                        note(tr ? "Every ring plays through this stereo output." : "Turn on if an amp and transducer are plugged into this stereo output.");
                    }
                }

                // ── MUSIC: where the music comes from, and who plays it ──
                head("MUSIC");
                {
                    bool on = gListenOn.load();
                    if (ImGui::Checkbox("Follow the music on this Mac", &on)) setListen(on);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Off: AVA stops capturing system audio (Ableton etc.)\nso you can play effects on top without the bed reacting to it");
                    note(!on ? "Not listening. Pads, MIDI and effects play on their own."
                         : gSpotifyOnly ? "The bed moves with Spotify." : "The bed moves with whatever is playing.");
#ifdef __APPLE__
                    {
                        ImGui::BeginDisabled(!on || gTapState.load() == 1);
                        bool so = gSpotifyOnly;
                        if (ImGui::Checkbox("Only Spotify", &so)) setSpotifyOnly(so);
                        ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            ImGui::SetTooltip("On: the bed follows Spotify alone. Calls, notifications\nand every other app are left out of it.");
                        note(!so ? "Every app on this Mac reaches the bed."
                             : gTap.waiting.load() ? "Waiting for Spotify to play."
                             : "Only Spotify reaches the bed.");
                    }
#endif
                    bool to = gTakeOver;
                    if (ImGui::Checkbox("AVA plays the music", &to)) setTakeOver(to);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip(to ? "On: other apps are silenced and AVA plays the music itself through its music\n"
                                               "channels, in step with the bed (the temple interface setup)."
                                             : "Off: AVA only listens. Your music plays exactly as before and AVA adds the bed.");
                    note(to ? "Other apps are silenced. AVA plays it through its music channels, in step with the bed."
                            : "Your music plays as before. AVA only adds the bed.");
                }
                head("CHANNELS");
                int nch = gOut.running()
                              ? gOut.activeChannels
                              : (devOk ? std::min(gDevices[gSelDevice].channels,
                                                  (int)OutputUnit::kMaxCh)
                                       : 0);
                int musicL = gEngine.params.musicChanL.load();
                int surrL = gEngine.params.surrChanL.load();
                if (gCircleBed) {
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    char sl[64]; snprintf(sl, sizeof sl, gChanShowAll ? "Only the bed's channels" : "Show all %d channels", nch);
                    if (ImGui::SmallButton(sl)) gChanShowAll = !gChanShowAll;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The circle bed uses four channels and the music pair.\nShow the rest to move something onto a free channel.");
                    if (gFontSmall) ImGui::PopFont();
                }
                for (int c = 0; c < nch && c < OutputUnit::kMaxCh; c++) {
                    char lbl[64] = "";
                    auto app = [&](const char* s) { // portable append (no strlcat on mingw)
                        size_t n = strlen(lbl);
                        snprintf(lbl + n, sizeof(lbl) - n, "%s%s", lbl[0] ? " + " : "", s);
                    };
                    if (musicL >= 0 && c == musicL) app("MUSIC L");
                    if (musicL >= 0 && c == musicL + 1) app("MUSIC R");
                    if (surrL >= 0 && c == surrL) app("SURR L");
                    if (surrL >= 0 && c == surrL + 1) app("SURR R");
                    if (c < 32 && (gEngine.params.monoMask.load() & (1 << c))) app("MONO SPEAKER");
                    if (gCircleBed) {
                        for (int k = 0; k < 8; k++) if (gEngine.params.circChan[k].load() == c) app(kCircNames[k]);
                    } else
                    for (int z = 0; z < NZONES; z++)
                        if (gEngine.params.zoneChan[z].load() == c ||
                            gEngine.params.zoneChan2[z].load() == c) app(kZoneNames[z]);
                    bool assigned = lbl[0] != 0;
                    if (gCircleBed && !gChanShowAll && !assigned) continue;   // the circle uses a handful: the rest stay out of the way
                    float pk = gOut.chanPeak[c].load();
                    bool live = gOut.running() && (tnow - gChanLastLive[c]) < 1.5;
                    ImVec2 cp = ImGui::GetCursorScreenPos();
                    ImU32 dot = !assigned ? IM_COL32(255, 255, 255, 46)
                                : live    ? IM_COL32(90, 255, 120, 255)
                                          : IM_COL32(255, 190, 60, 255);
                    hdl->AddCircleFilled(ImVec2(cp.x + 7, cp.y + 9), 4.5f, dot);
                    ImGui::Dummy(ImVec2(17, 0));
                    ImGui::SameLine();
                    ImGui::Text("Ch %-2d", c + 1);
                    ImGui::SameLine(78);
                    {
                        char sid[96];
                        snprintf(sid, sizeof(sid), "%s##route%d", assigned ? lbl : "nothing", c);
                        ImGui::PushStyleColor(ImGuiCol_Text, assigned ? ImVec4(1, 1, 1, 0.9f) : ImVec4(1, 1, 1, 0.3f));
                        if (ImGui::Selectable(sid, false, 0, ImVec2(112, 0))) ImGui::OpenPopup("##routepop");
                        ImGui::PopStyleColor();
                        {   // a small drawn caret: this is a menu
                            ImVec2 q0 = ImGui::GetItemRectMin(), q1 = ImGui::GetItemRectMax();
                            float cx = q1.x - 6, cy = (q0.y + q1.y) * 0.5f;
                            hdl->AddTriangleFilled(ImVec2(cx - 4, cy - 2), ImVec2(cx + 4, cy - 2), ImVec2(cx, cy + 3), W(0.35f));
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to choose what Ch %d plays", c + 1);
                        if (ImGui::IsItemClicked()) gRouteEditCh = c;
                    }
                    ImGui::SameLine(200);
                    ImVec2 mp = ImGui::GetCursorScreenPos();
                    float mw = 110, mh = 8;
                    hdl->AddRectFilled(ImVec2(mp.x, mp.y + 5), ImVec2(mp.x + mw, mp.y + 5 + mh),
                                       IM_COL32(255, 255, 255, 18), 4);
                    float v = std::min(1.0f, pk);
                    if (v > 0.003f)
                        hdl->AddRectFilled(
                            ImVec2(mp.x, mp.y + 5), ImVec2(mp.x + mw * v, mp.y + 5 + mh),
                            pk > 0.98f ? IM_COL32(255, 120, 90, 255)
                                       : IM_COL32(140, 235, 255, 230),
                            4);
                    ImGui::Dummy(ImVec2(mw + 8, 0));
                    ImGui::SameLine();
                    if (pk > 0.0005f)
                        ImGui::TextDisabled("%5.1f dB", 20.0f * log10f(pk));
                    else
                        ImGui::TextDisabled("silent");
                    // thermal guard: heat as fraction of the RMS budget
                    {
                        float heat = gOut.chanHeat[c].load();
                        float tg = gOut.chanThermGain[c].load();
                        float lim = gOut.chanLimRed[c].load();
                        ImGui::SameLine(392);
                        if (lim > 0.02f) {
                            // limiter working: the channel was asked for more than full scale
                            ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), "LIM %.0f dB",
                                               20.0f * log10f(std::max(0.01f, 1.0f - lim)));
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("Output limiter engaged on this channel: the mix asked for\n"
                                                  "more than full scale. Lower the send / trim feeding it.");
                        } else if (heat > 0.001f) {
                            ImVec4 col = tg < 0.98f ? ImVec4(1, 0.35f, 0.3f, 1)
                                       : heat > 0.7f ? ImVec4(1, 0.75f, 0.3f, 1)
                                                     : ImVec4(1, 1, 1, 0.45f);
                            ImGui::TextColored(col, tg < 0.98f ? "HOT %3.0f%%" : "%3.0f%%",
                                               100.0f * std::min(heat, 9.99f));
                        }
                    }
                    ImGui::SameLine(462);
                    // channel finder: burst this raw output to locate its amp by feel
                    bool pinging = gOut.pingChan.load() == c;
                    char pid[16];
                    snprintf(pid, sizeof(pid), pinging ? "...##p%d" : "TEST##p%d", c);
                    if (ImGui::SmallButton(pid) && gOut.running()) gOut.ping(c);
                }
                if (ImGui::BeginPopup("##routepop")) {
                    int c = gRouteEditCh;
                    ImGui::TextDisabled("CH %d PLAYS", c + 1);
                    ImGui::Separator();
                    char it[64];
                    int L = std::min(c, std::max(0, nch - 2));
                    snprintf(it, sizeof(it), "Speakers / music  (Ch %d-%d)", L + 1, L + 2);
                    if (ImGui::Selectable(it)) routeChannel(c, -2, nch);
                    snprintf(it, sizeof(it), "Surround speakers  (Ch %d-%d)", L + 1, L + 2);
                    if (ImGui::Selectable(it)) routeChannel(c, -3, nch);
                    snprintf(it, sizeof(it), "Mono speaker  (Ch %d only, L+R)", c + 1);
                    if (ImGui::Selectable(it)) routeChannel(c, -4, nch);
                    ImGui::Separator();
                    if (gCircleBed) {
                        for (int k = 0; k < 8; k++) {
                            snprintf(it, sizeof(it), "%s transducer", kCircNames[k]);
                            if (ImGui::Selectable(it)) routeCircle(c, k);
                        }
                    } else
                    for (int i = NZONES - 1; i >= 0; i--) {
                        snprintf(it, sizeof(it), "%s ring", kZoneNames[i]);
                        if (ImGui::Selectable(it)) routeChannel(c, i, nch);
                    }
                    ImGui::Separator();
                    if (ImGui::Selectable("Nothing")) routeChannel(c, -1, nch);
                    ImGui::EndPopup();
                }
                // ── CIRCLE: the eight transducers' levels, and the orbit ──
                if (gCircleBed) {
                    head("TRANSDUCERS");
                    auto& P = gEngine.params;
                    ImGui::TextDisabled("inner = feet + root + belly   ·   outer = heart + head");
                    ImGui::Dummy(ImVec2(0, 2));
                    {
                        rowLabel("Wiring");
                        int devCh = gOut.running() ? gOut.activeChannels : 0;
                        if (!devCh && gSelDevice >= 0 && gSelDevice < (int)gDevices.size()) devCh = gDevices[gSelDevice].channels;
                        const int cur = circleWiringMode();
                        static const int wm[4] = {4, -4, 2, 8};
                        static const char* wn[4] = {"4 channel##cw", "Vantec 7.1##cw", "2 channel##cw", "8 channel##cw"};
                        static const char* wt[4] = {"Four amp channels, two transducers on each:\nCh1 outer top + left · Ch2 inner top + left\nCh3 inner right + bottom · Ch4 outer right + bottom.",
                                                    "The same four channels on a Vantec 7.1 sound card:\nCh1-2 on the green jack (device 1-2), Ch3-4 on the black jack (device 5-6), music on 7-8.",
                                                    "Two amp channels: the inner four on one, the outer four on the other.",
                                                    "Every transducer on its own channel."};
                        const bool isVantec = cur == 4 && P.circChan[4].load() == 0 && P.circChan[5].load() == 5 &&
                                              !(gSelDevice >= 0 && gSelDevice < (int)gDevices.size() && gDevices[gSelDevice].name.find("Quantum + UMC") != std::string::npos);   // two interfaces joined: plain 4 channel
                        for (int b = 0; b < 4; b++) {
                            bool on = b == 1 ? isVantec : (cur == wm[b] && !(b == 0 && isVantec));
                            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
                            if (ImGui::Button(wn[b], ImVec2(86, 0))) applyCircleWiring(wm[b], devCh);
                            if (on) ImGui::PopStyleColor();
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", wt[b]);
                            if (b < 3) ImGui::SameLine();
                        }
                    }
                    // one row per amp channel: transducers that share a channel share a level
                    bool done[8] = {false};
                    for (int k0 = 0; k0 < 8; k0++) {
                        static const int ord[8] = {4, 7, 0, 3, 1, 2, 5, 6};   // Ch1 outer top + left, Ch2 inner top + left, Ch3 inner right + bottom, Ch4 outer right + bottom
                        const int k = ord[k0];
                        if (done[k]) continue;
                        int cch = P.circChan[k].load();
                        int grp[8], ng = 0;
                        for (int j0 = 0; j0 < 8; j0++) { int j = ord[j0]; if (!done[j] && (j == k || (cch >= 0 && P.circChan[j].load() == cch))) { grp[ng++] = j; done[j] = true; } }
                        bool inner = false, outer = false;
                        for (int g = 0; g < ng; g++) (grp[g] < 4 ? inner : outer) = true;
                        static const char* qn[4] = {"top", "right", "bottom", "left"};
                        char nm[48];
                        if (ng == 1) snprintf(nm, sizeof nm, "%s %s", k < 4 ? "Inner" : "Outer", qn[k & 3]);
                        else if (ng == 2 && inner != outer) snprintf(nm, sizeof nm, "%s %s + %s", inner ? "Inner" : "Outer", qn[grp[0] & 3], qn[grp[1] & 3]);
                        else snprintf(nm, sizeof nm, "%s%s", inner && outer ? "Mixed" : inner ? "Inner" : "Outer", ng == 4 ? " four" : "");
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("%s", nm); ImGui::SameLine(labX + 70);
                        if (cch >= 0) ImGui::TextDisabled("Ch %d", cch + 1); else ImGui::TextDisabled("off");
                        ImGui::SameLine(labX + 126);
                        float tv = P.circTrim[k].load();
                        char id[16]; snprintf(id, sizeof id, "##ct%d", k);
                        ImGui::SetNextItemWidth(130);
                        if (ImGui::SliderFloat(id, &tv, 0.0f, 1.5f, "%.2f")) for (int g = 0; g < ng; g++) P.circTrim[grp[g]].store(tv);
                        if (ImGui::IsItemDeactivatedAfterEdit()) saveRouting();
                        ImGui::SameLine();
                        snprintf(id, sizeof id, "TEST##cp%d", k);
                        if (ImGui::SmallButton(id) && cch >= 0 && gOut.running()) gOut.ping(cch);
                    }
                    float od = P.circOrbitDepth.load(), oh = P.circOrbitHz.load();
                    ImGui::Dummy(ImVec2(0, 2));
                    rowLabel("Orbit");
                    ImGui::SetNextItemWidth(150);
                    if (ImGui::SliderFloat("##cod", &od, 0.0f, 1.0f, od < 0.005f ? "off" : "depth %.2f")) P.circOrbitDepth.store(od);
                    if (ImGui::IsItemDeactivatedAfterEdit()) saveRouting();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("the level travels round the four quadrants\n0 = every quadrant plays equally");
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(150);
                    if (ImGui::SliderFloat("##coh", &oh, 0.02f, 2.0f, "%.2f turns / s")) P.circOrbitHz.store(oh);
                    if (ImGui::IsItemDeactivatedAfterEdit()) saveRouting();
                }
                // ── RINGS: solo one to find it by feel ──
                head("RINGS");
                {
                    int solo = gEngine.params.soloZone.load();
                    for (int i = 0; i < NZONES; i++) {
                        int z = kTuneOrder[i]; // 1 = FEET … 5 = HEAD, matching the tuner
                        bool on = solo == z;
                        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.55f, 0.25f, 0.85f));
                        char lbl[24];
                        snprintf(lbl, sizeof(lbl), "%d %s", i + 1, kZoneNames[z]);
                        if (ImGui::Button(lbl, ImVec2(78, 26))) setSoloZone(z);
                        if (on) ImGui::PopStyleColor();
                        ImGui::SameLine();
                    }
                    if (solo >= 0) {
                        if (ImGui::Button("ALL", ImVec2(50, 26))) setSoloZone(-1);
                        ImGui::SameLine();
                        if (ImGui::Button("PULSE", ImVec2(56, 26))) fireZonePulse(solo);
                        int c2 = gEngine.params.zoneChan2[solo].load();
                        if (c2 >= 0)
                            ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1),
                                               "SOLO %s  ->  Ch %d + %d only", kZoneNames[solo],
                                               gEngine.params.zoneChan[solo].load() + 1, c2 + 1);
                        else
                            ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1),
                                               "SOLO %s  ->  Ch %d only", kZoneNames[solo],
                                               gEngine.params.zoneChan[solo].load() + 1);
                    } else {
                        ImGui::TextDisabled("all live");
                    }
                }
                ImGui::Dummy(ImVec2(0, 4));
                for (int z = 0; z < NZONES; z++) {
                    float lvl = gEngine.meter[2 + z].load();
                    int zc = gEngine.params.zoneChan[z].load();
                    ImGui::Text("%-6s", kZoneNames[z]);
                    ImGui::SameLine(78);
                    ImGui::TextDisabled("%3.0f Hz", gEngine.zoneHz[z].load());
                    ImGui::SameLine(140);
                    ImGui::TextDisabled("trim x%.2f", gEngine.params.zoneTrim[z].load());
                    ImGui::SameLine(238);
                    ImVec2 mp = ImGui::GetCursorScreenPos();
                    float mw = 140, mh = 8;
                    hdl->AddRectFilled(ImVec2(mp.x, mp.y + 5), ImVec2(mp.x + mw, mp.y + 5 + mh),
                                       IM_COL32(255, 255, 255, 18), 4);
                    if (lvl > 0.01f)
                        hdl->AddRectFilled(ImVec2(mp.x, mp.y + 5),
                                           ImVec2(mp.x + mw * std::min(1.0f, lvl), mp.y + 5 + mh),
                                           IM_COL32(190, 160, 255, 230), 4);
                    ImGui::Dummy(ImVec2(mw + 8, 0));
                    ImGui::SameLine();
                    int zc2 = gEngine.params.zoneChan2[z].load();
                    if (zc < 0)
                        ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "OFF");
                    else if (zc2 >= 0)
                        ImGui::TextDisabled("Ch %d+%d", zc + 1, zc2 + 1);
                    else
                        ImGui::TextDisabled("Ch %d", zc + 1);
                }
                // ── SAFETY ──
                head("SAFETY");
                {
                    float lim = gEngine.params.thermalLimit.load();
                    ImGui::Text("Transducer heat cap");
                    ImGui::SameLine(180);
                    ImGui::SetNextItemWidth(160);
                    if (ImGui::SliderFloat("##therm", &lim, 0.0f, 0.8f, lim > 0.001f ? "%.2f" : "off"))
                        gEngine.params.thermalLimit.store(lim);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("45 s RMS budget per ring channel; HOT = easing that channel down");
                    ImGui::Text("Live input guard");
                    ImGui::SameLine(180);
                    if (!(gInOn && gIn.running())) ImGui::TextDisabled("input off");
                    else if (gIn.autoTrim.load() < 0.99f) ImGui::TextColored(ImVec4(1, 0.55f, 0.3f, 1), "holding %.0f dB", 20.0f * log10f(gIn.autoTrim.load()));
                    else ImGui::TextDisabled("clear");
                    ImGui::Text("Output limiter");
                    ImGui::SameLine(180);
                    float worst = 0;
                    for (int c = 0; c < OutputUnit::kMaxCh; c++) worst = std::max(worst, gOut.chanLimRed[c].load());
                    if (worst > 0.02f) ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), "holding %.0f dB", 20.0f * log10f(std::max(0.01f, 1.0f - worst)));
                    else ImGui::TextDisabled("clear");
                }
                // ── MIDI: the controller in, the octagon out (folded away) ──
                head("MIDI");
                {
                    static bool midiOpen = false;
                    if (ImGui::Button(midiOpen ? "Controller & octagon out  v" : "Controller & octagon out  >")) midiOpen = !midiOpen;
                    if (midiOpen) { ImGui::Dummy(ImVec2(0, 4)); drawMidiBody(); }
                }
                endCard();
                hdl->ChannelsMerge();
                ImGui::PopStyleVar(2);
                ImGui::Dummy(ImVec2(0, 14));
                scrollEdgeFade(IM_COL32(16, 16, 18, 255), 5, 22);
            }
            ImGui::End();
        }

        // one frame for every page: the header, the bed in the centre of the
        // window (the same place and size whatever is showing), controls in a
        // card on each side
        drawShellHeader(dl, W_);
        if (gMode == 2 && gArtifactTab == 3) drawComposer(dl, W_, H_);
        else {
        const Shell sh = shellGeom(W_, H_);
        ImVec2 octC = sh.C;
        float octR = sh.R;
        // engine mode as buttons: the row that heads the five channels, at the
        // top of the right card on the pages that show them (Audio, Tune)
        auto modeRow = [&](float cxm, float cy) {
            const int* order; const int nm = engineModesOnOffer(&order);
            int em = gEngine.params.engineMode.load();
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
            const float padX = 24, sp = 8;
            float total = 0;
            for (int i = 0; i < nm; i++) total += ImGui::CalcTextSize(kModeLabel[order[i]]).x + padX + (i > 0 ? sp : 0);
            float x = std::floor(cxm - total / 2);
            for (int i = 0; i < nm; i++) {
                const int m = order[i];
                ImGui::SetCursorScreenPos(ImVec2(x, std::floor(cy)));
                bool on = em == m;
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.28f));
                if (ImGui::Button(kModeLabel[m])) gEngine.params.engineMode.store(m);
                if (on) ImGui::PopStyleColor();
                x += ImGui::CalcTextSize(kModeLabel[m]).x + padX + sp;
            }
            ImGui::PopStyleVar();
        };
        const float modeRowH = 32 + 14;       // the row and the gap under it

        const bool resonance = gMode == 2 && gArtifactTab == 0 && !gCircleBed;      // Tune: its own picture of the bed, no left card
        if (gMode == 3) omOctagon(dl, octC, octR);
        else if (gMode == 4) obField(dl, octC, octR);
        else if (resonance) { const float half = std::min(400.0f, W_ / 2 - sh.M - sh.RW - 36); drawResonance(dl, ImVec2(std::floor(W_ / 2 - half), sh.top + 4), ImVec2(std::floor(W_ / 2 + half), sh.bottom)); }
        else {
        drawShaderOctagon(dl, octC, octR);   // the shader shows through the glass, masked to the body
        // Visual on the circle: the picture in its glass, with only the transducers' lights over it
        gCircLightsOnly = gCircleBed && gMode == 1;
        drawOctagon(dl, octC, octR);
        gCircLightsOnly = false;
        }



        // ── transport pill under octagon ──
        {
            float pw = 470, ph = 56;
            ImVec2 p0(octC.x - pw / 2, H_ - ph - 26), p1(octC.x + pw / 2, H_ - 26);
            dl->AddRectFilled(p0, p1, IM_COL32(18, 18, 20, 235), ph / 2);
            dl->AddRect(p0, p1, W(0.08f), ph / 2);

            // Output (device select)
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 24, p0.y + 14));
            std::string devLabel = "Output";
            if (ImGui::Button(devLabel.c_str(), ImVec2(86, 28))) ImGui::OpenPopup("##devices");
            if (static bool hook = getenv("AVA_OUTPUT_OPEN") != nullptr; hook) { hook = false; ImGui::OpenPopup("##devices"); }      // screenshots
            if (ImGui::BeginPopup("##devices")) {
                int nch = (gSelDevice >= 0 && gSelDevice < (int)gDevices.size())
                              ? gDevices[gSelDevice].channels : 2;
                auto gainSlider = [&](const char* id, std::atomic<float>& a,
                                      float maxV, const char* fmt) {
                    float v = a.load();
                    ImGui::SetNextItemWidth(150);
                    if (ImGui::SliderFloat(id, &v, 0.0f, maxV, fmt)) a.store(v);
                };
                // stereo-pair stepper: Off, 1-2, 3-4, …
                auto pairRow = [&](const char* name, const char* tag,
                                   std::atomic<int>& a) {
                    int v = a.load();
                    ImGui::Text("%s", name); ImGui::SameLine(150);
                    char idm[24], idp[24];
                    snprintf(idm, sizeof(idm), "-##%s", tag);
                    snprintf(idp, sizeof(idp), "+##%s", tag);
                    if (ImGui::SmallButton(idm)) {
                        v = v <= 0 ? -1 : v - 2;
                        a.store(v); saveRouting();
                    }
                    ImGui::SameLine();
                    if (v < 0) ImGui::Text("Off");
                    else ImGui::Text("Ch %d-%d", v + 1, v + 2);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(idp)) {
                        v = v < 0 ? 0 : v + 2;
                        if (v > nch - 2) v = std::max(0, nch - 2);
                        a.store(v); saveRouting();
                    }
                };

                ImGui::TextDisabled("OUTPUT DEVICE");
                ImGui::Separator();
                for (int i = 0; i < (int)gDevices.size(); i++) {
                    char row[300];
                    snprintf(row, sizeof(row), "%s  ·  %dch  ·  %.0fk%s", gDevices[i].name.c_str(),
                             gDevices[i].channels, gDevices[i].sampleRate / 1000.0,
                             i == gSelDevice ? "   ●" : "");
                    if (ImGui::Selectable(row)) {
                        gSelDevice = i; saveIO();
                        restartAudioAsync();
                    }
                }
                if (ImGui::Selectable("Rescan devices")) gDevices = devicesSnapshot();

                // ── music + surround on the selected device ──
                ImGui::Separator();
                ImGui::TextDisabled(gTakeOver ? "MUSIC" : "MUSIC   ·   off while listening (Settings)");
                pairRow("Music / Hi-Fi", "m", gEngine.params.musicChanL);
                ImGui::Text("Level"); ImGui::SameLine(150);
                gainSlider("##mg", gEngine.params.musicGain, 1.5f, "%.2f");
                // sync look-ahead: the speakers are held back this much so every
                // detected hit and note can be placed at its true onset
                ImGui::Text("Sync"); ImGui::SameLine(150);
                {
                    float la = gEngine.params.syncLookaheadMs.load();
                    ImGui::SetNextItemWidth(150);
                    if (ImGui::SliderFloat("##la", &la, 0.0f, 200.0f, "%.0f ms look-ahead"))
                        gEngine.params.syncLookaheadMs.store(la);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Music is held back this much so felt and heard land together.\n0 = off (felt trails heard by 15-40 ms). 80 ms covers every detector.\nVideo lip-sync drifts above ~100 ms.");
                }

                ImGui::Separator();
                ImGui::TextDisabled("SURROUND");
                pairRow("Surround", "s", gEngine.params.surrChanL);
                ImGui::Text("Level"); ImGui::SameLine(150);
                gainSlider("##sg", gEngine.params.surrGain, 1.5f, "%.2f");
                ImGui::Text("Width"); ImGui::SameLine(150);
                gainSlider("##sw", gEngine.params.surrWidth, 1.0f, "%.2f");

                // ── vibration zones: channel + trim + test pulse ──
                ImGui::Separator();
                ImGui::TextDisabled("RINGS   ·   %d outputs", nch);
                for (int z = 0; z < NZONES; z++) {
                    int c = gEngine.params.zoneChan[z].load();
                    ImGui::Text("%s", kZoneNames[z]); ImGui::SameLine(80);
                    char idm[16], idp[16], idt[16], idr[16];
                    snprintf(idm, sizeof(idm), "-##z%d", z);
                    snprintf(idp, sizeof(idp), "+##z%d", z);
                    snprintf(idt, sizeof(idt), "##tr%d", z);
                    snprintf(idr, sizeof(idr), "TEST##%d", z);
                    if (ImGui::SmallButton(idm)) {
                        c = c <= -1 ? -1 : c - 1;
                        gEngine.params.zoneChan[z].store(c); saveRouting();
                    }
                    ImGui::SameLine();
                    if (c < 0) ImGui::Text("Off"); else ImGui::Text("Ch %d", c + 1);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(idp)) {
                        c = std::min(c + 1, nch - 1);
                        gEngine.params.zoneChan[z].store(c); saveRouting();
                    }
                    // second send (same signal to another amp channel; in STEREO
                    // mode the right side of the ring), Off = none
                    {
                        int c2 = gEngine.params.zoneChan2[z].load();
                        char id2m[16], id2p[16];
                        snprintf(id2m, sizeof(id2m), "-##z2%d", z);
                        snprintf(id2p, sizeof(id2p), "+##z2%d", z);
                        ImGui::SameLine();
                        ImGui::TextDisabled("+");
                        ImGui::SameLine();
                        if (ImGui::SmallButton(id2m))
                            gEngine.params.zoneChan2[z].store(c2 <= -1 ? -1 : c2 - 1); saveRouting();
                        ImGui::SameLine();
                        if (c2 < 0) ImGui::TextDisabled("Off"); else ImGui::Text("Ch %d", c2 + 1);
                        ImGui::SameLine();
                        if (ImGui::SmallButton(id2p))
                            gEngine.params.zoneChan2[z].store(std::min(c2 + 1, nch - 1)); saveRouting();
                    }
                    ImGui::SameLine(300);
                    float tv = gEngine.params.zoneTrim[z].load();
                    ImGui::SetNextItemWidth(110);
                    if (ImGui::SliderFloat(idt, &tv, 0.0f, 1.5f, "%.2f"))
                        gEngine.params.zoneTrim[z].store(tv);
                    ImGui::SameLine();
                    // tuner: fire a pulse at the zone's live carrier frequency
                    if (ImGui::SmallButton(idr)) {
                        float hz = std::max(zoneSweetLo(z), std::min(zoneSweetHi(z), gEngine.zoneHz[z].load()));
                        armZoneVoice(z, PAD_PURE);
                        gEngine.params.padHz[z].store(hz);
                        gEngine.params.padVel[z].store(1.0f);
                        gEngine.params.padGate[z].store(1);
                        gTestPulse[z] = 0.7f;
                    }
                }
                // ── live input: the interface's own inputs into the engine ──
                ImGui::Separator();
                ImGui::TextDisabled("LIVE INPUT");
                {
                    const ImVec4 warn(1, 0.75f, 0.3f, 1);
                    // ROW 1 — the device, full width so a long name is never cut off
                    static std::vector<OutDevice> inDevs; static double inScanT = -10;
                    if (glfwGetTime() - inScanT > 2.0) { inScanT = glfwGetTime(); inDevs = listInputDevices(); }
                    std::string cur = "Automatic";
                    if (gInDevId) { for (auto& d : inDevs) if (d.id == gInDevId) cur = d.name; }
                    else if (!gInDevName.empty()) cur = "Automatic  ·  " + gInDevName;
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                    if (ImGui::BeginCombo("##indev", cur.c_str())) {
                        if (ImGui::Selectable("Automatic  ·  the interface when it has inputs, else the Mac's mic", gInDevId == 0)) { gInDevId = 0; if (gInOn) setInput(true); }
                        for (auto& d : inDevs) {
                            char row[160]; snprintf(row, sizeof row, "%s  ·  %d in", d.name.c_str(), d.channels);
                            if (ImGui::Selectable(row, d.id == gInDevId)) { gInDevId = d.id; if (gInOn) setInput(true); }
                        }
                        ImGui::EndCombo();
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("the device whose inputs feed the engine (and the INPUT wave)");
                    // ROW 2 — on/off and one plain status line
                    bool on = gInOn;
                    if (ImGui::Checkbox("Input on", &on)) setInput(on);
                    ImGui::SameLine(0, 14);
                    int auth = micAuthStatus();
                    if (!gInOn) ImGui::TextDisabled("off");
                    else if (auth == 1) {
                        ImGui::TextColored(warn, "microphone blocked by macOS");
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Open Privacy settings"))
                            system("open 'x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone' &");
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("System Settings > Privacy & Security > Microphone > turn on AVA OS, then toggle Input off/on");
                    } else if (auth == 0) ImGui::TextColored(warn, "waiting for microphone permission");
                    else if (gIn.running()) ImGui::TextDisabled("%s  ·  %d input%s", gInDevName.c_str(), gIn.deviceChannels, gIn.deviceChannels == 1 ? "" : "s");
                    else ImGui::TextColored(warn, "%s", gIn.lastError.empty() ? "not running" : gIn.lastError.c_str());
                    if (gInOn && gIn.running()) {
                        // ROW 3 — which inputs, gain, level: label BEFORE each control
                        int nin = std::max(1, gIn.deviceChannels);
                        int cl = gIn.chanL.load() + 1, cr = gIn.chanR.load() + 1;
                        if (nin == 1) {
                            ImGui::TextDisabled("mono");
                            gIn.chanL.store(0); gIn.chanR.store(0);
                        } else {
                            ImGui::TextDisabled("L"); ImGui::SameLine(0, 6);
                            ImGui::SetNextItemWidth(72);
                            if (ImGui::InputInt("##inl", &cl, 1, 1)) { gIn.chanL.store(std::min(std::max(cl, 1), nin) - 1); saveIO(); }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("interface input for the left side (same as R = mono)");
                            ImGui::SameLine(0, 14);
                            ImGui::TextDisabled("R"); ImGui::SameLine(0, 6);
                            ImGui::SetNextItemWidth(72);
                            if (ImGui::InputInt("##inr", &cr, 1, 1)) { gIn.chanR.store(std::min(std::max(cr, 1), nin) - 1); saveIO(); }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("interface input for the right side");
                        }
                        ImGui::SameLine(0, 18);
                        ImGui::TextDisabled("GAIN"); ImGui::SameLine(0, 6);
                        float g = gIn.gain.load();
                        ImGui::SetNextItemWidth(110);
                        if (ImGui::SliderFloat("##ingain", &g, 0.0f, 8.0f, "%.1fx")) gIn.gain.store(g);
                        ImGui::SameLine(0, 18);
                        ImGui::TextDisabled("LEVEL"); ImGui::SameLine(0, 6);
                        float pk = gIn.peak.load();
                        ImVec2 mp = ImGui::GetCursorScreenPos();
                        const float mw = 110, mh = 8, my = mp.y + (ImGui::GetFrameHeight() - mh) / 2;
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw, my + mh), IM_COL32(255, 255, 255, 18), 3);
                        if (pk > 0.003f)
                            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw * std::min(1.0f, pk), my + mh),
                                                                      pk > 0.98f ? IM_COL32(255, 120, 90, 255) : IM_COL32(140, 235, 255, 230), 3);
                        ImGui::Dummy(ImVec2(mw, ImGui::GetFrameHeight()));
                        {
                            float trim = gIn.autoTrim.load();
                            bool clip = gIn.clipHold.load() > 0.0f;
                            if (trim < 0.99f) {
                                ImGui::SameLine(0, 10);
                                ImGui::TextColored(ImVec4(1, 0.55f, 0.3f, 1), "GUARD %.0f dB", 20.0f * log10f(trim));
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("The input sat at full scale, so it was pulled down.\n"
                                                      "Either the source is too hot for the interface, or the\n"
                                                      "interface's outputs are coming back into its inputs\n"
                                                      "(feedback). Turn the source / interface gain down, or\n"
                                                      "break the loop; the guard eases back up on its own.");
                            } else if (clip) {
                                ImGui::SameLine(0, 10);
                                ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), "CLIP");
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("the interface itself is at full scale: turn its\ninput gain knob down (software can't undo this)");
                            }
                        }
                        bool hear = gOut.inToSpeakers.load();
                        if (ImGui::Checkbox("Hear the input too", &hear)) gOut.inToSpeakers.store(hear);
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("off = felt only; your amp makes the sound");
                    }
                }
#ifdef __APPLE__
                // ── James: the other Mac, over the USB-C cable ──
                ImGui::Separator();
                ImGui::TextDisabled("JAMES  \xC2\xB7  USB-C CABLE");
                {
                    bool on = gJamesOn; if (ImGui::Checkbox("On##james", &on)) { setJames(on); saveJames(); }
                    ImGui::SameLine(0, 14);
                    const std::string at = gJamNet.status(); const bool conn = gJamNet.connected(), link = gOut.linkOn.load();
                    if (!gJamesOn) ImGui::TextDisabled("off");
                    else if (conn) ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.6f, 1), "connected  \xC2\xB7  %s", gJamNet.from().c_str());
                    else if (link) ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.6f, 1), "connected  \xC2\xB7  through Audio Link");
                    else if (at.empty()) ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "not connected  \xC2\xB7  no cable");
                    else ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "not connected  \xC2\xB7  James sends to %s", at.c_str());
                    if (gJamesOn) {
                        float v = gJamNet.volume.load(), bm = gJamNet.bufferMs.load(); const float pk = link && !conn ? gOut.linkPeak.load() : gJamNet.level.load();
                        ImGui::TextDisabled("VOLUME"); ImGui::SameLine(0, 6); ImGui::SetNextItemWidth(110); if (ImGui::SliderFloat("##jvol", &v, 0.0f, 2.0f, "%.2fx")) { gJamNet.volume.store(v); gOut.linkVol.store(v); } if (ImGui::IsItemDeactivatedAfterEdit()) saveJames();
                        if (link && !conn) ImGui::SetItemTooltip("how strongly James is felt. How loud it is heard is set in Audio Link");
                        if (!link || conn) { ImGui::SameLine(0, 18); ImGui::TextDisabled("BUFFER"); ImGui::SameLine(0, 6); ImGui::SetNextItemWidth(110); if (ImGui::SliderFloat("##jbuf", &bm, 5.0f, 100.0f, "%.0f ms")) gJamNet.bufferMs.store(bm); if (ImGui::IsItemDeactivatedAfterEdit()) saveJames();
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("shorter = less delay, longer = safer\nlost %ld  \xC2\xB7  late %ld  \xC2\xB7  gaps %ld  \xC2\xB7  clocks apart %.0f ppm", gJamNet.lost.load(), gJamNet.late.load(), gJamNet.gaps.load(), gJamNet.ppm.load()); }
                        ImGui::SameLine(0, 18); ImGui::TextDisabled("LEVEL"); ImGui::SameLine(0, 6);
                        const ImVec2 mp = ImGui::GetCursorScreenPos(); const float mw = 110, mh = 8, my = mp.y + (ImGui::GetFrameHeight() - mh) / 2;
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw, my + mh), IM_COL32(255, 255, 255, 18), 3);
                        if (pk > 0.003f) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw * std::min(1.0f, pk), my + mh), pk > 0.98f ? IM_COL32(255, 120, 90, 255) : IM_COL32(140, 235, 255, 230), 3);
                        ImGui::Dummy(ImVec2(mw, ImGui::GetFrameHeight()));
                        if (link && !conn) ImGui::TextDisabled("you hear James from Audio Link itself; AVA adds the feeling on the bed");
                        else { bool h = gJamNet.hear.load(); if (ImGui::Checkbox("Hear James too", &h)) { gJamNet.hear.store(h); saveJames(); }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("off = felt only"); }
                        if (conn && pk > 0.01f && gInOn && gIn.running() && gIn.peak.load() > 0.02f) { ImGui::SameLine(0, 14); ImGui::TextDisabled("the live input is sounding too: if both are James, turn one off"); }
                    }
                }
#endif
                {
                    bool mon = gEngine.params.monitorVibOnStereo.load() != 0;
                    if (ImGui::Checkbox("Hear the bed on stereo outputs", &mon))
                        gEngine.params.monitorVibOnStereo.store(mon ? 1 : 0);
                }
                ImGui::EndPopup();
            }

            // transport buttons
            float bx = p0.x + 24 + 86 + 34, by = p0.y + ph / 2;
            // play/pause circle
            ImGui::SetCursorScreenPos(ImVec2(bx - 16, by - 16));
            if (ImGui::InvisibleButton("##play", ImVec2(32, 32))) {
                // the bed, not the music: pause stills the vibration, the
                // song keeps playing exactly as it was
                if (!gOut.running()) startAudio();
                gEngine.params.vibOn.store(gEngine.params.vibOn.load() ? 0 : 1);
            }
            bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip(gEngine.params.vibOn.load() ? "pause the bed (the music keeps playing)" : "play the bed");
            dl->AddCircleFilled(ImVec2(bx, by), 16, W(hov ? 0.95f : 0.9f));
            if (gEngine.params.vibOn.load() && gOut.running()) {
                dl->AddRectFilled(ImVec2(bx - 5.5f, by - 6), ImVec2(bx - 1.5f, by + 6), IM_COL32(10,10,10,255), 1);
                dl->AddRectFilled(ImVec2(bx + 1.5f, by - 6), ImVec2(bx + 5.5f, by + 6), IM_COL32(10,10,10,255), 1);
            } else {
                dl->AddTriangleFilled(ImVec2(bx - 4, by - 7), ImVec2(bx - 4, by + 7), ImVec2(bx + 7, by), IM_COL32(10,10,10,255));
            }
            // stop square
            ImGui::SetCursorScreenPos(ImVec2(bx + 26, by - 10));
            if (ImGui::InvisibleButton("##stop", ImVec2(20, 20))) {
                gEngine.params.vibOn.store(0);
                stopVfx();
                for (int z = 0; z < NZONES; z++) { setDrone(z, false); gEngine.params.padGate[z].store(0); }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("stop the bed and everything sounding on it");
            dl->AddRectFilled(ImVec2(bx + 29, by - 6), ImVec2(bx + 41, by + 6), W(ImGui::IsItemHovered() ? 0.9f : 0.6f), 2);

            // MIC: click = talk into a mic and hear it, right-click = which mic + gain
            {
                ImVec2 mc(bx + 78, by);
                ImGui::SetCursorScreenPos(ImVec2(mc.x - 14, by - 14));
                if (ImGui::InvisibleButton("##mic", ImVec2(28, 28))) setMic(!gMicOn);
                bool h = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##micpop");
                bool live = gMicOn && gIn.running();
                if (h) {
                    if (!gMicOn) ImGui::SetTooltip("mic: talk and hear yourself (the arrow picks the mic)");
                    else if (live) ImGui::SetTooltip("mic on: %s\nclick to turn off, right-click for mic + gain", gInDevName.c_str());
                    else ImGui::SetTooltip("mic: %s", micAuthStatus() == 1 ? "blocked by macOS, right-click to fix"
                                                      : gIn.lastError.empty() ? "starting" : gIn.lastError.c_str());
                }
                ImU32 bg = gMicOn ? W(0.92f) : W(h ? 0.14f : 0.0f);
                ImU32 fg = gMicOn ? IM_COL32(10, 10, 10, 255) : W(h ? 0.95f : 0.6f);
                if (live) {
                    // the level as a ring around the button
                    float pk = std::min(1.0f, gIn.peak.load() * 1.6f);
                    if (pk > 0.01f) dl->AddCircle(mc, 14 + 4 * pk, gIn.peak.load() > 0.98f
                                                      ? IM_COL32(255, 120, 90, 220) : IM_COL32(140, 235, 255, (int)(90 + 140 * pk)), 32, 2.0f);
                } else if (gMicOn) dl->AddCircle(mc, 15, IM_COL32(255, 190, 80, 220), 32, 1.5f);
                dl->AddCircleFilled(mc, 13, bg, 32);
                // capsule, cradle, stand
                dl->AddRectFilled(ImVec2(mc.x - 3, mc.y - 8), ImVec2(mc.x + 3, mc.y + 2), fg, 3);
                dl->PathArcTo(ImVec2(mc.x, mc.y - 1), 6, 0.0f, dsp::kPi, 16);
                dl->PathStroke(fg, 0, 1.5f);
                dl->AddLine(ImVec2(mc.x, mc.y + 5), ImVec2(mc.x, mc.y + 8), fg, 1.5f);
                dl->AddLine(ImVec2(mc.x - 3.5f, mc.y + 8.5f), ImVec2(mc.x + 3.5f, mc.y + 8.5f), fg, 1.5f);
                // caret: which mic, without knowing about right-click
                ImGui::SetCursorScreenPos(ImVec2(mc.x + 15, by - 12));
                if (ImGui::InvisibleButton("##micpick", ImVec2(14, 24))) ImGui::OpenPopup("##micpop");
                bool ch = ImGui::IsItemHovered();
                if (ch) ImGui::SetTooltip("pick the mic");
                const float cx = mc.x + 22;
                dl->AddTriangleFilled(ImVec2(cx - 3.5f, by - 1.5f), ImVec2(cx + 3.5f, by - 1.5f), ImVec2(cx, by + 2.5f), W(ch ? 0.95f : 0.5f));

                if (ImGui::BeginPopup("##micpop")) {
                    ImGui::TextDisabled("MIC");
                    static std::vector<OutDevice> mics; static double scanT = -10;
                    if (ImGui::GetTime() - scanT > 2.0) { scanT = ImGui::GetTime(); mics = listInputDevices(); }
                    if (ImGui::Selectable("Automatic  ·  the mic you plugged in", gMicDevId == 0 && gMicName.empty(), ImGuiSelectableFlags_DontClosePopups)) {
                        gMicDevId = 0; gMicName.clear(); saveMicChoice();
                        if (gMicOn) { gInDevId = pickMic(); setInput(true); }
                    }
                    for (auto& d : mics) {
                        if (d.micRank == 0) continue;   // virtual devices are not mics
                        bool cur = gMicOn ? d.id == gInDevId : (d.id == gMicDevId || (!gMicDevId && d.name == gMicName));
                        if (ImGui::Selectable(d.name.c_str(), cur, ImGuiSelectableFlags_DontClosePopups)) {
                            gMicDevId = d.id; gMicName = d.name; saveMicChoice();
                            if (gMicOn) { gInDevId = d.id; setInput(true); } else setMic(true);
                        }
                    }
                    ImGui::Separator();
                    bool on = gMicOn;
                    if (ImGui::Checkbox("Mic on", &on)) setMic(on);
                    if (gMicOn) {
                        int auth = micAuthStatus();
                        if (auth == 1) {
                            ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "microphone blocked by macOS");
                            if (ImGui::SmallButton("Open Privacy settings"))
                                system("open 'x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone' &");
                        } else if (gIn.running()) {
                            ImGui::TextDisabled("GAIN"); ImGui::SameLine(0, 6);
                            float g = gIn.gain.load();
                            ImGui::SetNextItemWidth(160);
                            if (ImGui::SliderFloat("##micgain", &g, 0.0f, 8.0f, "%.1fx")) gIn.gain.store(g);
                            ImGui::TextDisabled("LEVEL"); ImGui::SameLine(0, 6);
                            float pk = gIn.peak.load();
                            ImVec2 mp = ImGui::GetCursorScreenPos();
                            ImDrawList* pdl = ImGui::GetWindowDrawList();
                            const float mw = 160, mh = 8, my = mp.y + (ImGui::GetFrameHeight() - mh) / 2;
                            pdl->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw, my + mh), IM_COL32(255, 255, 255, 18), 3);
                            if (pk > 0.003f)
                                pdl->AddRectFilled(ImVec2(mp.x, my), ImVec2(mp.x + mw * std::min(1.0f, pk), my + mh),
                                                   pk > 0.98f ? IM_COL32(255, 120, 90, 255) : IM_COL32(140, 235, 255, 230), 3);
                            ImGui::Dummy(ImVec2(mw, ImGui::GetFrameHeight()));
                            drawInputLimit();
                        } else ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s", gIn.lastError.empty() ? "not running" : gIn.lastError.c_str());
                        ImGui::TextDisabled("use headphones: a mic near speakers feeds back");
                    }
                    drawMicFxPopup();
                    ImGui::EndPopup();
                }
            }

            // mini window toggle at the pill's right end
            ImGui::SetCursorScreenPos(ImVec2(p1.x - 58, by - 11));
            if (ImGui::InvisibleButton("##mini", ImVec2(44, 22))) setMini(win, true);
            {
                // a small octagon, the thing it makes
                bool h = ImGui::IsItemHovered();
                ImVec2 mc(p1.x - 36, by);
                ImVec2 op[8];
                for (int k = 0; k < 8; k++) {
                    float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4;
                    op[k] = ImVec2(mc.x + 7.5f * std::cos(a), mc.y + 7.5f * std::sin(a));
                }
                dl->AddPolyline(op, 8, W(h ? 0.95f : 0.45f), ImDrawFlags_Closed, 1.5f);
                dl->AddCircleFilled(mc, 1.8f, W(h ? 0.95f : 0.45f), 12);
                if (h) ImGui::SetTooltip("mini: float a small octagon over your other apps");
            }
            // volume slider
            float sx0 = bx + 122, sx1 = p1.x - 110, sy = by;
            dl->AddRectFilled(ImVec2(sx0, sy - 2), ImVec2(sx1, sy + 2), W(0.14f), 2);
            dl->AddRectFilled(ImVec2(sx0, sy - 2), ImVec2(sx0 + (sx1 - sx0) * gMasterVol, sy + 2), W(0.9f), 2);
            dl->AddCircleFilled(ImVec2(sx0 + (sx1 - sx0) * gMasterVol, sy), 9, W(0.97f));
            ImGui::SetCursorScreenPos(ImVec2(sx0 - 8, sy - 12));
            ImGui::InvisibleButton("##vol", ImVec2(sx1 - sx0 + 16, 24));
            if (ImGui::IsItemActive()) {
                gMasterVol = std::max(0.0f, std::min(1.0f, (io.MousePos.x - sx0) / (sx1 - sx0)));
                gEngine.params.masterVolume.store(gMasterVol);
                outCC(0, 7, gMasterVol);
            }
            char volTxt[8]; snprintf(volTxt, sizeof(volTxt), "%d", (int)std::lround(gMasterVol * 100));
            dl->AddText(ImVec2(sx1 + 18, sy - 8), W(0.85f), volTxt);

#ifdef __APPLE__
            // ── Spotify: what it is playing, on one quiet line over the pill.
            //    Unlike the pill's own play button (the bed), these move the song ──
            {
                SpotifyState sp = spotifyGet();
                static const bool demo = getenv("AVA_SPOTIFY_DEMO") != nullptr;   // screenshots
                if (demo) { sp.running = true; sp.player = 1; sp.name = "Avril 14th"; sp.artist = "Aphex Twin"; sp.duration = 125; sp.position = 47; sp.posT = spotifyNow(); }
                if (sp.running && !sp.name.empty()) {
                    const double now = spotifyNow();
                    const float ry = p0.y - 24;                       // the line's centre
                    const float x0 = p0.x + 24, x1 = p1.x - 24;       // the pill's own inset
                    const bool playing = sp.player == 1;
                    // previous · play/pause · next
                    for (int k = 0; k < 3; k++) {
                        ImVec2 c(x0 + 8 + k * 24, ry);
                        ImGui::SetCursorScreenPos(ImVec2(c.x - 12, c.y - 12));
                        ImGui::PushID(k);
                        if (ImGui::InvisibleButton("##sp", ImVec2(24, 24)))
                            spotifyCmd(k == 0 ? kSpotifyPrev : k == 1 ? kSpotifyPlayPause : kSpotifyNext);
                        ImGui::PopID();
                        bool h = ImGui::IsItemHovered();
                        if (h) ImGui::SetTooltip(k == 0 ? "Spotify: previous song" : k == 1 ? (playing ? "Spotify: pause the song" : "Spotify: play the song") : "Spotify: next song");
                        ImU32 col = W(h ? 0.95f : 0.55f);
                        if (k == 1) {
                            if (playing) {
                                dl->AddRectFilled(ImVec2(c.x - 4.5f, c.y - 5), ImVec2(c.x - 1.5f, c.y + 5), col, 1);
                                dl->AddRectFilled(ImVec2(c.x + 1.5f, c.y - 5), ImVec2(c.x + 4.5f, c.y + 5), col, 1);
                            } else dl->AddTriangleFilled(ImVec2(c.x - 3.5f, c.y - 5.5f), ImVec2(c.x - 3.5f, c.y + 5.5f), ImVec2(c.x + 5.5f, c.y), col);
                        } else {
                            const float d = k == 0 ? -1.0f : 1.0f;    // a triangle into a bar
                            dl->AddTriangleFilled(ImVec2(c.x - 4 * d, c.y - 4.5f), ImVec2(c.x - 4 * d, c.y + 4.5f), ImVec2(c.x + 3 * d, c.y), col);
                            dl->AddRectFilled(ImVec2(c.x + 3 * d - 0.75f, c.y - 4.5f), ImVec2(c.x + 3 * d + 0.75f + d, c.y + 4.5f), col);
                        }
                    }
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    // the time (or what is in the way) at the right end
                    const double at = sp.at(now);
                    char tm[48];
                    if (sp.denied) snprintf(tm, sizeof tm, "allow in Privacy");
                    else snprintf(tm, sizeof tm, "%d:%02d / %d:%02d", (int)at / 60, (int)at % 60, (int)sp.duration / 60, (int)sp.duration % 60);
                    const ImVec2 tms = ImGui::CalcTextSize(tm);
                    const float th = ImGui::GetFontSize();
                    const ImVec2 tmp(x1 - tms.x, std::floor(ry - th / 2 - 3));
                    if (sp.denied) {
                        ImGui::SetCursorScreenPos(ImVec2(tmp.x - 4, ry - 12));
                        if (ImGui::InvisibleButton("##spdenied", ImVec2(tms.x + 8, 24)))
                            system("open 'x-apple.systempreferences:com.apple.preference.security?Privacy_Automation' &");
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("macOS is not letting AVA OS control Spotify.\nClick, then turn on Spotify under AVA OS in Privacy & Security > Automation.");
                        dl->AddText(tmp, IM_COL32(255, 190, 80, 230), tm);
                    } else dl->AddText(tmp, W(0.40f), tm);
                    // the song, then who: cut to fit, never over the time
                    const float tx0 = x0 + 76, tx1 = tmp.x - 14;
                    auto fit = [&](std::string t, float room) {
                        if (ImGui::CalcTextSize(t.c_str()).x <= room) return t;
                        while (!t.empty() && ImGui::CalcTextSize((t + "...").c_str()).x > room) {
                            t.pop_back();
                            while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80) t.pop_back();   // whole characters only
                            if (!t.empty() && ((unsigned char)t.back() & 0x80)) t.pop_back();
                        }
                        return t.empty() ? t : t + "...";
                    };
                    const std::string nm = fit(sp.name, tx1 - tx0);
                    const float nw = ImGui::CalcTextSize(nm.c_str()).x;
                    dl->AddText(ImVec2(tx0, tmp.y), W(0.88f), nm.c_str());
                    if (!sp.artist.empty() && tx1 - tx0 - nw > 60) {
                        const std::string ar = fit(sp.artist, tx1 - tx0 - nw - 12);
                        dl->AddText(ImVec2(tx0 + nw + 12, tmp.y), W(0.42f), ar.c_str());
                    }
                    if (gFontSmall) ImGui::PopFont();
                    // where the song is: a hairline under the words, click or drag to move
                    const float ly = ry + 9;
                    const float frac = sp.duration > 0 ? (float)std::min(1.0, at / sp.duration) : 0.0f;
                    ImGui::SetCursorScreenPos(ImVec2(tx0, ly - 6));
                    ImGui::InvisibleButton("##spseek", ImVec2(x1 - tx0, 12));
                    const bool sh_ = ImGui::IsItemHovered() || ImGui::IsItemActive();
                    static float seekTo = -1;
                    if (ImGui::IsItemActive() && sp.duration > 0)
                        seekTo = std::max(0.0f, std::min(1.0f, (io.MousePos.x - tx0) / (x1 - tx0)));
                    else if (seekTo >= 0) { spotifyCmd(kSpotifySeek, seekTo * sp.duration); seekTo = -1; }
                    const float shown = seekTo >= 0 ? seekTo : frac;
                    dl->AddRectFilled(ImVec2(tx0, ly - 1), ImVec2(x1, ly + 1), W(0.12f), 1);
                    dl->AddRectFilled(ImVec2(tx0, ly - 1), ImVec2(tx0 + (x1 - tx0) * shown, ly + 1), W(sh_ ? 0.95f : 0.6f), 1);
                    if (sh_) dl->AddCircleFilled(ImVec2(tx0 + (x1 - tx0) * shown, ly), 4, W(0.97f));
                }
            }
#endif
        }

        // ── the two side cards ──
        const float pad = 24;                 // card inset, one value everywhere
        const float gutter = 24;              // vertical rhythm between blocks
        const ImU32 cardBg = IM_COL32(16, 16, 18, 245);
        const ImVec2 la(sh.M, sh.top), lb(sh.M + sh.LW, sh.bottom);
        const ImVec2 ra(W_ - sh.M - sh.RW, sh.top), rb(W_ - sh.M, sh.bottom);
        const bool rightCard = !(gMode == 2 && gArtifactTab == 0 && gCircleBed);   // the circle's tuner is one piece
        if (!resonance) { dl->AddRectFilled(la, lb, cardBg, 24); dl->AddRect(la, lb, W(0.04f), 24); }
        if (rightCard) { dl->AddRectFilled(ra, rb, cardBg, 24); dl->AddRect(ra, rb, W(0.04f), 24); }
        // a card's inside: a child window from `y` down to the card's foot
        auto beginSide = [&](const char* id, ImVec2 a, ImVec2 b, float y) {
            ImGui::SetCursorScreenPos(ImVec2(a.x + pad, y));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::BeginChild(id, ImVec2(b.x - a.x - 2 * pad, b.y - pad + 4 - y), false, ImGuiWindowFlags_NoScrollbar);
            return ImGui::GetContentRegionAvail().x;
        };
        auto endSide = [&]() {
            scrollEdgeFade(IM_COL32(16, 16, 18, 255), -9);
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        };

        if (gMode == 1) {
            // VISUAL: the library on the left, the chosen visual and its controls on the right
            float bw = beginSide("##visL", la, lb, la.y + pad);
            drawVisualBody(win, bw, 1);
            endSide();
            bw = beginSide("##visR", ra, rb, ra.y + pad);
            drawVisualBody(win, bw, 2);
            endSide();
        } else if (gMode == 3) {
            // OMNISYNTH: the sounds on the left, the travelling lights and the notes on the right
            beginSide("##omL", la, lb, la.y + pad); omBody(1); endSide();
            beginSide("##omR", ra, rb, ra.y + pad); omBody(2); endSide();
        } else if (gMode == 4) {
            // ORBITS: what to add and the chosen planet on the left, play and motion on the right
            beginSide("##obL", la, lb, la.y + pad); obBody(1); endSide();
            beginSide("##obR", ra, rb, ra.y + pad); obBody(2); endSide();
        } else if (gMode == 2) {
            // ARTIFACT > Tune (Create is the composer): the dial on the left, the five readouts on the right
            if (!resonance) { beginSide("##artL", la, lb, la.y + pad); drawTunerBody(1); endSide(); }
            if (rightCard) {
                beginSide("##artR", ra, rb, ra.y + pad);
                drawTunerBody(2);
                endSide();
            }
        }

        // AUDIO: what is happening on the left (MASTER, then the five rings), every control on the right
        if (gMode == 0) {
        {
            const float w = beginSide("##audiobody", la, lb, la.y + pad - 6);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 9));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 7));
            drawWaveBody(w, true, 3);
            ImGui::PopStyleVar(2);
            endSide();
        }
        modeRow((ra.x + rb.x) / 2, ra.y + pad - 4);
        const float cardX = ra.x, cardW = sh.RW, bodyY = ra.y + pad + modeRowH;
        // presets: four equal cells across the card, word centred, underline
        // under the word — the same rhythm as the mode row above it
        const float pad = 24;                 // card inset, one value everywhere
        const float gutter = 24;              // vertical rhythm between blocks
        {
            float tx = cardX + pad, ty = bodyY, tw = cardW - 2 * pad, th = 22;
            const float chev = 28;                // "all presets" chevron at the right end
            float each = (tw - chev) / 5.0f;
            const bool tight = each < 66.0f && gFontSmall;      // a narrow card: the words a size down
            if (tight) ImGui::PushFont(gFontSmall);
            for (int t = 0; t < 5; t++) {
                ImVec2 ts = ImGui::CalcTextSize(kTabNames[t]);
                ImVec2 c0(tx + t * each, ty);
                ImGui::SetCursorScreenPos(c0);
                char id[16]; snprintf(id, sizeof(id), "##tab%d", t);
                if (ImGui::InvisibleButton(id, ImVec2(each, th))) {
                    gActiveTab = t;
                    applyPreset(kTabPreset[t]);
                }
                bool active = (t == gActiveTab);
                float wx = c0.x + (each - ts.x) / 2;
                dl->AddText(ImVec2(wx, ty), W(active ? 0.95f : (ImGui::IsItemHovered() ? 0.7f : 0.38f)), kTabNames[t]);
                if (active) dl->AddLine(ImVec2(wx, ty + th + 2), ImVec2(wx + ts.x, ty + th + 2), W(0.9f), 1.5f);
            }
            if (tight) ImGui::PopFont();
            {
                // the chevron: every preset, the strip's five included; lit
                // when the active preset is one the strip doesn't show
                ImVec2 c0(tx + tw - chev, ty);
                ImGui::SetCursorScreenPos(c0);
                if (ImGui::InvisibleButton("##tabmore", ImVec2(chev, th))) ImGui::OpenPopup("##presetmenu");
                bool lit = gActiveTab < 0, hov = ImGui::IsItemHovered();
                if (hov) ImGui::SetTooltip("all presets");
                float cxm = c0.x + chev / 2, cym = ty + th / 2 + 1;
                dl->AddTriangleFilled(ImVec2(cxm - 5, cym - 3), ImVec2(cxm + 5, cym - 3), ImVec2(cxm, cym + 3),
                                      W(lit ? 0.95f : (hov ? 0.7f : 0.38f)));
                if (lit) dl->AddLine(ImVec2(cxm - 6, ty + th + 2), ImVec2(cxm + 6, ty + th + 2), W(0.9f), 1.5f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 6));
                ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.05f, 0.05f, 0.055f, 0.98f));
                if (ImGui::BeginPopup("##presetmenu")) {
                    for (int i = 0; i < kNumPresets; i++) {
                        bool sel = i == gActivePreset;
                        if (ImGui::Selectable(kPresets[i].name, sel)) {
                            applyPreset(i);
                            gActiveTab = -1;
                            for (int t = 0; t < 5; t++) if (kTabPreset[t] == i) gActiveTab = t;
                        }
                        if (gFontSmall) ImGui::PushFont(gFontSmall);
                        ImGui::SameLine(120);
                        ImGui::TextColored(ImVec4(1, 1, 1, 0.32f), "%s", kPresetCaption[i]);
                        if (gFontSmall) ImGui::PopFont();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
            }
            {
                // the caption: what the machine is doing on this preset
                const char* cap = kPresetCaption[gActivePreset];
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                ImVec2 cs = ImGui::CalcTextSize(cap);
                dl->AddText(ImVec2(tx + (tw - cs.x) / 2, ty + th + 9), W(0.30f), cap);
                if (gFontSmall) ImGui::PopFont();
            }
        }

        {
            // the engine's parameters, the sweep, and playing a set (folded)
            const float w = beginSide("##audioctl", ra, rb, bodyY + 22 + 18 + gutter - 6);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 9));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 7));
            drawWaveBody(w, true, 4);
            ImGui::Dummy(ImVec2(0, 6));
            if (ImGui::Button(gPlayOpen ? "Play a set  v" : "Play a set  >")) gPlayOpen = !gPlayOpen;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("play the bed from a DAW, live, or from a recorded set of stems");
            if (gPlayOpen) {
                ImGui::Dummy(ImVec2(0, 4));
                ImGui::PushTextWrapPos(0.0f);
                drawPlayBody(w, 0);
                ImGui::PopTextWrapPos();
            }
            ImGui::Dummy(ImVec2(0, 12));
            ImGui::PopStyleVar(2);
            endSide();
        }
        {
            // tap/output error, if any, under the bed, above the transport
            const char* err = nullptr; ImU32 ec = IM_COL32(255, 120, 120, 200);
            if (gTapState.load() == 1 && glfwGetTime() - gTapStartT > 4.0) { err = "Waiting for the Mac's audio system... if this stays, run: sudo killall coreaudiod"; ec = IM_COL32(255, 180, 90, 220); }
            else if (gTapState.load() == 2 && !gTap.running() && !gTapErr.empty()) err = gTapErr.c_str();
            else if (!gOut.running() && !gOut.lastError.empty()) err = gOut.lastError.c_str();
            if (err) {
                if (gFontSmall) ImGui::PushFont(gFontSmall);
                const float tw = ImGui::CalcTextSize(err).x;
                dl->AddText(ImVec2(std::floor(octC.x - tw / 2), sh.bottom - 18), ec, err);
                if (gFontSmall) ImGui::PopFont();
            }
        }
        } // gMode == 0

        // ── status lights: audio signal dot, MIDI in/out (top of the canvas).
        //    The whole cluster is a button: click it for the SYSTEM HEALTH window ──
        {
            const float stX = W_ - sh.M - 12 - 44;      // the lights sit left of the header's settings dot
            // live-input guard / clip flag: the one thing worth shouting about
            // up here, because it means the felt output is being protected
            if (gInOn && gIn.running()) {
                float trim = gIn.autoTrim.load();
                bool clip = gIn.clipHold.load() > 0.0f;
                if (trim < 0.99f || clip) {
                    char tag[40];
                    if (trim < 0.99f) snprintf(tag, sizeof tag, "IN GUARD %.0f dB", 20.0f * log10f(trim));
                    else snprintf(tag, sizeof tag, "INTERFACE CLIP");
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    ImVec2 ts = ImGui::CalcTextSize(tag);
                    dl->AddText(ImVec2(stX - 20 - ts.x, (gShowDeviceNames ? 64 : 45) - ts.y / 2), IM_COL32(255, 140, 80, 255), tag);
                    if (gFontSmall) ImGui::PopFont();
                }
            }
            {
                // sound coming in: one green dot
                bool signal = gTap.running() && gTap.inputPeak.load() > 0.003f;
                ImVec2 dp(stX, 45);
                if (signal) dl->AddCircleFilled(dp, 9, IM_COL32(80, 220, 120, 45));
                dl->AddCircleFilled(dp, 4.5f, signal ? IM_COL32(80, 220, 120, 255) : W(0.20f));
                ImGui::SetCursorScreenPos(ImVec2(dp.x - 10, dp.y - 10));
                if (ImGui::InvisibleButton("##sigdot", ImVec2(20, 20))) gShowDeviceNames = !gShowDeviceNames;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip(!gListenOn.load() ? "not listening (Settings > LISTEN)  ·  click for the devices"
                                      : signal ? (gSpotifyOnly ? "hearing Spotify  ·  click for the devices" : "hearing your music  ·  click for the devices")
                                      : gTapState.load() == 1 ? "waiting for the Mac's audio system"
                                      : gSpotifyOnly ? "following only Spotify, and it is quiet  ·  click for the devices"
                                      : "no music playing on this Mac  ·  click for the devices");
            }
#ifdef __APPLE__
            // MIDI: the controller's name while one is plugged in, flashing on
            // every note in or out
            {
                double now = glfwGetTime();
                uint32_t act = gMidi.activity.load();
                if (act != gMidiActPrev) { gMidiActPrev = act; gMidiActFlashT = now; }
                uint32_t oact = gMidiOut.activity.load();
                if (oact != gOutActPrev) { gOutActPrev = oact; gOutFlashT = now; }
                bool conn = gMidi.connected();
                bool flash = now - gMidiActFlashT < 0.12 || now - gOutFlashT < 0.12;
                // the names stay hidden until the green dot is clicked: output
                // device, then the controller (flashing on every note in or out)
                if (gShowDeviceNames) {
                    std::string nm = gOut.running() && gSelDevice >= 0 && gSelDevice < (int)gDevices.size() ? gDevices[gSelDevice].name : std::string("no output");
                    if (conn) nm += "   ·   " + gMidi.deviceName();
                    if (nm.size() > 48) nm = nm.substr(0, 48);
                    if (gFontSmall) ImGui::PushFont(gFontSmall);
                    ImVec2 ts = ImGui::CalcTextSize(nm.c_str());
                    dl->AddText(ImVec2(stX - 20 - ts.x, 45 - ts.y / 2), W(flash ? 0.95f : 0.45f), nm.c_str());
                    if (gFontSmall) ImGui::PopFont();
                }
            }
#endif
        }
        } // not the composer
        } // !gMini

        ImGui::End();

        // ── render shader passes (before ImGui draw) ──
        vidFrame();
        if (gShaders.active()) {
            AudioUniforms au;
            au.level = gEngine.audioLevel.load();
            au.bass = gEngine.audioBass.load();
            au.mid = gEngine.audioMid.load();
            au.high = gEngine.audioHigh.load();
            au.sub = gEngine.audioSubBand.load();
            au.lowMid = gEngine.audioLowMidBand.load();
            au.onset = gEngine.analyzer.out.onsetFlash.load();
            conditionVisualAudio(au, ImGui::GetIO().DeltaTime);   // smoothed, softened, and eased in
            updateVisAxes();
            updateVisColour();
            au.bpm = gEngine.analyzer.out.bpm.load();
            au.spectrum = gEngine.analyzer.uiSpectrum;
            ImVec2 mp = ImGui::GetIO().MousePos;
            float mx = vp->Size.x > 0 ? mp.x / vp->Size.x : 0.5f;
            float my = vp->Size.y > 0 ? 1.0f - mp.y / vp->Size.y : 0.5f;
            float mdown = ImGui::IsMouseDown(0) ? 1.0f : 0.0f;
            if (gCircleBed && gMode == 1 && gLensR > 1.0f) {
                // Visual on the circle: the pointer acts on the picture where it
                // touches the glass (through the same fisheye), and only there
                float dx = mp.x - gLensC.x, dy = mp.y - gLensC.y, rn = std::sqrt(dx * dx + dy * dy) / gLensR;
                if (rn <= 1.0f) {
                    float asp = gShaders.renderH > 0 ? (float)gShaders.renderH / (float)gShaders.renderW : 0.5625f;
                    float ru = 0.18f * rn + 0.82f * std::asin(rn) / 1.5707963f, k = rn > 1e-4f ? ru / (rn * gLensR) : 0.0f;
                    mx = 0.5f + 0.5f * dx * k * asp; my = 0.5f - 0.5f * dy * k;
                    // and the glass is the grid too: drag turns ACROSS and UP, the wheel is DEPTH
                    if (!ImGui::IsAnyItemActive() && !ImGui::GetIO().WantCaptureMouse) {
                        if (ImGui::IsMouseDragging(0, 2.0f)) {
                            ImVec2 md = ImGui::GetIO().MouseDelta;
                            visAxisSet(0, visAxisGet(0) + md.x / (2.0f * gLensR));
                            visAxisSet(1, visAxisGet(1) - md.y / (2.0f * gLensR));
                        }
                        float wh = ImGui::GetIO().MouseWheel;
                        if (std::fabs(wh) > 0.0f) visAxisSet(2, visAxisGet(2) + wh * 0.04f);
                    }
                } else mdown = 0.0f;
            }
            gShaders.render((float)(glfwGetTime() - gShaderT0), au, mx, my, mdown);
        }

        ImGui::Render();
        int dw, dh;
        glfwGetFramebufferSize(win, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.016f, 0.016f, 0.018f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shotPath) {
            static int shotFrames = 0;
            bool wait = false;
#if defined(__APPLE__) && defined(__arm64__)
            { static int quiet = 0; quiet = cueTestBusy() ? 0 : quiet + 1; wait = quiet < 3 && glfwGetTime() < 40.0; }      // AVA_CUE_TEST: picture it after Cue has answered and the answer has been drawn
#endif
            if (getenv("AVA_PULL")) { static bool began = false; began |= gPulling.load(); wait = !began || gPulling.load(); }
            if (static const int least = getenv("AVA_SHOT_FRAMES") ? atoi(getenv("AVA_SHOT_FRAMES")) : 40; ++shotFrames >= least && !wait && !gQuit.load()) {
                std::vector<unsigned char> px((size_t)dw * dh * 3);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, dw, dh, GL_RGB, GL_UNSIGNED_BYTE, px.data());
                if (FILE* f = fopen(shotPath, "wb")) {
                    fprintf(f, "P6\n%d %d\n255\n", dw, dh);
                    for (int y = dh - 1; y >= 0; y--) fwrite(&px[(size_t)y * dw * 3], 1, (size_t)dw * 3, f);
                    fclose(f);
                }
                gQuit.store(true);
            }
        }
        glfwSwapBuffers(win);

        // ── external display/projector output ──
        for (int i = 0; i < (int)gExtWins.size(); i++) {
            GLFWwindow* e = gExtWins[i];
            if (glfwWindowShouldClose(e)) {
                glfwDestroyWindow(e);
                gExtWins.erase(gExtWins.begin() + i);
                i--;
                glfwMakeContextCurrent(win);
                continue;
            }
            glfwMakeContextCurrent(e);
            int ew, eh;
            glfwGetFramebufferSize(e, &ew, &eh);
            glViewport(0, 0, ew, eh);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            if (gShaders.active())
                gShaders.drawFullscreen(gShaders.outputTexture(), 1.0f, gEdgeFade);
            glfwSwapBuffers(e);
            glfwMakeContextCurrent(win);
        }
    }

#ifdef __APPLE__
    linkStop();
#endif
    obRecord(false); if (gObDirty > 0) saveOrbits();      // a recording still running is closed properly
    stopAudio();
    if (gTapState.load() != 1) gTap.stop();   // never touch a tap still being created
#ifdef __APPLE__
    outNoteOff();
    gMidiOut.stop();
    gMidi.stop();
    gMagenta.save();
    gMagenta.power(false);
#endif
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
#else
int main(int argc, char** argv) { (void)argc; (void)argv; return runSelfTest(); }
#endif

// ─────────────────────────────────────────────────────────────────────────
// Self-test implementation
// ─────────────────────────────────────────────────────────────────────────
#include <cstdlib>

static bool writeToneWav(const char* path, float freq, float secs, int sr = 48000) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    int n = (int)(secs * sr);
    int dataBytes = n * 2 * 2;
    unsigned char hdr[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',
                             16,0,0,0,1,0,2,0,0,0,0,0,0,0,0,0,4,0,16,0,'d','a','t','a',0,0,0,0};
    auto put32 = [&](int off, unsigned v) { for (int i = 0; i < 4; i++) hdr[off + i] = (v >> (8 * i)) & 0xff; };
    put32(4, 36 + dataBytes); put32(24, sr); put32(28, sr * 4); put32(40, dataBytes);
    fwrite(hdr, 1, 44, f);
    for (int i = 0; i < n; i++) {
        float env = std::min(1.0f, std::min(i / 4800.0f, (n - i) / 4800.0f));
        short s = (short)(0.5f * env * 32767.0f * std::sin(2.0 * M_PI * freq * i / sr));
        for (int c = 0; c < 2; c++) fwrite(&s, 2, 1, f);
    }
    fclose(f);
    return true;
}

static int runSelfTest() {
    printf("── AVA OS self-test ──\n");
    int failures = 0;

    // 1) engine DSP on synthetic material: 55 Hz pad + 120 BPM kick
    {
        Engine eng;
        eng.init();
        eng.params.syncLookaheadMs.store(0); // windows below are relative to the input
        const int block = 512, sr = 48000;
        std::vector<float> L(block), R(block);
        std::vector<float> vibBuf[NZONES];
        float* vib[NZONES];
        for (int z = 0; z < NZONES; z++) { vibBuf[z].assign(block, 0); vib[z] = vibBuf[z].data(); }
        double zoneAcc[NZONES] = {0};
        long total = 0;
        float kickPhase = 0;
        for (int b = 0; b < (int)(20.0f * sr / block); b++) {
            for (int i = 0; i < block; i++) {
                long t = (long)b * block + i;
                float pad = 0.25f * std::sin(2.0 * M_PI * 55.0 * t / sr)
                          + 0.1f * std::sin(2.0 * M_PI * 220.0 * t / sr);
                // kick every 0.5 s (120 BPM)
                float tb = std::fmod(t / (float)sr, 0.5f);
                float kick = 0;
                if (tb < 0.12f) {
                    kickPhase += 2.0f * M_PI * (90.0f - 500.0f * tb) / sr;
                    kick = 0.8f * std::exp(-tb * 30.0f) * std::sin(kickPhase);
                }
                L[i] = pad + kick;
                R[i] = pad * 0.9f + kick;
            }
            eng.process(L.data(), R.data(), vib, block);
            if (b > (int)(4.0f * sr / block)) { // skip warmup
                for (int z = 0; z < NZONES; z++)
                    for (int i = 0; i < block; i++) zoneAcc[z] += (double)vib[z][i] * vib[z][i];
                total += block;
            }
        }
        // capture tempo/key from the rhythmic section before the beatless tail
        float bpm = eng.analyzer.out.bpm.load();
        float root = eng.analyzer.out.f0Hz.load();   // lowest pitch: the 55 Hz pad
        float rootX2 = eng.analyzer.out.rootHz.load();

        // breath/dynamics: quiet ambient tail (-18 dB pad, no beat) must pull
        // vibrations down much harder than the input level drop alone
        double loudVib = 0, loudN = 0;
        for (int z = 0; z < NZONES; z++) loudVib += zoneAcc[z];
        loudN = std::max(1L, total);
        double quietAcc = 0;
        long quietN = 0;
        for (int b = 0; b < (int)(8.0f * sr / block); b++) {
            for (int i = 0; i < block; i++) {
                long t = (long)b * block + i;
                float pad = 0.03f * std::sin(2.0 * M_PI * 55.0 * t / sr); // ~-18 dB, beatless
                L[i] = pad; R[i] = pad;
            }
            eng.process(L.data(), R.data(), vib, block);
            if (b > (int)(3.0f * sr / block)) {
                for (int z = 0; z < NZONES; z++)
                    for (int i = 0; i < block; i++) quietAcc += (double)vib[z][i] * vib[z][i];
                quietN += block;
            }
        }
        float loudRms = std::sqrt(loudVib / loudN);
        float quietRms = std::sqrt(quietAcc / std::max(1L, quietN));
        float ratio = loudRms > 0 ? quietRms / loudRms : 1.0f;
        printf("breath: vib RMS loud=%.4f quiet=%.4f ratio=%.3f (input ratio 0.12) %s\n",
               loudRms, quietRms, ratio, ratio < 0.10f ? "PASS" : "FAIL");
        if (ratio >= 0.10f) failures++;

        // fade test: 8 s linear fade-out of the pad → vibration RMS per second
        // must dim smoothly (monotonic, no cliff, ends near zero)
        {
            float fadeRms[8] = {0};
            long secN = 0;
            int blocksPerSec = (int)((float)sr / block);
            for (int sec = 0; sec < 8; sec++) {
                double acc = 0;
                secN = 0;
                for (int b = 0; b < blocksPerSec; b++) {
                    for (int i = 0; i < block; i++) {
                        long t = (long)(sec * blocksPerSec + b) * block + i;
                        float fade = 1.0f - (float)(sec * blocksPerSec * block + b * block + i)
                                             / (8.0f * blocksPerSec * block);
                        float pad = 0.25f * fade * std::sin(2.0 * M_PI * 55.0 * t / sr);
                        L[i] = pad; R[i] = pad;
                    }
                    eng.process(L.data(), R.data(), vib, block);
                    for (int z = 0; z < NZONES; z++)
                        for (int i = 0; i < block; i++) acc += (double)vib[z][i] * vib[z][i];
                    secN += block;
                }
                fadeRms[sec] = std::sqrt(acc / std::max(1L, secN));
            }
            printf("fade: vib RMS/s ");
            for (int s = 0; s < 8; s++) printf("%.3f ", fadeRms[s]);
            bool mono = true;
            for (int s = 2; s < 8; s++) if (fadeRms[s] > fadeRms[s - 1] * 1.15f) mono = false;
            bool ends = fadeRms[7] < 0.10f * std::max(fadeRms[0], fadeRms[1]);
            printf("→ %s\n", (mono && ends) ? "PASS smooth dim" : "FAIL");
            if (!(mono && ends)) failures++;
        }

        // void: on hot material with hard kicks and voidAmt=1, vibration just
        // after each kick must collapse vs the open window between kicks
        {
            Engine ev;
            ev.init();
            ev.params.voidAmt.store(1.0f);
            ev.params.syncLookaheadMs.store(0);
            float kp = 0;
            double duckAcc = 0, openAcc = 0;
            long duckN = 0, openN = 0;
            for (int b = 0; b < (int)(24.0f * sr / block); b++) {
                for (int i = 0; i < block; i++) {
                    long t = (long)b * block + i;
                    float pad = 0.35f * std::sin(2.0 * M_PI * 55.0 * t / sr)
                              + 0.1f * std::sin(2.0 * M_PI * 220.0 * t / sr);
                    float tb = std::fmod(t / (float)sr, 0.5f);
                    float kick = 0;
                    if (tb < 0.12f) {
                        kp += 2.0f * M_PI * (90.0f - 500.0f * tb) / sr;
                        kick = 0.9f * std::exp(-tb * 30.0f) * std::sin(kp);
                    }
                    L[i] = pad + kick;
                    R[i] = pad + kick;
                }
                ev.process(L.data(), R.data(), vib, block);
                if (b > (int)(8.0f * sr / block)) { // let hot gate + BPM settle
                    for (int i = 0; i < block; i++) {
                        long t = (long)b * block + i;
                        float tb = std::fmod(t / (float)sr, 0.5f);
                        double e = 0;
                        for (int z = 0; z < NZONES; z++) e += (double)vib[z][i] * vib[z][i];
                        if (tb > 0.05f && tb < 0.15f) { duckAcc += e; duckN++; }
                        else if (tb > 0.35f && tb < 0.48f) { openAcc += e; openN++; }
                    }
                }
            }
            float duckRms = std::sqrt(duckAcc / std::max(1L, duckN));
            float openRms = std::sqrt(openAcc / std::max(1L, openN));
            float vr = openRms > 1e-6f ? duckRms / openRms : 1.0f;
            printf("void: RMS post-kick=%.4f open=%.4f ratio=%.3f %s\n",
                   duckRms, openRms, vr, (vr < 0.40f && openRms > 0.02f) ? "PASS" : "FAIL");
            if (!(vr < 0.40f && openRms > 0.02f)) failures++;
        }

        printf("engine: BPM=%.1f (expect ~120)  lowest pitch=%.1f Hz (expect 55)  x2=%.1f Hz\n", bpm, root, rootX2);
        bool bpmOK = bpm > 100 && bpm < 140;
        bool rootOK = root >= 53 && root <= 57 && std::fabs(rootX2 - 2 * root) < 0.5f;
        if (!bpmOK) { printf("  FAIL bpm\n"); failures++; } else printf("  PASS bpm\n");
        if (!rootOK) { printf("  FAIL root\n"); failures++; } else printf("  PASS root\n");
        static const char* zn[5] = {"HEAD", "HEART", "BELLY", "ROOT", "FEET"};
        for (int z = 0; z < NZONES; z++) {
            float rms = std::sqrt(zoneAcc[z] / std::max(1L, total));
            printf("  zone %-5s RMS=%.4f %s\n", zn[z], rms, rms > 0.02f ? "PASS" : "FAIL");
            if (rms <= 0.02f) failures++;
        }
    }

    // 2) output devices
    {
        auto devs = listOutputDevices();
        printf("output devices (%zu):\n", devs.size());
        for (auto& d : devs)
            printf("  [%u] %-40s %dch @ %.0f Hz\n", d.id, d.name.c_str(), d.channels, d.sampleRate);
        if (devs.empty()) { printf("  FAIL no output devices\n"); failures++; }
    }

    // 3) live system-audio tap: play a 440 Hz tone via afplay, verify capture
    {
        StereoRing ring;
        ring.init(48000 * 4);
        SystemTap tap;
        if (!tap.start(&ring)) {
            printf("tap: FAIL start — %s\n", tap.lastError.c_str());
            failures++;
        } else {
            printf("tap: started (agg rate %.0f Hz), playing test tone...\n", tap.tapSampleRate);
            { std::string tone = selftestTonePath();
              writeToneWav(tone.c_str(), 440.0f, 3.0f);
              playToneAsync(tone); }
            std::this_thread::sleep_for(std::chrono::milliseconds(3200));

            int avail = ring.available();
            float peak = tap.inputPeak.load();
            printf("tap: captured frames=%d  peak=%.4f\n", avail, peak);

            // dominant-frequency check via Goertzel at 440 vs 100/1000 Hz controls
            std::vector<float> L(avail), R(avail);
            ring.pop(L.data(), R.data(), avail);
            auto goertzel = [&](float f) {
                double sr = tap.tapSampleRate;
                double w = 2.0 * M_PI * f / sr, c = 2.0 * std::cos(w);
                double s0 = 0, s1 = 0, s2 = 0;
                for (int i = 0; i < avail; i++) { s0 = L[i] + c * s1 - s2; s2 = s1; s1 = s0; }
                return s1 * s1 + s2 * s2 - c * s1 * s2;
            };
            double p440 = goertzel(440), p100 = goertzel(100), p1000 = goertzel(1000);
            printf("tap: goertzel 440Hz=%.3g  100Hz=%.3g  1000Hz=%.3g\n", p440, p100, p1000);
            bool sigOK = avail > 48000 && peak > 0.01f && p440 > 10 * p100 && p440 > 10 * p1000;
            printf("  %s system-audio signal\n", sigOK ? "PASS" : "FAIL");
            if (!sigOK) failures++;
            tap.stop();
        }
    }

    printf("── self-test %s (%d failure%s) ──\n", failures ? "FAILED" : "PASSED",
           failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}

// Compile the whole ShaderClaw3 library headlessly; render the default and
// verify non-black pixels with synthetic audio uniforms.
#ifndef TEMPLE_SELFTEST_ONLY
static int runShaderTest() {
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* w = glfwCreateWindow(64, 64, "st", nullptr, nullptr);
    glfwMakeContextCurrent(w);

    ShaderHost host;
    host.renderW = 320; host.renderH = 180;
    if (!host.loadLibrary(shaderLibraryDir())) {
        printf("FAIL: %s\n", host.lastError.c_str());
        return 1;
    }
    printf("── shader test: %zu library entries ──\n", host.entries().size());
    int ok = 0;
    std::vector<std::string> fails;
    for (int i = 0; i < (int)host.entries().size(); i++) {
        if (host.load(i)) ok++;
        else fails.push_back(host.entries()[i].title + " — " +
                             host.lastError.substr(0, 90));
    }
    printf("compile: %d/%zu OK\n", ok, host.entries().size());
    for (size_t i = 0; i < fails.size() && i < 12; i++) printf("  FAIL %s\n", fails[i].c_str());
    if (fails.size() > 12) printf("  … and %zu more\n", fails.size() - 12);

    // render + AUDIO REACTIVITY check: render the same shader twice with
    // identical TIME but silent vs loud audio — the pixel difference is the
    // proof that visuals move with the music.
    auto capture = [&](int idx, bool loud, std::vector<unsigned char>& px) -> bool {
        if (!host.load(idx)) return false; // fresh state both runs
        float spec[256];
        for (int i = 0; i < 256; i++)
            spec[i] = loud ? 0.4f + 0.3f * std::sin(i * 0.1f) : 0.0f;
        AudioUniforms au;
        if (loud) {
            au.level = 0.7f; au.bass = 0.8f; au.mid = 0.5f; au.high = 0.4f;
            au.sub = 0.7f; au.lowMid = 0.5f; au.onset = 0.9f; au.bpm = 124;
        }
        au.spectrum = spec;
        for (int f = 0; f < 40; f++) host.render(f / 30.0f, au, 0.5f, 0.5f, 0);
        px.assign(320 * 180 * 4, 0);
        glBindTexture(GL_TEXTURE_2D, host.outputTexture());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return true;
    };
    // full sweep: render + reactivity for EVERY shader; emit a skip list for
    // anything that renders black so broken shaders never ship
    int reactive = 0, staticN = 0, blackN = 0, probed = 0;
    std::vector<std::string> blackList, staticList;
    FILE* skipF = fopen("/tmp/ava_skip.txt", "w");
    fprintf(skipF, "# shaders excluded by full sweep (rendered black)\n");
    for (int li = 0; li < (int)host.entries().size(); li++) {
        const std::string& pf = host.entries()[li].file;
        std::vector<unsigned char> a, b;
        if (!capture(li, false, a) || !capture(li, true, b)) {
            blackN++;
            blackList.push_back(pf + " (compile)");
            fprintf(skipF, "%s\n", pf.c_str());
            continue;
        }
        probed++;
        long sumB = 0; double diff = 0;
        for (size_t i = 0; i < b.size(); i += 4) {
            sumB += b[i] + b[i + 1] + b[i + 2];
            diff += std::abs((int)b[i] - (int)a[i]) + std::abs((int)b[i + 1] - (int)a[i + 1]);
        }
        double diffAvg = diff / (b.size() / 4);
        if (sumB <= 100000) {
            blackN++;
            blackList.push_back(pf);
            fprintf(skipF, "%s\n", pf.c_str());
        } else if (diffAvg > 1.0) {
            reactive++;
        } else {
            staticN++;
            staticList.push_back(pf);
        }
        if ((li % 20) == 0) { printf("  … %d/%zu\n", li, host.entries().size()); fflush(stdout); }
    }
    fclose(skipF);
    printf("sweep: %d probed → %d REACTIVE · %d static · %d black/broken\n",
           probed, reactive, staticN, blackN);
    for (auto& s : blackList) printf("  BLACK  %s\n", s.c_str());
    for (auto& s : staticList) printf("  STATIC %s\n", s.c_str());
    printf("skip list written: /tmp/ava_skip.txt (%d entries)\n", blackN);
    bool renderOK = probed > 0;
    bool pass = ok > (int)host.entries().size() * 8 / 10 && renderOK &&
                reactive > probed * 7 / 10;
    printf("── shader test %s ──\n", pass ? "PASSED" : "FAILED");
    glfwDestroyWindow(w);
    glfwTerminate();
    return pass ? 0 : 1;
}
#endif

// Full live chain on a named device: tap → engine → routed output.
// --ping <ch> [<ch>...] [--secs N]: raw full-scale 45 Hz burst on the given
// 1-based UMC1820 outputs, one after another, with the interface's own
// per-output volume/mute state printed so a dead jack can be told from a
// dead amp. Zone routing is bypassed entirely.
// --intest [device substring]: open an input device (default: the Mac's
// default input) with the live-input unit for 4 s and print the peak seen,
// headlessly — the frame-loop log stalls when the display sleeps
static int runInputTest(const char* devName) {
    auto ins = listInputDevices();
    printf("input devices:\n");
    for (auto& d : ins) printf("  %-40s %2d in  %.0f Hz\n", d.name.c_str(), d.channels, d.sampleRate);
    unsigned dev = 0; std::string name;
    if (devName) { for (auto& d : ins) if (d.name.find(devName) != std::string::npos) { dev = d.id; name = d.name; break; } }
    else { dev = defaultInputDevice(); for (auto& d : ins) if (d.id == dev) name = d.name; }
    if (!dev) { printf("FAIL: no such input device\n"); return 1; }
    int auth = micAuthStatus();
    printf("microphone permission: %s\n", auth == 2 ? "allowed" : auth == 0 ? "not asked yet" : "DENIED");
    StereoRing ring; ring.init(48000);
    InputUnit in;
    if (!in.start(dev, &ring)) { printf("FAIL: %s\n", in.lastError.c_str()); return 1; }
    printf("listening on %s (%d inputs) for 4 s...\n", name.c_str(), in.deviceChannels);
    float pk = 0; long frames = 0;
    std::vector<float> L(512), R(512);
    for (int t = 0; t < 800; t++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));   // no run loop on purpose: the HAL must not need ours
        pk = std::max(pk, in.peak.load());
        frames += ring.pop(L.data(), R.data(), 512);
    }
    long cbs = in.cbCount.load(); int le = in.lastErr.load();
    in.stop();
    printf("device rate %.0f Hz  callbacks %ld  last render status %d\n", in.hwRate, cbs, le);
    printf("frames captured %ld (%.1f s)  peak %.4f  %s\n", frames, frames / 48000.0, pk,
           frames < 48000 ? "FAIL: no audio callbacks" : pk > 0.01f ? "PASS: signal" : "silent (callbacks fine, nothing heard)");
    return frames < 48000 ? 1 : 0;
}

// --stereotest: does STEREO mode place the low end by side? Feed a 45 Hz
// bass hard LEFT for 4 s, then hard RIGHT for 4 s, then centred for 4 s, and
// print each zone's RMS in each phase (warm-up skipped). STEREO puts
// HEAD + BELLY on the left and HEART + BUTT on the right.
static int runStereoTest() {
    const int sr = 48000, blk = 512;
    Engine eng; eng.init();
    eng.params.engineMode.store(3);
    eng.params.syncLookaheadMs.store(0.0f);
    std::vector<float> L(blk), R(blk), vib[NZONES];
    float* out[NZONES];
    for (int z = 0; z < NZONES; z++) { vib[z].assign(blk, 0); out[z] = vib[z].data(); }
    double acc[3][NZONES] = {{0}}; long cnt[3] = {0};
    double ph = 0;
    const char* phaseName[3] = {"LEFT ", "RIGHT", "CENTRE"};
    for (long f = 0; f < 12L * sr; f += blk) {
        int phase = (int)(f / (4L * sr));
        for (int i = 0; i < blk; i++) {
            float s = (float)std::sin(ph) * 0.5f; ph += 2 * M_PI * 45.0 / sr;
            L[i] = phase == 0 ? s : phase == 1 ? 0.0f : s;
            R[i] = phase == 1 ? s : phase == 0 ? 0.0f : s;
        }
        eng.process(L.data(), R.data(), out, blk);
        double tIn = (f % (4L * sr)) / (double)sr;
        if (tIn > 2.0) {                         // measure the second half of each phase
            for (int z = 0; z < NZONES; z++) for (int i = 0; i < blk; i++) acc[phase][z] += (double)out[z][i] * out[z][i];
            cnt[phase] += blk;
        }
    }
    static const char* zn[NZONES] = {"HEAD", "HEART", "BELLY", "BUTT", "FEET"};
    printf("STEREO mode · 45 Hz bass · zone RMS\n%-7s", "");
    for (int z = 0; z < NZONES; z++) printf("%8s", zn[z]);
    printf("\n");
    for (int p = 0; p < 3; p++) {
        printf("%-7s", phaseName[p]);
        for (int z = 0; z < NZONES; z++) printf("%8.3f", std::sqrt(acc[p][z] / std::max(1L, cnt[p])));
        printf("\n");
    }
    // verdict: left rings should beat right rings when the bass is left, and vice versa
    double lRings0 = std::sqrt(acc[0][HEAD]) + std::sqrt(acc[0][BELLY]), rRings0 = std::sqrt(acc[0][HEART]) + std::sqrt(acc[0][ROOT]);
    double lRings1 = std::sqrt(acc[1][HEAD]) + std::sqrt(acc[1][BELLY]), rRings1 = std::sqrt(acc[1][HEART]) + std::sqrt(acc[1][ROOT]);
    double sep0 = lRings0 / std::max(1e-9, rRings0), sep1 = rRings1 / std::max(1e-9, lRings1);
    printf("separation  bass-left: left rings / right rings = %.2fx   bass-right: right / left = %.2fx\n", sep0, sep1);
    bool ok = sep0 > 1.5 && sep1 > 1.5;
    printf("%s stereo placement\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

// --bedtest [device substring]: capture a live set from a multichannel input
// device for 3 s and run it through the output path with the master at 0
// (nothing reaches the bed) — exercises BedInput, the hybrid mix and the
// look-ahead alignment headlessly
static int runBedTest(const char* devName) {
    auto ins = listInputDevices();
    printf("input devices:\n");
    for (auto& d : ins) printf("  %-40s %2d in  %.0f Hz\n", d.name.c_str(), d.channels, d.sampleRate);
    // the device named, else the one with the most inputs (a 2-channel
    // device still exercises the path: its missing zones read as silence)
    const OutDevice* in = nullptr;
    for (auto& d : ins) {
        if (devName && d.name.find(devName) == std::string::npos) continue;
        if (d.channels >= 2 && (!in || d.channels > in->channels)) in = &d;
    }
    if (!in) { printf("FAIL: no input device with 2+ channels\n"); return 1; }
    if (in->channels < BedInput::kCh) printf("note: %d inputs only — zones beyond the device read as silence\n", in->channels);
    auto outs = listOutputDevices();
    const OutDevice* out = nullptr;
    for (auto& d : outs) if (!out || d.channels > out->channels) out = &d;
    if (!out) { printf("FAIL: no output device\n"); return 1; }
    printf("live set: %s (%d in) -> %s (%d out), master 0\n", in->name.c_str(), in->channels, out->name.c_str(), out->channels);
    Engine eng; eng.init();
    eng.params.masterVolume.store(0.0f);
    StereoRing ring; ring.init(48000);
    OutputUnit o;
    BedInput bed;
    o.bed = &bed;
    if (!o.start(out->id, &eng, &ring)) { printf("FAIL output: %s\n", o.lastError.c_str()); return 1; }
    if (!bed.start(in->id)) { printf("FAIL input: %s\n", bed.lastError.c_str()); o.stop(); return 1; }
    bed.zoneFromDaw[BELLY].store(0);        // one zone left to the engine: the hybrid + alignment path
    float pk[BedInput::kCh] = {0};
    for (int t = 0; t < 30; t++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        for (int c = 0; c < BedInput::kCh; c++) pk[c] = std::max(pk[c], bed.peak[c].load());
    }
    int avail = bed.ring.available();
    bed.stop(); o.stop();
    printf("captured 3 s · ring backlog %d frames (%.1f ms)\n", avail, avail / 48.0);
    static const char* names[BedInput::kCh] = {"MUSIC L", "MUSIC R", "HEAD", "HEART", "BELLY", "BUTT", "FEET"};
    for (int c = 0; c < BedInput::kCh; c++) printf("  %-8s peak %.3f%s\n", names[c], pk[c], c == 2 + BELLY ? "  (engine-filled)" : "");
    bool ok = avail < 48000 * 0.5;          // queue stayed tight: the output thread was consuming
    printf("%s bed input path\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

// the bed over Wi-Fi: find it, send it four seconds of silence, and see
// whether it answers. Silent on purpose: nothing moves on the bed.
static int runAirTest() {
#ifndef __APPLE__
    printf("SKIP: the Wi-Fi bed output is only available on macOS\n");
    return 1;
#else
    const OutDevice* bed = nullptr;
    std::vector<OutDevice> devs;
    for (int tries = 0; tries < 8 && !bed; tries++) {
        devs = listOutputDevices();
        for (auto& d : devs) if (d.id == air::kDeviceId) bed = &d;
        if (!bed) std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (!bed) { printf("FAIL: no bed announced itself on the network\n"); return 1; }
    std::string ip; air::bedFound(nullptr, &ip);
    printf("output list has: %s · %dch @ %.0f Hz (at %s)\n", bed->name.c_str(), bed->channels, bed->sampleRate, ip.c_str());
    Engine eng; eng.init();
    eng.params.masterVolume.store(0.0f);
    StereoRing ring; ring.init(48000);
    OutputUnit o;
    if (!o.start(bed->id, &eng, &ring)) { printf("FAIL output: %s\n", o.lastError.c_str()); return 1; }
    std::this_thread::sleep_for(std::chrono::milliseconds(4000));
    bool ok = air::linked();
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    o.stop();
    printf("%s bed over Wi-Fi: the Pi %s\n", ok ? "PASS" : "FAIL", ok ? "is answering the stream" : "did not answer");
    return ok ? 0 : 1;
#endif
}

// --apptaptest [bundle id] [seconds]: follow one app alone (Spotify by default)
// and print what arrives each second. Start the app's sound part way through
// to see the tap find it.
static int runAppTapTest(const char* bundle, float secs) {
#ifdef __APPLE__
    SystemTap tap; StereoRing ring;
    tap.onlyBundle = bundle;
    tap.start(&ring);
    printf("following %s: %s\n", bundle, tap.running() ? "tapped" : tap.waiting.load() ? "waiting for it to open its sound" : tap.lastError.c_str());
    float top = 0;
    for (int i = 0; i < (int)(secs * 10); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (tap.procsChanged.exchange(false) && tap.targetChanged()) {
            tap.stop();
            tap.start(&ring);
            printf("  its sound changed: %s\n", tap.running() ? "tapped" : tap.waiting.load() ? "waiting" : tap.lastError.c_str());
        }
        top = std::max(top, tap.inputPeak.load());
        if (i % 10 == 9) { printf("  %2ds  peak %.6f%s\n", i / 10 + 1, top, tap.running() ? "" : "  (no tap)"); top = 0; }
        float jl[1024], jr[1024]; while (ring.pop(jl, jr, 1024) > 0) {}
    }
    tap.stop();
    return 0;
#else
    (void)bundle; (void)secs; printf("macOS only\n"); return 1;
#endif
}

static int runPing(int argc, char** argv) {
    std::vector<int> chans;
    float secs = 6.0f;
    for (int i = 0; i < argc; i++) {
        if (std::strcmp(argv[i], "--secs") == 0 && i + 1 < argc) secs = (float)atof(argv[++i]);
        else chans.push_back(atoi(argv[i]));
    }
    auto devs = listOutputDevices();
    const OutDevice* target = nullptr;
    for (auto& d : devs)
        if (d.channels >= 7 && d.id != air::kDeviceId) { target = &d; break; }
    if (!target) { printf("FAIL: no multichannel interface\n"); return 1; }
    printf("device: %s · %dch @ %.0f Hz\n", target->name.c_str(), target->channels,
           target->sampleRate);
#ifdef __APPLE__
    for (UInt32 el = 0; el <= (UInt32)target->channels; el++) {
        AudioObjectPropertyAddress va = {kAudioDevicePropertyVolumeScalar,
                                         kAudioObjectPropertyScopeOutput, el};
        AudioObjectPropertyAddress ma = {kAudioDevicePropertyMute,
                                         kAudioObjectPropertyScopeOutput, el};
        Float32 v = -1; UInt32 m = 99, sz = sizeof(v);
        bool hv = AudioObjectHasProperty(target->id, &va) &&
                  AudioObjectGetPropertyData(target->id, &va, 0, nullptr, &sz, &v) == noErr;
        sz = sizeof(m);
        bool hm = AudioObjectHasProperty(target->id, &ma) &&
                  AudioObjectGetPropertyData(target->id, &ma, 0, nullptr, &sz, &m) == noErr;
        if (hv || hm)
            printf("  hw out %-2u  vol=%s  mute=%s\n", el, hv ? std::to_string(v).c_str() : "n/a",
                   hm ? (m ? "YES" : "no") : "n/a");
    }
#endif
    Engine eng; eng.init();
    eng.params.masterVolume.store(0.0f); // silence the zone/music chain; ping only
    StereoRing ring; ring.init(48000);
    OutputUnit out;
    if (!out.start(target->id, &eng, &ring)) {
        printf("FAIL output: %s\n", out.lastError.c_str());
        return 1;
    }
    for (int c1 : chans) {
        int c = c1 - 1;
        if (c < 0 || c >= out.activeChannels) { printf("skip ch %d (device has %d)\n", c1, out.activeChannels); continue; }
        printf("PING ch %d for %.0f s ...", c1, secs); fflush(stdout);
        float left = secs;
        float pk = 0;
        while (left > 0) {
            out.ping(c); // 0.9 s bursts back to back
            std::this_thread::sleep_for(std::chrono::milliseconds(850));
            pk = std::max(pk, out.chanPeak[c].load());
            left -= 0.85f;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        printf(" sent peak=%.2f\n", pk);
    }
    out.stop();
    return 0;
}

// --padtest: replicate an octagon click on every ring in silence (PURE patch,
// middle slice) and report the pad frequency + what reaches the interface
static int runPadTest() {
    auto devs = listOutputDevices();
    const OutDevice* target = nullptr;
    for (auto& d : devs) if (d.channels >= 7 && d.id != air::kDeviceId) { target = &d; break; }
    if (!target) { printf("FAIL: no multichannel interface\n"); return 1; }
    Engine eng; eng.init();
    StereoRing ring; ring.init(48000);
    OutputUnit out;
    if (!out.start(target->id, &eng, &ring)) { printf("FAIL output: %s\n", out.lastError.c_str()); return 1; }
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    static const char* zn[NZONES] = {"HEAD", "HEART", "BELLY", "ROOT", "FEET"};
    bool ok = true;
    for (int z = 0; z < NZONES; z++) {
        float hz = std::min(zoneSweetHi(z), std::min(45.0f, eng.zoneHz[z].load()) * std::pow(2.0f, 4 / 8.0f));
        eng.params.padHz[z].store(hz);
        eng.params.padVel[z].store(0.55f + 0.45f * 0.5f);
        eng.params.padGate[z].store(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        int ch = eng.params.zoneChan[z].load(), ch2 = eng.params.zoneChan2[z].load();
        float pk = ch >= 0 ? out.chanPeak[ch].load() : 0;
        float pk2 = ch2 >= 0 ? out.chanPeak[ch2].load() : -1;
        float m = eng.meter[2 + z].load();
        eng.params.padGate[z].store(0);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        bool zok = pk > 0.05f;
        printf("  click %-5s carrier %6.1f Hz -> pad %6.1f Hz  meter=%.2f  ch %d peak=%.3f%s  %s\n",
               zn[z], eng.zoneHz[z].load(), hz, m, ch + 1, pk,
               pk2 >= 0 ? (std::string("  ch ") + std::to_string(ch2 + 1) + " peak=" + std::to_string(pk2).substr(0, 5)).c_str() : "",
               zok ? "OK" : "SILENT");
        ok = ok && zok;
    }
    out.stop();
    return ok ? 0 : 1;
}

// --soundtest: every voice struck on HEART (and full-body ones everywhere),
// then every VFX preset played through the sequencer, checking each produces
// output on the interface. Uses the global engine so the sequencer works.
static int runSoundTest() {
    glfwInit(); // the sequencer clocks off glfwGetTime
    auto devs = listOutputDevices();
    const OutDevice* target = nullptr;
    for (auto& d : devs) if (d.channels >= 7 && d.id != air::kDeviceId) { target = &d; break; }
    if (!target) { printf("FAIL: no multichannel interface\n"); return 1; }
    gEngine.init();
    gRing.init(48000);
    OutputUnit out;
    if (!out.start(target->id, &gEngine, &gRing)) { printf("FAIL output: %s\n", out.lastError.c_str()); return 1; }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    bool ok = true;
    auto peakZone = [&](int z) { int c = gEngine.params.zoneChan[z].load(); return c >= 0 ? out.chanPeak[c].load() : 0.0f; };
    auto settle = [&](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    printf("voices:\n");
    for (int p = 0; p < NPATCHES; p++) {
        const PadPatchDef& pd = kPadPatches[p];
        for (int z = 0; z < NZONES; z++) gEngine.params.padGate[z].store(0);
        settle(400);
        gEngine.params.padPatch.store(p);
        midiStrikeZone(HEART, 0.95f, pd.baseHz > 0 ? pd.baseHz : 55.0f, p);
        float pk = 0;
        int ms = pd.atkS > 1.0f ? 2500 : 350;
        for (int t = 0; t < ms; t += 50) { settle(50); pk = std::max(pk, peakZone(HEART)); }
        gEngine.params.padGate[HEART].store(0);
        bool vok = pk > 0.05f;
        printf("  %-10s %-9s peak=%.3f %s\n", pd.name, kPadCategoryNames[pd.cat], pk, vok ? "OK" : "SILENT");
        ok = ok && vok;
    }
    settle(1500);
    printf("vfx:\n");
    buildVfx();
    for (int i = 0; i < (int)gVfx.size(); i++) {
        for (int z = 0; z < NZONES; z++) gEngine.params.padGate[z].store(0);
        settle(400);
        double t0 = glfwGetTime();
        fireVfx(i);
        float pk[NZONES] = {0};
        int zonesHit = 0;
        double len = gVfx[i].length + 0.3;
        while (glfwGetTime() - t0 < len) {
            double now = glfwGetTime();
            float dt = 0.016f;
            advanceSequencer(now);
            for (int z = 0; z < NZONES; z++)
                if (gTestPulse[z] > 0.0f) { gTestPulse[z] -= dt; if (gTestPulse[z] <= 0.0f) gEngine.params.padGate[z].store(0); }
            for (int z = 0; z < NZONES; z++) pk[z] = std::max(pk[z], peakZone(z));
            settle(16);
        }
        for (int z = 0; z < NZONES; z++) if (pk[z] > 0.05f) zonesHit++;
        int zonesScored = 0; { bool seen[NZONES] = {false}; for (auto& st : gVfx[i].steps) seen[st.zone] = true; for (int z = 0; z < NZONES; z++) if (seen[z]) zonesScored++; }
        bool vok = zonesHit >= zonesScored;
        printf("  %-16s %-5s zones %d/%d  peaks H=%.2f He=%.2f B=%.2f R=%.2f F=%.2f %s\n", gVfx[i].name,
               gVfx[i].tuner ? "TUNER" : "VFX", zonesHit, zonesScored, pk[0], pk[1], pk[2], pk[3], pk[4], vok ? "OK" : "MISSED");
        ok = ok && vok;
    }
    out.stop();
    printf("── sound test %s ──\n", ok ? "PASSED" : "FAILED");
    return ok ? 0 : 1;
}

// --splittest [file.wav]: run a stereo track (or a synthetic 3-layer song)
// through both engines offline and report, per zone, the dominant frequency
// and the cross-correlation between zone outputs. Lower correlation =
// the zones are carrying different material. No audio device needed.
static int runSplitTest(const char* wavPath) {
    const int sr = 48000;
    std::vector<float> L, R;
    if (wavPath) {
        FILE* f = fopen(wavPath, "rb");
        if (!f) { printf("FAIL: cannot open %s\n", wavPath); return 1; }
        unsigned char hdr[12]; if (fread(hdr, 1, 12, f) != 12) { fclose(f); return 1; }
        int ch = 2, bits = 16, rate = 48000; long dataLen = 0;
        while (true) {
            unsigned char ck[8]; if (fread(ck, 1, 8, f) != 8) break;
            uint32_t len = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((uint32_t)ck[7] << 24);
            if (std::memcmp(ck, "fmt ", 4) == 0) {
                unsigned char fm[16]; fread(fm, 1, 16, f);
                ch = fm[2] | (fm[3] << 8); rate = fm[4] | (fm[5] << 8) | (fm[6] << 16) | (fm[7] << 24); bits = fm[14] | (fm[15] << 8);
                fseek(f, len - 16, SEEK_CUR);
            } else if (std::memcmp(ck, "data", 4) == 0) { dataLen = len; break; }
            else fseek(f, len + (len & 1), SEEK_CUR);
        }
        if (dataLen <= 0 || bits != 16) { printf("FAIL: need 16-bit PCM wav\n"); fclose(f); return 1; }
        std::vector<int16_t> pcm(dataLen / 2); fread(pcm.data(), 2, pcm.size(), f); fclose(f);
        long frames = (long)pcm.size() / ch;
        for (long i = 0; i < frames; i++) {
            L.push_back(pcm[i * ch] / 32768.0f);
            R.push_back(pcm[i * ch + (ch > 1 ? 1 : 0)] / 32768.0f);
        }
        printf("track: %s  %ld s  %d ch  %d Hz%s\n", wavPath, frames / rate, ch, rate, rate != sr ? "  (rate mismatch, treated as 48k)" : "");
    } else {
        // synthetic song: bass line (4 notes), kick on beats, a vocal-range
        // melody (6 notes, different rhythm) and a high lead (own rhythm)
        int secs = 24; L.assign((size_t)secs * sr, 0); R = L;
        static const float bassN[4] = {55.0f, 65.4f, 73.4f, 49.0f};
        static const float vocN[6] = {329.6f, 392.0f, 440.0f, 349.2f, 293.7f, 392.0f};
        static const float leadN[5] = {1318.5f, 1568.0f, 1174.7f, 1760.0f, 1046.5f};
        double pb = 0, pv = 0, pl = 0;
        for (long i = 0; i < (long)L.size(); i++) {
            double t = (double)i / sr;
            float bass = std::sin(pb) * 0.5f; pb += 2 * M_PI * bassN[(int)(t / 2.0) % 4] / sr;
            float beat = std::fmod(t, 0.5);
            float kick = std::sin(2 * M_PI * (50 + 80 * std::exp(-beat * 30)) * beat) * std::exp(-beat * 18) * 0.8f;
            float vn = vocN[(int)(t / 0.75) % 6]; float ve = 0.5f + 0.5f * std::sin(2 * M_PI * 1.3333 * t);
            float voc = std::sin(pv) * 0.3f * ve; pv += 2 * M_PI * vn / sr;
            float ln = leadN[(int)(t / 0.4) % 5]; float le = std::fmod(t, 0.4) < 0.2 ? 1.0f : 0.15f;
            float lead = std::sin(pl) * 0.2f * le; pl += 2 * M_PI * ln / sr;
            L[i] = bass + kick + voc * 0.9f + lead * 1.1f;
            R[i] = bass + kick + voc * 1.1f + lead * 0.9f;
        }
        printf("track: synthetic 24 s (bass line · kick · vocal melody · lead)\n");
    }
    static const char* zn[NZONES] = {"HEAD", "HEART", "BELLY", "ROOT", "FEET"};
    static const char* modeName[5] = {"SYNTH", "SPLIT", "MONO", "STEREO", "BODY"};
    for (int mode = 0; mode < 5; mode++) {
        Engine eng; eng.init();
        eng.params.engineMode.store(mode);
        const int blk = 512;
        std::vector<float> zbuf[NZONES]; float* vib[NZONES];
        for (int z = 0; z < NZONES; z++) { zbuf[z].resize(blk); vib[z] = zbuf[z].data(); }
        long total = (long)L.size(), skip = std::min<long>(total / 3, 6L * sr); // let AGC/warmup settle
        std::vector<float> outZ[NZONES];
        for (long pos = 0; pos + blk <= total; pos += blk) {
            eng.process(&L[pos], &R[pos], vib, blk);
            if (pos >= skip) for (int z = 0; z < NZONES; z++) outZ[z].insert(outZ[z].end(), zbuf[z].begin(), zbuf[z].end());
        }
        printf("── %s ──\n", modeName[mode]);
        long N = (long)outZ[0].size();
        float rms[NZONES], domHz[NZONES];
        for (int z = 0; z < NZONES; z++) {
            double e = 0; for (long i = 0; i < N; i++) e += outZ[z][i] * outZ[z][i];
            rms[z] = std::sqrt(e / std::max<long>(N, 1));
            // dominant frequency by zero-crossing rate over the whole take
            long zc = 0; for (long i = 1; i < N; i++) if ((outZ[z][i] >= 0) != (outZ[z][i - 1] >= 0)) zc++;
            domHz[z] = 0.5f * zc * sr / (float)std::max<long>(N, 1);
        }
        // pitch variety: how many distinct notes each zone plays (0.5 s windows)
        for (int z = 0; z < NZONES; z++) {
            std::vector<int> notes; int win = sr / 2;
            for (long w0 = 0; w0 + win <= N; w0 += win) {
                long zc = 0; double e = 0;
                for (long i = w0 + 1; i < w0 + win; i++) { if ((outZ[z][i] >= 0) != (outZ[z][i - 1] >= 0)) zc++; e += outZ[z][i] * outZ[z][i]; }
                if (std::sqrt(e / win) < 0.02f) continue;
                float hz = 0.5f * zc * sr / (float)win;
                int note = (int)std::lround(12.0f * std::log2(std::max(hz, 20.0f) / 55.0f));
                if (std::find(notes.begin(), notes.end(), note) == notes.end()) notes.push_back(note);
            }
            printf("  %-6s rms=%.3f  dominant %5.1f Hz  distinct notes=%d\n", zn[z], rms[z], domHz[z], (int)notes.size());
        }
        // envelope correlation between zones (50 ms RMS envelopes): 1 = same rhythm
        int ew = sr / 20; long M = N / ew;
        std::vector<float> env[NZONES];
        for (int z = 0; z < NZONES; z++) for (long m = 0; m < M; m++) {
            double e = 0; for (int i = 0; i < ew; i++) e += outZ[z][m * ew + i] * outZ[z][m * ew + i];
            env[z].push_back(std::sqrt(e / ew));
        }
        auto corr = [&](int a, int b) {
            double ma = 0, mb = 0; for (long m = 0; m < M; m++) { ma += env[a][m]; mb += env[b][m]; } ma /= M; mb /= M;
            double sab = 0, saa = 0, sbb = 0;
            for (long m = 0; m < M; m++) { double da = env[a][m] - ma, db = env[b][m] - mb; sab += da * db; saa += da * da; sbb += db * db; }
            return saa > 0 && sbb > 0 ? sab / std::sqrt(saa * sbb) : 1.0;
        };
        double sum = 0; int cnt = 0;
        printf("  rhythm correlation:");
        for (int a = 0; a < NZONES; a++) for (int b = a + 1; b < NZONES; b++) { double c = corr(a, b); sum += c; cnt++; }
        printf("  mean %.2f  (HEAD-FEET %.2f · HEART-ROOT %.2f · BELLY-HEART %.2f)\n", sum / cnt, corr(HEAD, FEET), corr(HEART, ROOT), corr(BELLY, HEART));
    }
    return 0;
}

static int runRouteTest(const char* devSub) {
    printf("── route test: \"%s\" ──\n", devSub);
    auto devs = listOutputDevices();
    const OutDevice* target = nullptr;
    for (auto& d : devs)
        if (d.name.find(devSub) != std::string::npos) { target = &d; break; }
    if (!target) { printf("FAIL: no output device matching \"%s\"\n", devSub); return 1; }
    printf("device: %s · %dch @ %.0f Hz\n", target->name.c_str(), target->channels,
           target->sampleRate);

    Engine eng; eng.init();
    eng.params.engineMode.store(0); // hardware check on the tonal engine (a test tone has no drum layer)
    StereoRing ring; ring.init(48000);
    SystemTap tap;
    if (!tap.start(&ring)) { printf("FAIL tap: %s\n", tap.lastError.c_str()); return 1; }

    OutputUnit out;
    if (!out.start(target->id, &eng, &ring)) {
        printf("FAIL output: %s\n", out.lastError.c_str());
        tap.stop();
        return 1;
    }
    printf("output running: %d channels active\n", out.activeChannels);
    printf("routing: music → ch %d-%d · zones → ch %d(+%d)/%d/%d/%d/%d\n",
           eng.params.musicChanL.load() + 1, eng.params.musicChanL.load() + 2,
           eng.params.zoneChan[0].load() + 1, eng.params.zoneChan2[0].load() + 1,
           eng.params.zoneChan[1].load() + 1,
           eng.params.zoneChan[2].load() + 1, eng.params.zoneChan[3].load() + 1,
           eng.params.zoneChan[4].load() + 1);

    { std::string tone = selftestTonePath();
      writeToneWav(tone.c_str(), 440.0f, 3.0f);
      playToneAsync(tone); }
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
    float inPeak = tap.inputPeak.load();
    float zonePk[NZONES];
    for (int z = 0; z < NZONES; z++) zonePk[z] = eng.meter[2 + z].load();
    printf("live: input peak=%.4f  zone meters H=%.2f He=%.2f B=%.2f R=%.2f F=%.2f\n",
           inPeak, zonePk[0], zonePk[1], zonePk[2], zonePk[3], zonePk[4]);
    bool ok = inPeak > 0.005f;
    for (int z = 0; z < NZONES; z++) ok = ok && zonePk[z] > 0.01f;

    // ring isolation: solo each zone in turn with a pulse and confirm only its
    // interface channel carries signal while the tone keeps feeding the engine
    printf("solo pass (music still playing):\n");
    { std::string tone = selftestTonePath();
      writeToneWav(tone.c_str(), 440.0f, 6.0f);
      playToneAsync(tone); }
    static const char* zn[NZONES] = {"HEAD", "HEART", "BELLY", "ROOT", "FEET"};
    for (int z = 0; z < NZONES; z++) {
        eng.params.soloZone.store(z);
        eng.params.padHz[z].store(55.0f);
        eng.params.padVel[z].store(1.0f);
        eng.params.padGate[z].store(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        float mine = 0, leak = 0;
        int ch = eng.params.zoneChan[z].load();
        int ch2 = eng.params.zoneChan2[z].load();
        if (ch >= 0) mine = out.chanPeak[ch].load();
        if (ch2 >= 0) mine = std::min(mine, out.chanPeak[ch2].load()); // both sends must carry it
        for (int o = 0; o < NZONES; o++) {
            int oc = eng.params.zoneChan[o].load(), oc2 = eng.params.zoneChan2[o].load();
            if (o != z && oc >= 0) leak = std::max(leak, out.chanPeak[oc].load());
            if (o != z && oc2 >= 0) leak = std::max(leak, out.chanPeak[oc2].load());
        }
        eng.params.padGate[z].store(0);
        bool zok = mine > 0.01f && leak < 0.002f;
        if (ch2 >= 0)
            printf("  solo %-5s ch %d+%d peak=%.4f  others max=%.5f  %s\n", zn[z], ch + 1,
                   ch2 + 1, mine, leak, zok ? "PASS" : "FAIL");
        else
            printf("  solo %-5s ch %d peak=%.4f  others max=%.5f  %s\n", zn[z], ch + 1, mine,
                   leak, zok ? "PASS" : "FAIL");
        ok = ok && zok;
    }
    eng.params.soloZone.store(-1);
    // channel finder: raw ping on the last device channel must reach only it
    {
        int pc = out.activeChannels - 1;
        out.ping(pc);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        float mine = out.chanPeak[pc].load();
        printf("ping ch %d peak=%.4f %s\n", pc + 1, mine, mine > 0.3f ? "PASS" : "FAIL");
        ok = ok && mine > 0.3f;
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
    }
    out.stop(); tap.stop();
    printf("── route test %s ──\n", ok ? "PASSED" : "FAILED");
    return ok ? 0 : 1;
}
