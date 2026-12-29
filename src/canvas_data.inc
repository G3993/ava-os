#include <array>
// AVA OS — what the canvas shows. Included once in main.cpp, after agent_band_glue.inc.
// The model writes ONE mix, not a track per instrument. So each lane is a reading: how much of the instrument is
// in the blend right now, times what is measured in the part of the spectrum that kind of instrument lives in.
// To the right of the pen is the plan: when each instrument is due to play (the piece and the band's next turns).
static SoundCanvas gCanvas = [] { SoundCanvas c; c.bg[0] = 0.012f; c.bg[1] = 0.016f; c.bg[2] = 0.030f; return c; }();
static SoundCanvas gOrbs = [] { SoundCanvas c; c.bg[0] = c.bg[1] = c.bg[2] = 0.055f; return c; }();      // the instruments as solids, nine across: the five that play, then every recorded sound
static std::map<std::string, std::array<float, 3>> gCvOwn;      // a colour you gave an instrument
static int gCvForce = -1;                                       // screenshots: AVA_CANVAS_LAYOUT=0 mono, 1 stereo, 2 spatial
static int gCvPal = 0;                   // which set of colours
static float gCvPen = 0.46f;             // where the needle stands, 0 .. 1 of the width: drag it
static bool gCanvasOn = true;            // Create > play: the canvas, or the big bed
static std::map<std::string, int> gCanvasTex;      // a sound's texture, where you chose another one
struct CanvasLib { const char* group; const char* t[12]; };
static const CanvasLib kCanvasLib[] = {
    {"Instruments", {"grand piano, soft", "nylon guitar, fingerpicked", "harp, slow and open", "kalimba, soft and slow", "hand chimes, sparse and soft", "wine glasses, long and pure"}},
    {"Drums",     {"drum kit, soft", "frame drum, slow", "hand drums, warm", "shaker, light", "metronome"}},
    {"Synths",    {"warm synth pad, slow", "synth pluck, round", "crystal synth, glassy and long"}},
    {"Nature",    {"ocean waves, slow", "waves in a sea cave", "mountain stream", "gentle rain on leaves, soft", "wind through tall trees, slow", "birds in the woods", "night insects, soft and wide", "the deep, felt more than heard"}},
    {"Healing",   {"singing bowls", "long low gong swells", "crystal glass bowls, slow and pure", "tuning fork tones, very long", "hand chimes, sparse and soft", "harp arpeggios", "bowed psaltery, airy", "40 hertz hum, steady and warm"}},
    {"Voices",    {"soft choir, wordless", "throat singing drone", "long om chant, many low voices", "breathy female voice, long notes, no words", "whispered breath, slow in and out", "monks chanting low, large stone hall"}},
    {"AI nature", {"ocean waves, slow at night", "humpback whale song, distant", "underwater ocean ambience, deep and muffled", "gentle rain on leaves, soft", "rain and distant thunder, rolling", "wind through tall trees, slow", "night insects, soft and wide", "low crackling fire"}},
    {"Cosmic",    {"granular shimmer", "alien bowed metal, slow and glassy", "deep space drone, slowly turning", "frozen chord, endless and wide", "slow synthesizer signals from far away", "ghostly theremin, very slow", "resonant metal pipes, dark and long"}},
    {"Cinematic", {"slow string orchestra", "low brass swells, dark and wide", "deep cinematic drone, tension and release", "cello harmonics over a C drone, airy", "pipe organ, soft and very low", "felt piano, sparse", "lush synthesizer pad, full and rich"}},
    {"Earth",     {"didgeridoo drone", "bansuri flute", "kalimba, soft and slow", "slow frame drum heartbeat, low toms", "low toms, slow and wide", "wooden slit drum, soft and slow", "tanpura drone, warm"}},
    {"Body",      {"deep sub bass drone", "deep ocean sub bass drone, slow swells", "slow heartbeat pulse, very low", "low cello drone in C, bowed and sustained", "cello and double bass drone on C, dark and warm", "moog bass, round and slow"}},
};
static std::string canvasKey(const MagentaSrc::Slot& s) { return !s.preset.empty() ? s.preset : s.name[0] ? s.name : s.text; }
static int canvasTexFor(const std::string& key) {
    auto it = gCanvasTex.find(key); if (it != gCanvasTex.end()) return it->second;
    std::string t = key; for (char& c : t) c = (char)std::tolower((unsigned char)c);
    static const struct { int tex; const char* k[12]; } m[] = {      // the first word found decides
        {SoundCanvas::Water, {"ocean", "whale", "underwater", "sea", "water"}}, {SoundCanvas::Dust, {"granular", "insect", "rain", "drizzle", "crackle", "shaker"}},
        {SoundCanvas::Ember, {"fire", "heartbeat", "tom", "frame drum", "slit drum", "pulse"}}, {SoundCanvas::Glass, {"bowl", "glass", "bell", "chime", "fork", "glassy", "vibraphone"}},
        {SoundCanvas::Rust, {"brass", "gong", "metal", "distort", "overdriven", "thunder", "trumpet"}}, {SoundCanvas::Smoke, {"choir", "chant", "voice", " om ", "theremin"}},
        {SoundCanvas::Sand, {"didgeridoo", "throat", "organ", "drum", "percussion", "808", "break"}}, {SoundCanvas::Weave, {"harp", "kalimba", "guitar", "psaltery", "tanpura", "acid"}},
        {SoundCanvas::Silk, {"string", "cello", "violin", "sax", "flute"}}, {SoundCanvas::Breath, {"breath", "wind", "hiss", "air", "space", "frozen"}},
        {SoundCanvas::Velvet, {"sub", "bass", "hum", "drone", "deep"}}, {SoundCanvas::Felt, {"piano", "pad", "rhodes", "synth", "keys"}}};
    for (const auto& e : m) for (const char* k : e.k) if (k && t.find(k) != std::string::npos) return e.tex;
    return (int)(std::hash<std::string>()(key) % SoundCanvas::kTex);
}
// five channels, five instruments: gChan[k] is the part of the bed instrument k plays on. Always one each: moving one swaps two
static ChannelFeel gChanFeel; static int gChan[5] = {0, 1, 2, 3, 4}; static unsigned gChanKeys = 0; static float gChanHist[5][SoundCanvas::kHist] = {{0}};
static int chanSlot(int z) { for (int k = 0; k < 5; k++) if (gChan[k] == z) return k; return 0; }
static void canvasSave();
static void chanMove(int k, int z) { if (gChan[k] == z) return; const int o = chanSlot(z); gChan[o] = gChan[k]; gChan[k] = z; canvasSave(); }
static float lowWord(const char* t) { for (const char* w : {"sub", "bass", "low ", "deep", "didgeridoo"}) if (strstr(t, w)) return 0.86f; for (const char* w : {"tom", "drum", "heartbeat"}) if (strstr(t, w)) return 0.70f; return 0; }
static void channelsTick() {      // every frame, on any page
    static const float deep[8] = {0.80f, 0.45f, 0.88f, 0.25f, 0.55f, 0.72f, 0.18f, 0.40f}, nd[NatureSrc::kVoices] = {0.80f, 0.82f, 0.70f, 0.60f, 0.50f, 0.15f, 0.20f, 0.45f, 0.40f, 0.30f, 0.28f, 0.95f, 0.42f, 0.44f, 0.60f, 0.38f, 0.22f, 0.74f, 0.76f, 0.66f, 0.18f, 0.62f};
    static std::string was[5]; static bool first = true; int changed = 0; unsigned h = 2166136261u; float d[5]; bool in[5];
    for (int k = 0; k < 5; k++) { const auto& s = gMagenta.slots[k]; in[k] = !s.leaving && (s.text[0] || !s.preset.empty()); const std::string key = in[k] ? canvasKey(s) : ""; if (key != was[k]) { changed += !key.empty(); was[k] = key; } for (unsigned char c : key) h = (h ^ c) * 16777619u; h = (h ^ 7) * 16777619u; const int v = gMagenta.natVoice(s), r = bandRole(s); d[k] = in[k] ? (v >= 0 ? nd[v] : std::max(deep[r < 0 || r > 6 ? 7 : r], lowWord(s.text))) + 0.004f * k : 9; }
    if (changed >= 3 && !(first && h == gChanKeys)) {      // a whole new piece: the lowest sounds to the feet, the highest to the head. One new instrument keeps the channel it was put in
        int o[5] = {0, 1, 2, 3, 4}, n = 0; for (bool b : in) n += b; std::sort(o, o + 5, [&](int a, int b) { return d[a] < d[b]; }); static const int at[6][5] = {{0, 1, 2, 3, 4}, {4, 0, 1, 2, 3}, {1, 4, 0, 2, 3}, {0, 2, 4, 1, 3}, {0, 1, 2, 4, 3}, {0, 1, 2, 3, 4}}; for (int i = 0; i < 5; i++) gChan[o[i]] = at[n][i]; }
    if (changed) first = false; if (h != gChanKeys) { gChanKeys = h; if (changed) canvasSave(); }
    static const int lo[7] = {0, 3, 0, 4, 5, 1, 6}, hi[7] = {2, 5, 2, 7, 8, 3, 8}; static const float hz[10] = {25, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000}, hum[5] = {55.0f, 55.0f, 41.2f, 36.7f, 36.7f};
    for (int k = 0; k < 5; k++) { const auto& s = gMagenta.slots[k]; const int v = gMagenta.natVoice(s), r0 = bandRole(s), r = r0 < 0 || r0 > 6 ? 1 : r0; gChanFeel.zone[k] = gChan[k]; gChanFeel.src[k] = !in[k] ? 0 : v >= 0 ? 1 : 2; gChanFeel.amount[k] = v >= 0 ? gMagenta.nature.gain[k].load() : s.w * gMagenta.playGain(k) * gMagenta.bandGain[k]; gChanFeel.lo[k] = hz[lo[r]]; gChanFeel.hi[k] = hz[hi[r] + 1]; gChanFeel.root[k] = hum[gChan[k]]; }
    bool any = false; for (bool b : in) any |= b; gChanFeel.on = any; for (int z = 0; z < 5; z++) gChanFeel.tune[z] = gTuneHz[z];      // the tuner: the music on each channel is felt around the note it is set to
}
static void canvasSave() {
    if (getenv("AVA_SHOT")) return;
    if (FILE* f = fopen(appSupportFile("canvas.txt").c_str(), "w")) {
        fprintf(f, "night %g %g %g\nview %d\npal %d\npen %g\nchan %d %d %d %d %d %u\n", gCanvas.bg[0], gCanvas.bg[1], gCanvas.bg[2], (int)gCanvasOn, gCvPal, gCvPen, gChan[0], gChan[1], gChan[2], gChan[3], gChan[4], gChanKeys);
        for (const auto& kv : gCanvasTex) fprintf(f, "tex %d %s\n", kv.second, kv.first.c_str());
        for (const auto& kv : gCvOwn) fprintf(f, "own %g %g %g %s\n", kv.second[0], kv.second[1], kv.second[2], kv.first.c_str());
        fclose(f);
    }
}
static void canvasLoad() {
    if (FILE* f = fopen(appSupportFile("canvas.txt").c_str(), "r")) {
        char l[300]; float r, g, b; int v, n = 0;
        while (fgets(l, sizeof l, f)) {
            { int c[5]; unsigned h; if (sscanf(l, "chan %d %d %d %d %d %u", c, c + 1, c + 2, c + 3, c + 4, &h) == 6) { int m = 0; for (int x : c) if (x >= 0 && x < 5) m |= 1 << x; if (m == 31) { for (int i = 0; i < 5; i++) gChan[i] = c[i]; gChanKeys = h; } } }
            if (sscanf(l, "pal %d", &gCvPal) == 1 || sscanf(l, "pen %f", &gCvPen) == 1) gCvPen = std::min(0.8f, std::max(0.25f, gCvPen));
            else if (sscanf(l, "night %f %f %f", &r, &g, &b) == 3) { auto c = [](float x) { return std::min(1.0f, std::max(0.0f, x)); }; gCanvas.bg[0] = c(r); gCanvas.bg[1] = c(g); gCanvas.bg[2] = c(b); }
            else if (sscanf(l, "own %f %f %f %n", &r, &g, &b, &n) == 3 && n > 0) { std::string k = l + n; while (!k.empty() && k.back() == '\n') k.pop_back(); gCvOwn[k] = {r, g, b}; }
            else if (sscanf(l, "view %d", &v) == 1) gCanvasOn = true;      // (the large bed is in Tools now)
            else if (sscanf(l, "tex %d %n", &v, &n) == 1 && n > 0 && v >= 0 && v < SoundCanvas::kTex) { std::string k = l + n; while (!k.empty() && (k.back() == '\n' || k.back() == '\r')) k.pop_back(); if (!k.empty()) gCanvasTex[k] = v; }
        }
        fclose(f);
    }
    if (const char* e = getenv("AVA_CANVAS_LAYOUT")) gCvForce = atoi(e);
    if (const char* e = getenv("AVA_CANVAS_PAL")) gCvPal = atoi(e);
    if (const char* e = getenv("AVA_CANVAS_BG")) sscanf(e, "%f,%f,%f", &gCanvas.bg[0], &gCanvas.bg[1], &gCanvas.bg[2]);
}
static float cvR(double s);
struct CanvasLane { bool on = false; int kind = 0, tex = 0; float y = 0.5f, lvl = 0, cool = 0, fade = 0; std::string key; };      // kind: 0 sustained · 1 struck, rings · 2 struck, thuds · 3 a line of notes
struct CanvasHit { int lane, tex, kind; double t; float v, y; int to = -1; double toT = 0; float toY = 0; float pan = 0; double id = 0; mutable int seq = -1; };      // id: the point it was, before it was played      // to: the other row it is joined to
static bool gCvReal = false;      // gCvReal: the rows are real sounds of their own, not readings
static constexpr int kCvLanes = MagentaSrc::kSlots;      // five instruments, then whoever is at the mic
static CanvasLane gCvLane[kCvLanes];
static std::deque<CanvasHit> gCvHit;
static double gCvHitAt[kCvLanes] = {0};
static float gCvPps = 40;
static double gCvT = 0;                                  // the canvas's own clock: it stands still while nothing plays
static double gCvCol = 0;
static constexpr float kCvGap = 0.145f;                  // from one lane to the next, of the height: close together, however many play
static constexpr float kCvPast = 18.0f;                  // seconds from the pen to the left edge, at least
// ── a song from Spotify, seen as the bed gets it: five rows, head to feet, at the level the engine really sends to each.
// What was seen is kept per song (levels ten times a second, and the beats; never the sound), so a song heard before shows what is coming
struct SongHit { float t, v; int k; };
struct SongMap { std::string title; float dur = 0; std::vector<unsigned char> lv, seen; std::vector<SongHit> hits; };
static bool gSongHeld = false;      // paused from here: the song stays on the canvas, still
static SongMap gSong; static bool gCvSong = false, gCvSongTest = false; static double gSongPos = 0;
static bool gCvLive = false, gCvBody = false;      // live: AVA is listening to something and no piece plays · body: the rows are the bed's channels themselves (a song, or live)
static int chanOf(int k) { return k > 4 ? k : gCvBody ? k : gChan[k]; }
static std::string songFile(const std::string& t) { unsigned long long h = 1469598103934665603ull; for (unsigned char c : t) { h ^= c; h *= 1099511628211ull; } char b[40]; snprintf(b, sizeof b, "song-%016llx.map", h); return appSupportFile(b); }
static void songSave() {
    if (gSong.title.empty() || gSong.hits.empty() || (gCvSongTest && atoi(getenv("AVA_CANVAS_SONG")) != 2)) return; const std::string fn = songFile(gSong.title), tmp = fn + ".new"; FILE* f = fopen(tmp.c_str(), "wb"); if (!f) return;
    fprintf(f, "avasong 1 %g %zu %zu\n%s\n", gSong.dur, gSong.seen.size(), gSong.hits.size(), gSong.title.c_str()); bool ok = fwrite(gSong.lv.data(), 1, gSong.lv.size(), f) == gSong.lv.size(); ok &= fwrite(gSong.seen.data(), 1, gSong.seen.size(), f) == gSong.seen.size(); for (const auto& h : gSong.hits) ok &= fprintf(f, "%d %.3f %.3f\n", h.k, h.t, h.v) > 0; ok &= fclose(f) == 0; if (ok) rename(tmp.c_str(), fn.c_str()); else remove(tmp.c_str());
}
static void songOpen(const std::string& title, double dur) {
    songSave(); gSong = SongMap(); gSong.title = title; gSong.dur = (float)dur; const size_t n = (size_t)std::min(36000.0, std::max(10.0, dur * 10 + 20)); gSong.lv.assign(n * 5, 0); gSong.seen.assign(n, 0);
    if (FILE* f = fopen(songFile(title).c_str(), "rb")) { float d; size_t m = 0, nh = 0; char l[1024]; if (fscanf(f, "avasong 1 %f %zu %zu", &d, &m, &nh) == 3 && fgetc(f) == '\n' && fgets(l, sizeof l, f) && m == n && nh < 200000) { if (fread(gSong.lv.data(), 1, n * 5, f) == n * 5 && fread(gSong.seen.data(), 1, n, f) == n) { SongHit h; for (size_t i = 0; i < nh && fscanf(f, "%d %f %f", &h.k, &h.t, &h.v) == 3; i++) if (h.k >= 0 && h.k < 5) gSong.hits.push_back(h); } } fclose(f); }
}
static void songWatch(bool busy) {      // is there a song to look at? Not while a piece of your own plays
    if (gCvSongTest) { if (gSong.title.empty()) songOpen("Test song - AVA", 200); gCvSong = true; gSongPos = 40 + gCvT;
        if (atoi(getenv("AVA_CANVAS_SONG")) == 2 && gCvT > 12) { static bool did = false; if (!did) { did = true; const SongMap b = gSong; songSave(); gSong = SongMap(); songOpen(b.title, 200); fprintf(stderr, "[song] kept %zu beats, back %zu, levels %s\n", b.hits.size(), gSong.hits.size(), b.lv == gSong.lv && b.seen == gSong.seen ? "same" : "DIFFERENT"); } gSongPos -= 11; }      // the song starts again: what was seen should now be waiting
        return; }
    const SpotifyState sp = spotifyGet(); const bool was = gCvSong; gCvSong = !busy && sp.running && (sp.player == 1 || gSongHeld) && !sp.name.empty();
    if (!gCvSong) { if (was) songSave(); return; }
    const std::string t = spotifyTitle(sp); if (t != gSong.title) songOpen(t, sp.duration); gSongPos = sp.at(spotifyNow());
    static double saved = 0; if (glfwGetTime() - saved > 20) { saved = glfwGetTime(); songSave(); }
}
static void canvasLive(bool busy) {      // is AVA listening to something (the Mac, the mic, a file) with no piece playing?
    static double heard = -9; float m = 0; for (int z = 0; z < 5; z++) m = std::max(m, gEngine.meter[2 + z].load()); if (gPlaying && m > 0.02f) heard = glfwGetTime();
    static const bool test = getenv("AVA_CANVAS_LIVE") != nullptr; gCvLive = test || (!busy && !gCvSong && gPlaying && glfwGetTime() - heard < 3); const bool was = gCvBody; gCvBody = gCvSong || gCvLive; if (was != gCvBody) gCvHit.clear();
}
// each channel's wave the way Audio mode shows it: the newest third of a second, held still at a rising edge, as tall as the channel was loud at that moment of the canvas
static void canvasWaves(float secs) {
    const int N = Engine::kScopeLen, w = gEngine.scopeW.load(std::memory_order_relaxed), P = 340; static float sh[5][340] = {{0}}; static const bool demo = getenv("AVA_CANVAS_DEMO") != nullptr;
    for (int z = 0; z < 5; z++) {
        const float* b = gEngine.vibScope[z]; float pk = 0.02f; for (int i = 0; i < N; i++) pk = std::max(pk, std::fabs(b[i])); int s0 = (w - 1 - P + 2 * N) % N; for (int q = 0; q < N - P - 2; q++) { const int i = (w - 1 - P - q + 3 * N) % N, p = (i - 1 + N) % N; if (b[p] < 0 && b[i] >= 0) { s0 = i; break; } }
        for (int i = 0; i < P; i++) { const float v = demo ? std::sin(i * 6.2832f * (z < 2 ? 9 : z < 4 ? 6 : 4.4f) / P) : (0.25f * b[(s0 + i - 1 + N) % N] + 0.5f * b[(s0 + i) % N] + 0.25f * b[(s0 + i + 1) % N]) * 0.9f / pk; sh[z][i] += (v - sh[z][i]) * 0.45f; }
        for (int x = 0; x < SoundCanvas::kHist; x++) { const float u = x / (float)(SoundCanvas::kHist - 1), f = u * (P - 1.001f), at = SoundCanvas::kHist - 1 - (1 - u) * secs * 16; const int i = (int)f, a = std::max(0, std::min(SoundCanvas::kHist - 2, (int)at)); const float g = f - i, e = gChanHist[z][a] + (gChanHist[z][a + 1] - gChanHist[z][a]) * std::min(1.0f, std::max(0.0f, at - a)); gCanvas.hist[8 + z][x] = 0.5f + 0.5f * (sh[z][i] + (sh[z][i + 1] - sh[z][i]) * g) * std::min(1.0f, std::sqrt(std::max(0.0f, e)) * 1.15f); }
    }
}
static void canvasStep(float dt, bool playing, bool demo) {
    const int NI = kCvLanes - 1;
    const bool mic = (gMicOn && gIn.running()) || demo, run = playing || mic || (gCvBody && !gSongHeld);
    // who is here, and where on the canvas: the lowest sounds at the bottom, close together round the middle
    static const int kindOf[7] = {0, 0, 0, 3, 0, 2, 1}; static const float deep[8] = {0.80f, 0.45f, 0.88f, 0.25f, 0.55f, 0.72f, 0.18f, 0.40f};
    float d[kCvLanes]; int n = 0;
    for (int k = 0; k < kCvLanes; k++) {
        CanvasLane& L = gCvLane[k]; bool on; d[k] = 0.02f;
        if (k == NI) { on = mic; L.kind = 3; }
        else {
            const MagentaSrc::Slot& s = gMagenta.slots[k]; on = !s.leaving && s.target > 0.01f && (s.text[0] || !s.preset.empty());
            if (on) { const int r = bandRole(s); L.kind = r < 0 || r > 6 ? 0 : kindOf[r]; const int nv = gMagenta.natVoice(s); if (nv >= 0) L.kind = NatureSrc::voice(nv).kind == NatureSrc::Beat ? 2 : NatureSrc::voice(nv).kind == NatureSrc::Notes ? (nv == 14 ? 0 : nv == 9 || nv == 10 || nv == 16 ? 1 : 3) : 0; d[k] = (r < 0 || r > 6 ? deep[7] : deep[r]) + k * 0.004f; if (nv >= 0) { static const float nd[NatureSrc::kVoices] = {0.80f, 0.82f, 0.70f, 0.60f, 0.50f, 0.15f, 0.20f, 0.45f, 0.40f, 0.30f, 0.28f, 0.95f, 0.42f, 0.44f, 0.60f, 0.38f, 0.22f, 0.74f, 0.76f, 0.66f, 0.18f, 0.62f}; d[k] = nd[nv] + k * 0.004f; } const std::string key = canvasKey(s); L.key = key; L.tex = canvasTexFor(key); }
        }
        if (gCvBody && k < NI) { static const int kd[5] = {3, 1, 2, 0, 0}; static const char* zn[5] = {"zone head", "zone heart", "zone belly", "zone root", "zone feet"}; on = true; L.kind = kd[k]; L.key = zn[k]; d[k] = 0.1f + 0.2f * k; }
        L.on = on; n += on; L.fade += ((on ? 1.0f : 0.0f) - L.fade) * std::min(1.0f, dt * 1.2f); L.cool -= dt;
    }
    // five channels, always: every instrument has a row of its own, lowest at the bottom. A free row stays, as a quiet line.
    { for (int k = 0; k < NI; k++) { CanvasLane& L = gCvLane[k]; const float y = 0.5f + kCvGap * (chanOf(k) - 2.0f); if (gCvT < 0.1 || L.fade < 0.02f) L.y = y; L.y += (y - L.y) * std::min(1.0f, dt * 3.0f); }
      gCvLane[NI].y = 0.5f - kCvGap * 2.75f; }      // whoever is at the mic plays above them
    if (!run) return;
    gCvT += dt;
    float share[kCvLanes] = {0}, big = 1e-4f; for (int k = 0; k < NI; k++) if (gCvLane[k].on) { const auto& s = gMagenta.slots[k]; share[k] = std::max(0.0f, (demo ? s.target : s.w) * gMagenta.playGain(k) * gMagenta.bandGain[k]); big = std::max(big, share[k]); }
    static const int lo[7] = {0, 3, 0, 4, 5, 1, 6}, hi[7] = {2, 5, 2, 7, 8, 3, 8};
    static float slow[MagentaSrc::kBands] = {0};      // each band against its own usual level: quiet highs still show
    float bd[MagentaSrc::kBands], ht[MagentaSrc::kBands];
    for (int b = 0; b < MagentaSrc::kBands; b++) {
        bd[b] = gMagenta.band[b].load(); ht[b] = gMagenta.bandHit[b].load();
        if (demo) { const double t = gCvT; bd[b] = (float)(0.42 + 0.3 * std::sin(t * (0.31 + 0.07 * b) + b * 1.9) + 0.14 * std::sin(t * 1.7 + b * 3.1)); const double p = 1.6 + 0.43 * b; ht[b] = std::fmod(t + b * 0.61, p) < 0.05 ? 0.9f : 0.0f; }
        slow[b] = std::max(slow[b] * std::exp(-dt / 9.0f), std::max(bd[b], 0.02f));
    }
    static double seen[kCvLanes] = {0}; static float swell[kCvLanes] = {0}; const bool all = gMagenta.nature.on.load() && !demo; if (!all) for (int k = 0; k < NI; k++) if (gCvLane[k].on && NatureSrc::find(gMagenta.slots[k].text) >= 0) gMagenta.nature.load(natureDir());
    auto strike = [&](int k, float v, float y, float pan = 0) {      // half of what is struck is joined to a sound of another row: the furthest one first
        CanvasHit h{k, gCvLane[k].tex, gCvLane[k].kind, gCvT, v, y}; h.pan = pan; if (cvR(gCvT * 3.1 + k) < (h.kind == 2 ? 0.0f : 0.40f)) { float far = 0; for (const CanvasHit& o : gCvHit) { const float d = std::fabs(gCvLane[o.lane].y - gCvLane[k].y) + 0.12f * cvR(o.t); if (o.lane != k && (o.kind != 2 || cvR(o.t * 5.7) < 0.2f) && gCvT - o.t < 6 && d > far) { far = d; h.to = o.lane; h.toT = o.t; h.toY = o.y; } } }
        gCvHit.push_back(h); gCvHitAt[k] = gCvT;
    };
    for (int k = 0; k < kCvLanes; k++) {
        CanvasLane& L = gCvLane[k]; float lv = 0, hit = 0, y = 0;
        if (gCvBody && k < NI) {      // the level this part of the body gets, against the loudest it has been lately; a beat is a quick rise
            static float top[5] = {0}, fast[5] = {0}, slowE[5] = {0}, held[5] = {0}; float m = gEngine.meter[2 + k].load(); if (gCvSongTest) { const double b = std::fmod(gCvT + 0.37 * k, 0.5 + 0.35 * k); m = (float)(0.25 + 0.15 * std::sin(gCvT * 0.4 + k) + 0.45 * std::exp(-b * 6)); }
            top[k] = std::max(top[k] * std::exp(-dt / 12), std::max(m, 0.02f)); const float v = std::min(1.0f, m / top[k]) * std::min(1.0f, top[k] * 6); fast[k] += (v - fast[k]) * std::min(1.0f, dt * 30); slowE[k] += (v - slowE[k]) * std::min(1.0f, dt * 4); held[k] -= dt;
            L.lvl += (v * 0.9f - L.lvl) * std::min(1.0f, dt * (v > L.lvl ? 9.0f : 2.5f)); const float up = fast[k] - slowE[k]; const size_t at10 = (size_t)std::max(0.0, gSongPos * 10);
            if (gCvSong && at10 < gSong.seen.size()) { gSong.lv[at10 * 5 + k] = (unsigned char)(255 * std::min(1.0f, L.lvl)); gSong.seen[at10] = 1; }
            static double last[5] = {-1, -1, -1, -1, -1}; if (gCvSong && gSongPos > last[k] && gSongPos - last[k] < 0.5) gSong.hits.erase(std::remove_if(gSong.hits.begin(), gSong.hits.end(), [&](const SongHit& h) { return h.k == k && h.t > last[k] && h.t <= gSongPos; }), gSong.hits.end()); last[k] = gSongPos;
            static const float gap[5] = {0.16f, 0.9f, 0.16f, 0.4f, 0.4f}; if (up > 0.13f && v > 0.25f && held[k] <= 0) { held[k] = gap[k]; if (gCvSong) gSong.hits.push_back({(float)gSongPos, std::min(1.0f, 0.3f + up * 1.6f), k}); if (L.kind) strike(k, std::min(1.0f, 0.3f + up * 1.6f), (0.5f - fast[k]) * 1.3f); }
            continue;
        }
        if (L.on && k < NI) {
            const int r0 = bandRole(gMagenta.slots[k]), r = r0 < 0 || r0 > 6 ? 1 : r0; float m = 0;
            for (int b = lo[r]; b <= hi[r]; b++) { m = std::max(m, bd[b] / slow[b]); if (ht[b] > hit) { hit = ht[b]; y = 1.0f - 2.0f * (b - lo[r]) / (float)std::max(1, hi[r] - lo[r]); } }
            if (!demo && (all || NatureSrc::find(gMagenta.slots[k].text) >= 0)) { L.lvl += (gMagenta.nature.lvl[k].load() - L.lvl) * std::min(1.0f, dt * 8); hit = 0;
                for (const auto& p : gMagenta.nature.plan[k]) { const double t = gMagenta.nature.now(); if (p.t <= t && p.t > t - dt - 1e-6 && p.t > seen[k]) { seen[k] = p.t; { const size_t had = gCvHit.size(); const double last = had ? gCvHit.back().t : -1; strike(k, p.vel, -p.y, p.pan); if (!gCvHit.empty() && gCvHit.back().lane == k && (gCvHit.size() != had || gCvHit.back().t != last)) gCvHit.back().id = p.t; } } }
                if (!L.kind) { swell[k] += (L.lvl - swell[k]) * std::min(1.0f, dt * 0.5f); if (L.lvl > swell[k] + 0.05f && L.cool <= 0) { L.cool = 4.5f; strike(k, L.lvl, (cvR(gCvT) - 0.5f) * 0.8f); } }
                continue; }
            const float loud = demo ? 1.0f : std::min(1.0f, gMagenta.peak.load() * 5.0f), sh = share[k] / big;
            lv = loud * std::sqrt(sh) * std::pow(std::min(1.0f, m), 2.2f); hit *= sh * loud;
        } else if (L.on) {
            const float p = demo ? (float)(std::max(0.0, std::sin(gCvT * 0.5)) * (0.5 + 0.3 * std::sin(gCvT * 3.0))) : std::min(1.0f, gIn.peak.load() * 2.2f);
            hit = p > 0.17f ? p : 0; y = (float)std::sin(gCvT * 1.3) * 0.8f; lv = p;
        }
        L.lvl += (lv - L.lvl) * std::min(1.0f, dt * (lv > L.lvl ? 5.0f : 1.8f));
        // one mark at a time, with room round it: a composition, not a meter
        static const float room[4] = {4.5f, 2.4f, 0.9f, 0.62f};
        if (hit > 0.16f && L.cool <= 0) {
            L.cool = room[L.kind];
            strike(k, std::min(1.0f, 0.35f + hit * 0.8f), y * 0.8f);
        }
    }
    while (!gCvHit.empty() && gCvHit.front().t < gCvT - 60) gCvHit.pop_front();
    gCvCol += dt * 16;      // sixteen columns a second
    while (gCvCol >= 1) { gCvCol -= 1; for (int k = 0; k < kCvLanes; k++) { float* h = gCanvas.hist[k]; std::memmove(h, h + 1, (SoundCanvas::kHist - 1) * sizeof(float)); h[SoundCanvas::kHist - 1] = gCvLane[k].lvl; } for (int z = 0; z < 5; z++) { float* h = gChanHist[z]; std::memmove(h, h + 1, (SoundCanvas::kHist - 1) * sizeof(float)); h[SoundCanvas::kHist - 1] = demo ? 0.35f + 0.3f * (float)std::sin(gCvT * (0.5 + 0.13 * z) + z) : std::min(1.0f, gEngine.meter[2 + z].load() * 1.6f); } }
}
// colours: five rows and the glow under them. One press moves to the next set, and every instrument changes with it.
struct CanvasPal { float c[5][3]; float glow[3]; };
static const CanvasPal kCanvasPal[] = {      // blues, light teal, purples and deep blues (Lu, 2026-12-22): two mixes of them, then single families
    {{{0.42f, 0.88f, 0.90f}, {0.36f, 0.64f, 1.00f}, {0.56f, 0.36f, 0.98f}, {0.10f, 0.30f, 0.98f}, {0.13f, 0.14f, 0.72f}}, {0.42f, 0.42f, 1.00f}},
    {{{0.70f, 0.62f, 1.00f}, {0.38f, 0.84f, 0.90f}, {0.16f, 0.40f, 1.00f}, {0.44f, 0.24f, 0.88f}, {0.06f, 0.20f, 0.66f}}, {0.36f, 0.48f, 1.00f}},
    {{{0.05f, 0.16f, 0.62f}, {0.42f, 0.74f, 1.00f}, {0.10f, 0.42f, 0.98f}, {0.62f, 0.86f, 1.00f}, {0.02f, 0.26f, 0.80f}}, {0.30f, 0.55f, 1.00f}},
    {{{0.04f, 0.22f, 0.42f}, {0.36f, 0.78f, 0.90f}, {0.08f, 0.52f, 0.76f}, {0.66f, 0.92f, 0.96f}, {0.05f, 0.34f, 0.60f}}, {0.30f, 0.55f, 1.00f}},
    {{{0.16f, 0.16f, 0.66f}, {0.56f, 0.62f, 1.00f}, {0.28f, 0.34f, 0.96f}, {0.76f, 0.82f, 1.00f}, {0.10f, 0.14f, 0.80f}}, {0.30f, 0.55f, 1.00f}},
    {{{0.10f, 0.20f, 0.36f}, {0.52f, 0.68f, 0.86f}, {0.22f, 0.42f, 0.70f}, {0.78f, 0.88f, 0.98f}, {0.14f, 0.30f, 0.54f}}, {0.30f, 0.55f, 1.00f}}};
static const float* zoneTone(int row) { const int n = (int)(sizeof kCanvasPal / sizeof kCanvasPal[0]); return kCanvasPal[((gCvPal % n) + n) % n].c[std::min(4, std::max(0, row))]; }      // the octagon's lamps wear the canvas's colours
static int canvasPals() { return (int)(sizeof kCanvasPal / sizeof kCanvasPal[0]); }
static int canvasLayout() { if (gCvForce >= 0) return gCvForce; const int m = gEngine.params.engineMode.load(); return m == 2 ? 0 : m == 4 ? 2 : 1; }
// the notes as points: drawn in one go over the canvas, so there can be many of them
struct CvDot { float x, y, r; ImU32 c; }; static std::vector<CvDot> gCvDots;
// a slow breath that leaves and arrives gently, -1 .. 1. Every id has its own moment
static float cvBreath(double id, float sec) { const float ph = (float)std::fmod(glfwGetTime() / sec + cvR(id * 3.7 + 11), 1.0), t = ph < 0.5f ? ph * 2 : 2 - ph * 2; return t * t * (3 - 2 * t) * 2 - 1; }
static float gCvNodeY[5] = {0};      // where each channel crosses the line, now
static float gCvChanY[5] = {0};      // where the channels lie: they never change places, instruments move between them
static float gCvRowY[2][kCvLanes] = {{0}}; static bool gCvTwo = false;     // two: left above, right below
// where each row meets the needle right now (points), for the pointer
static const float* canvasCol(int k) { static float c[kCvLanes][3]; const float* p = kCanvasPal[((gCvPal % canvasPals()) + canvasPals()) % canvasPals()].c[std::min(4, chanOf(k))]; const bool ink = gCanvas.light(); if (auto it = gCvOwn.find(gCvLane[k].key); k < 5 && it != gCvOwn.end()) { for (int i = 0; i < 3; i++) c[k][i] = it->second[i]; return c[k]; } for (int i = 0; i < 3; i++) c[k][i] = k > 4 ? (ink ? 0.1f : 0.9f) : ink ? p[i] : 0.12f + 0.88f * p[i]; return c[k]; }
// how a sound looks: its spectrum, low to high, as six degrees of spherical harmonics. An AI sound has no recording to read: the part of the spectrum its role lives in stands in
static void canvasForm(int voice, int role, float* l) {
    static const int lo[7] = {0, 2, 0, 3, 4, 1, 5}, hi[7] = {1, 4, 2, 5, 6, 3, 6}; for (int d = 0; d < 6; d++) { const float v = voice >= 0 ? 0.5f * (gMagenta.nature.bands[voice][d + d / 2] + gMagenta.nature.bands[voice][std::min(8, d + d / 2 + 1)]) : role >= 0 && role < 7 && d >= lo[role] && d <= hi[role] ? 0.9f : 0.25f; l[d] = v * (d & 1 ? 0.30f : 0.24f); }
}
// each instrument's solid as you left it: turn it by hand and it coasts to rest
static float gCvTurn[5][9] = {{1, 0, 0, 0, 1, 0, 0, 0, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}};
static void canvasTurn(float* R, float ax, float ay) {      // about the upright by ax, about the level by ay (y points down, z at you)
    const float c = std::cos(ax), s = std::sin(ax), d = std::cos(ay), e = std::sin(ay);
    for (int j = 0; j < 3; j++) { const float x = R[j], y = R[3 + j], z = R[6 + j], x1 = c * x + s * z, z1 = c * z - s * x; R[j] = x1; R[3 + j] = d * y + e * z1; R[6 + j] = d * z1 - e * y; }
    auto unit = [](float* v) { const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f; for (int i = 0; i < 3; i++) v[i] /= n; };      // stays a pure turn, however long you play with it
    unit(R); const float k = R[0] * R[3] + R[1] * R[4] + R[2] * R[5]; for (int i = 0; i < 3; i++) R[3 + i] -= k * R[i]; unit(R + 3);
    R[6] = R[1] * R[5] - R[2] * R[4]; R[7] = R[2] * R[3] - R[0] * R[5]; R[8] = R[0] * R[4] - R[1] * R[3];
}
static SoundCanvas gBigOrb;
static GLuint canvasBigOrb(int k, float size, float scale, const float* ground) {      // one instrument's solid, large, on the colour of the panel it is in
    std::vector<SoundCanvas::Mark> v(1); SoundCanvas::Mark& m = v[0]; const auto& s = gMagenta.slots[k]; const int vo = gMagenta.natVoice(s); m.shape = SoundCanvas::Form; m.fine = true; m.x = m.y = size / 2; m.w = m.h = size / 2;
    canvasForm(vo, bandRole(s), m.l); const float* c = canvasCol(k), lv = gCvLane[k].lvl; for (int i = 0; i < 3; i++) { m.a[i] = c[i]; m.b[i] = 0.35f + 0.65f * c[i]; gBigOrb.bg[i] = ground[i]; } m.p0 = 1.05f + 0.6f * lv; m.p1 = lv; m.seed = 1.7f * (vo + 1); std::memcpy(m.turn, gCvTurn[k], sizeof m.turn);
    return gBigOrb.render(v, size, size, scale, (float)std::fmod(glfwGetTime(), 3000.0)) ? gBigOrb.texture() : 0;
}
static void canvasOrbs(int count) {
    std::vector<SoundCanvas::Mark> v; gMagenta.nature.load(natureDir());
    for (int i = 0; i < count; i++) { SoundCanvas::Mark m; m.shape = SoundCanvas::Form; m.x = (i % 9 + 0.5f) * 72; m.y = (i / 9 + 0.5f) * 72; m.w = m.h = 35; const auto& s = gMagenta.slots[std::min(i, 4)]; const int vo = i < 5 ? gMagenta.natVoice(s) : i - 5;
        canvasForm(vo, i < 5 ? bandRole(s) : 0, m.l); const float* c = canvasCol(i % 5), lv = i < 5 ? gCvLane[i].lvl : 0.15f; for (int k = 0; k < 3; k++) { m.a[k] = c[k]; m.b[k] = 0.35f + 0.65f * c[k]; } m.p0 = 0.75f + 0.7f * lv; m.p1 = lv; if (i < 5) std::memcpy(m.turn, gCvTurn[i], sizeof m.turn); m.tex = SoundCanvas::Felt; m.seed = i < 5 ? 1.7f * (vo + 1) : 1.7f * (i - 4); v.push_back(m); }
    gOrbs.render(v, 648, 216, 2, (float)std::fmod(glfwGetTime(), 3000.0));
}
static float cvR(double s) { const double v = std::sin(s * 12.9898) * 43758.5453; return (float)(v - std::floor(v)); }
// everything on the canvas right now, back to front
static float seedOf(double t) { return (float)std::fmod(t * 7.3, 50.0); }
static float canvasPenX(float W, float H) { (void)H; return std::floor(W * std::max(0.5f, gCvPen)); }
static std::vector<SoundCanvas::Mark>& canvasMarks(float W, float H, bool) {
    using M = SoundCanvas::Mark; static std::vector<M> v; v.clear();
    const float penX = canvasPenX(W, H), T = (float)gCvT, S = H / 640.0f; const bool ink = gCanvas.light(); const float ik[3] = {ink ? 0.03f : 1.0f, ink ? 0.04f : 1.0f, ink ? 0.06f : 0.97f};
    const float* glow = kCanvasPal[((gCvPal % canvasPals()) + canvasPals()) % canvasPals()].glow;
    float e = 0, low = 0; for (int k = 0; k < kCvLanes; k++) { e += gCvLane[k].lvl; low = std::max(low, gCvLane[k].y > 0.6f ? gCvLane[k].lvl : 0); }
    // the camera: it leans, turns the past round the needle, comes close and steps back
    auto ease = [](float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); };
    const float turn = std::fmod(T, 47.0f), sw = ease((turn - 27) / 5) * (1 - ease((turn - 37) / 6)), swing = std::fmod(T, 94.0f) < 47 ? 1.0f : -1.0f;
    (void)sw; (void)swing; const float cam = 0, zoom = 1.0f, fan = 0;
    const float pps = std::max(30.0f, penX / 15.0f) * zoom, lane0 = H * 0.078f * zoom; gCvPps = pps;
    // how the sound leaves the room decides how it lies on the paper: one braid (mono), left over right (stereo), five rows (spatial)
    static float mul = -1, split = 0; const int lay = canvasLayout(); { (void)lay; const float tm = 1, ts = 0;      /* always five channels, five rows: in mono the five waves are simply the same */ if (mul < 0) { mul = tm; split = ts; } mul += (tm - mul) * 0.05f; split += (ts - split) * 0.05f; }
    gCvTwo = split > 0.01f; const float lane = lane0 * (gCvTwo ? 0.62f : 1.0f); float side = 0; auto dev = [&](int k) { return (gCvLane[k].y - 0.5f) * mul + side * split; };
    // the whole paper drifts up and down: it leaves slowly, arrives slowly, and rests before it turns. Higher when the journey is higher
    static float cy = 0, cm = 0; static double cw0 = 0; { const double w = glfwGetTime(); const float dt = (float)std::min(0.1, w - cw0); cw0 = w; const float u = std::fmod(T, 26.0f) / 26.0f, up = u < 0.5f ? ease((u - 0.06f) / 0.38f) : 1 - ease((u - 0.56f) / 0.38f); const float want = H * (0.030f * (up * 2 - 1) - 0.05f * (curveHeard((float)(gPieceT / std::max(1.0, pieceLen()))) - 0.5f)), e = std::min(1.0f, dt * 0.9f); cm += (want - cm) * e; cy += (cm - cy) * e; }
    auto rowY = [&](int k) { return H * 0.5f + cy + dev(k) * H * 0.94f * zoom; };
    // the journey, close up: the same curve as the one below, its slope drawn steeper so that it can be seen
    const double jl = std::max(1.0, pieceLen()); const float j0 = curveHeard((float)(gPieceT / jl)); auto rise = [&](float age) { const float t = (float)((gPieceT - age) / jl), v = curveHeard(std::min(1.0f, std::max(0.0f, t))) - j0; return -H * 0.10f * std::tanh(v * (float)jl / 90.0f); };
    // The five channels are felt together, so they come together: each leaves its row and winds through the others. Every one keeps its own
    // pace and is thrown wider by its own sound. Worked out here once, 512 points across, and handed to Braid in sound_canvas.h with the levels
    static float weave = 0; { static double w0 = 0; const double w = glfwGetTime(); const float dt = (float)std::min(0.1, w - w0); w0 = w; weave += (1 - weave) * (1 - std::exp(-dt * 0.8f)); }
    // the bed's outline round the line. Inside it sound is alive: it winds, it breathes, it has its color. Outside it lies still
    const float* oc = gCanvas.oct; auto inX = [&](float x) { return oc[2] <= 0 ? 1.0f : 1 - ease((std::fabs(x - penX) / oc[2] - 0.80f) / 0.42f); };
    auto inP = [&](ImVec2 p) { if (oc[2] <= 0) return 1.0f; const float ax = std::fabs(p.x - oc[0]), ay = std::fabs(p.y - oc[1]); return 1 - ease((std::max(std::max(ax, ay), (ax + ay) * 0.7071f) / oc[2] - 0.86f) / 0.30f); };
    const float brG = kCvGap * 0.94f * H; const int kH = SoundCanvas::kHist; static float brY[5][SoundCanvas::kHist];
    {
        static const float fz[5] = {1.00f, 0.74f, 1.28f, 0.61f, 0.88f}, gz[5] = {0.47f, 0.39f, 0.58f, 0.33f, 0.51f}; const float ph0 = (float)std::fmod(gCvT * pps / S * 0.0125, 628.318530718), gather = 0.55f + 0.45f * std::min(1.0f, mul);
        for (int z = 0; z < 5; z++) {
            const int k = gCvBody ? z : chanSlot(z); const float* lv = gCanvas.hist[std::min(4, std::max(0, k))]; static float sum[SoundCanvas::kHist + 1]; sum[0] = 0; for (int n = 0; n < kH; n++) sum[n + 1] = sum[n] + lv[n];
            float* out = gCanvas.hist[z < 3 ? 13 + z : 3 + z];
            for (int n = 0; n < kH; n++) {
                const float x = (n + 0.5f) / kH * W, u = std::min(1.0f, std::max(0.0f, (x / penX - 0.13f) / 0.57f)), j = u * u * (3 - 2 * u) * weave, ph = x / S * 0.0125f + ph0;
                const float at = std::max(0.0f, std::min((float)kH - 1, kH - 1 - std::max(0.0f, penX - x) / pps * 16 - (float)gCvCol)); auto S0 = [&](float q) { q = std::max(0.0f, std::min((float)kH, q)); const int a = std::min(kH - 1, (int)q); return sum[a] + (sum[a + 1] - sum[a]) * (q - a); };
                const float a = std::max(0.0f, at - 14), b = std::min((float)kH, at + 14), loud = (S0(b) - S0(a)) / std::max(1.0f, b - a), amp = 0.52f + 0.85f * std::min(1.0f, loud);
                const float dx = (x - penX) / (135 * S), gate = std::exp(-dx * dx) * weave;      // at the line each channel goes through its own circle: always in order, never on top of each other
                float y = brG * ((z - 2) * (1 - 0.84f * j) + j * gather * (amp * (0.62f * std::sin(ph * fz[z] + z * 2.5133f) + 0.26f * std::sin(ph * gz[z] + z * 1.2566f)) + 0.16f * std::sin(T * (0.31f + 0.09f * z) + x / S * 0.006f + z * 1.9f)));
                y += (brG * ((z - 2) * 0.46f + 0.07f * std::sin(T * (0.37f + 0.08f * z) + z * 2.1f)) - y) * gate;
                { const float al = oc[2] <= 0 ? 1.0f : 1 - ease((std::fabs(x - penX) / oc[2] - 0.45f) / 1.15f); y = brG * (z - 2) * 0.34f * (1 - al) + y * al; }      // from bed to bed they run side by side
                brY[z][n] = H * 0.5f + cy + y; out[n] = 0.5f + y / (8 * brG);
            }
        }
    }
    auto braid = [&](int z, float x) { const float q = std::max(0.0f, std::min(kH - 1.001f, x / W * kH - 0.5f)); const int n = (int)q; z = std::min(4, std::max(0, z)); return brY[z][n] + (brY[z][n + 1] - brY[z][n]) * (q - n); };
    for (int z = 0; z < 5; z++) gCvNodeY[z] = braid(z, penX);
    const float bedL = W;      // past the needle the rows go on, fainter: what is coming
    // what is still to come has no colour: it is written, not sounding. Colour comes to it on its last stretch before the line, where it turns into sound
    auto near = [&](float x) { return inX(x); };
    float wc[3]; auto warm = [&](int k, float x, bool note = false) -> const float* { const float* c = canvasCol(k); const float f = near(x), g = ink ? (note ? 0.40f : 0.58f) : (note ? 0.62f : 0.42f); for (int q = 0; q < 3; q++) wc[q] = g + (c[q] - g) * f + (note && !ink ? 0.22f * f * f * (1 - c[q]) : 0); return wc; };
    auto into = [&](int k, float x) { return k < 5 ? braid(chanOf(k), x) : rowY(k); };
    auto at = [&](int k, float age, float off) { if (k < 5) { const float x = penX - age * pps; return ImVec2(x, braid(chanOf(k), x) + side * split * H * 0.25f + off * (1 - 0.35f * weave)); } const float an = cam + dev(k) * -6.0f * fan, d = age * pps, ring = gCvHitAt[k] > 0 ? std::exp(-(float)(gCvT - gCvHitAt[k]) * 0.8f) : 0, sway = lane0 * 0.10f * ring * std::sin(d * 0.030f - T * 6.0f) * std::exp(-d / 260.0f);
        return ImVec2(penX - std::cos(an) * d + std::sin(an) * off, rowY(k) + std::sin(an) * d + std::cos(an) * off + sway + rise(age)); };
    auto edge = [&](float x) { return ease((x - penX * 0.10f) / (penX * 0.34f)); };
    auto put = [&](int sh, ImVec2 p, float w, float h, const float* c, float al, float gr = 0.25f) -> M& { M m; m.shape = sh; m.x = p.x; m.y = p.y; m.w = w; m.h = h; for (int i = 0; i < 3; i++) m.a[i] = m.b[i] = c[i]; m.alpha = al; m.grain = gr; m.tex = SoundCanvas::Felt; v.push_back(m); return v.back(); };
    auto line = [&](ImVec2 p, ImVec2 q, float th, const float* c, float al, float blur = 0, float ba = 0) { const float dx = q.x - p.x, dy = q.y - p.y, h = std::max(th * 3, blur), l = std::sqrt(dx * dx + dy * dy) / 2; M& m = put(SoundCanvas::Thread, ImVec2((p.x + q.x) / 2, (p.y + q.y) / 2), l + h, h, c, al, 0.1f); m.p0 = th; m.p1 = ba; m.rot = std::atan2(dy, dx); };
    for (int pass = 0; pass < (gCvTwo ? 2 : 1); pass++) { side = gCvTwo ? pass * 2 - 1.0f : 0; for (int k = 0; k < kCvLanes; k++) gCvRowY[pass][k] = rowY(k);
    canvasWaves(penX / pps);
    // the glow the sound leaves in the paper, near the needle, row by row
    for (int k = 0; k < kCvLanes; k++) { const CanvasLane& L = gCvLane[k]; if (L.fade < 0.02f) continue; put(SoundCanvas::Halo, at(k, 2.6f, 0), W * 0.20f, lane * 2.3f, canvasCol(k), L.fade * 0.42f * L.lvl, 0.2f); }
    // the rows: always there. A fine line, and a body as wide as the sound is loud
    for (int k = 0; k < kCvLanes; k++) {
        const CanvasLane& L = gCvLane[k]; if (k == kCvLanes - 1 && L.fade < 0.02f) continue; const float len = penX / pps * 1.25f; const ImVec2 p = at(k, 0, 0), q = at(k, len, 0); const bool deep = L.y > 0.66f;
        if (k < 5) continue;
        if (!L.kind) { M& m = put(SoundCanvas::Swell, at(k, len / 2, 0), len * pps / 2, lane * 1.05f, canvasCol(k), 0.42f * L.fade, 0); const float* c = canvasCol(k); for (int i = 0; i < 3; i++) m.b[i] = 0.45f + 0.55f * c[i]; m.tex = L.tex; m.p0 = (float)k; m.p1 = 1.0f - std::min(1.0f, len * 16 / SoundCanvas::kHist); m.scroll = (float)std::fmod(gCvT * pps, 40000.0) + len * pps / 2; m.seed = k * 3.7f + 1; m.rot = std::atan2(p.y - q.y, p.x - q.x); }
        (void)q; { ImVec2 a = p; for (int i = 1; i <= 12; i++) { const float u = i / 12.0f, ag = len * u * u; const ImVec2 b = at(k, ag, 0); line(b, a, (0.9f + 0.7f * L.lvl * (1 - u)) * S, canvasCol(k), (0.16f + 0.26f * L.fade) * edge(b.x)); a = b; } }
        (void)0;
        if (false) line(q, p, (deep ? 1.0f + 3.0f * L.lvl : 0.7f) * S, ik, 0.18f + 0.50f * L.fade);
    }
    for (int z = 0; z < 5; z++) { const int k = gCvBody ? z : chanSlot(z); gCvChanY[z] = braid(z, 82); }
    // what was struck: beads on a thread, branches, circles, and links that jump from one row to another
    const CanvasHit* prev[kCvLanes] = {nullptr}; auto where = [&](const CanvasHit& h, float age) { return at(h.lane, age, h.y * lane * 0.82f); };
    for (const CanvasHit& h : gCvHit) {
        const float age = (float)(gCvT - h.t); const CanvasHit* q = prev[h.lane]; prev[h.lane] = &h; if (age * pps > penX * 1.6f) continue;
        ImVec2 p = where(h, age); const float mv = inP(p); p.y += 3.0f * S * mv * cvBreath(h.t, 3.2f); const float f = edge(p.x) * gCvLane[h.lane].fade * std::min(1.0f, std::max(0.12f, 1 + side * h.pan * 1.8f)), pop = (1 + 0.8f * std::exp(-age * 5)) * (1 + 0.09f * mv * cvBreath(h.t + 3, 2.6f)), r = cvR(h.t); const float* c = canvasCol(h.lane); if (f < 0.01f) continue;
        float hot[3]; for (int i = 0; i < 3; i++) hot[i] = ink ? c[i] : 0.35f + 0.65f * c[i];
        if (q && h.kind && h.kind != 2 && h.t - q->t < 5) { const ImVec2 o = where(*q, (float)(gCvT - q->t)); ImVec2 a = o; for (int i = 1; i <= 5; i++) { const float u = i / 5.0f, s = u * u * (3 - 2 * u); const ImVec2 b(o.x + (p.x - o.x) * u, o.y + (p.y - o.y) * s); line(a, b, 0.95f * S, hot, 0.80f * f); a = b; } }
        const float rg = std::exp(-age * 0.55f), big = lane * (0.50f + 0.42f * h.v); auto bead = [&](ImVec2 o, float rad, float al, float glo) { M& m = put(SoundCanvas::Bead, o, rad / 0.45f, rad / 0.45f, c, al, 0); for (int i = 0; i < 3; i++) m.b[i] = 0.5f + 0.5f * c[i]; m.p1 = glo; };
        // while it sounds it radiates: strongest when struck, and a soft pulse for as long as it is on the paper
        auto radiate = [&](float rad) { const float g = (0.34f + 0.66f * rg) * (0.6f + 0.4f * h.v); M& m = put(SoundCanvas::Ripple, p, rad, rad, c, f, 0); for (int i = 0; i < 3; i++) m.b[i] = 0.45f + 0.55f * c[i]; m.p0 = age; m.p1 = g; }; const float beat = 1 + (0.05f + 0.10f * rg) * std::sin(age * 5.7f);
        if (h.kind == 3 && r > 0.45f) { const int n = 1 + (int)(r * 9) % 3; for (int i = 0; i < n; i++) { const float an = -1.25f + 0.9f * cvR(h.t + i * 1.7), l = (13 + 13 * cvR(h.t + i)) * S * ease(age / 1.2f); const ImVec2 b(p.x + std::cos(an) * l, p.y + std::sin(an) * l); line(p, b, 0.8f * S, hot, 0.8f * f); bead(b, 2.4f * S, 0.95f * f, 0.1f); } }
        // the point that came up to the needle stays, for good, as a bead: it lights up when it is played, and the light goes out slowly
        if (h.kind == 1) {      // something that rings: two fine circles, still opening, and a tail as long as it lasts
            const float tl = std::min(age, 6.0f) * pps; radiate(big * 1.75f);
            const int k = h.lane; const float off = k < 5 ? p.y - braid(chanOf(k), p.x) : 0; auto ty = [&](float x) { return k < 5 ? braid(chanOf(k), x) + off : p.y; };      // its tail follows the row it rings on
            for (int i = 0; i < 6; i++) line(ImVec2(p.x + tl * i / 6, ty(p.x + tl * i / 6)), ImVec2(p.x + tl * (i + 1) / 6, ty(p.x + tl * (i + 1) / 6)), (3.4f - 0.5f * i) * S, c, 0.75f * f * (1 - i / 8.0f)); bead(p, (5.2f + 3.6f * h.v) * S * pop * beat, f, rg);
        } else if (h.kind == 2) {      // a beat: a soft sphere giving off rings. Two that were struck close together lean towards each other as they travel, and run into one
            static int count[kCvLanes] = {0}; if (h.seq < 0) h.seq = count[h.lane]++; const CanvasHit* mate = nullptr; for (const CanvasHit& o : gCvHit) if (o.lane == h.lane && o.kind == 2 && o.seq == (h.seq ^ 1)) { mate = &o; break; }      // the same two stay together
            ImVec2 o = p; const float sp = 0.5f + 0.5f * std::sin(age * 0.8f + r * 6.28f); o.y += (sp - 0.5f) * 5 * S;
            if (mate) { const float ma = (float)(gCvT - mate->t), gap = std::fabs(ma - age); if (gap < 2.5f) { const ImVec2 mp = where(*mate, ma); const float k2 = (0.30f + 0.10f * sp) * ease(std::min(age, ma) / 3.5f) * std::min(1.0f, (2.5f - gap) / 0.8f); o.x += (mp.x - p.x) * k2; o.y += (mp.y - p.y) * k2; if (mate->t > h.t) { const ImVec2 mo(mp.x + (p.x - mp.x) * k2, mp.y + (p.y - mp.y) * k2); line(o, mo, 1.2f * S, c, 0.30f * f * k2 * 2.5f, 13 * S, 0.55f); } } }
            const float rad = (4.6f + 4.0f * h.v) * S * pop * beat; { M& m = put(SoundCanvas::Ripple, o, (30 + 26 * h.v) * S, (30 + 26 * h.v) * S, c, f, 0); for (int i = 0; i < 3; i++) m.b[i] = 0.45f + 0.55f * c[i]; m.p0 = age; m.p1 = (0.40f + 0.60f * rg) * (0.6f + 0.4f * h.v); } bead(o, rad, f, rg);
        }
        else if (h.kind == 3) { radiate((26 + 22 * h.v) * S); bead(p, (3.3f + 2.4f * h.v) * S * pop * beat, f, rg); }
    }
    gCvDots.clear(); auto dot = [&](ImVec2 p, float rad, const float* c, float a) { if (a <= 0.015f) return; const float k = inP(p), y = (0.30f * c[0] + 0.55f * c[1] + 0.15f * c[2]) * (ink ? 1.0f : 0.80f); gCvDots.push_back({p.x, p.y, rad, ImGui::ColorConvertFloat4ToU32(ImVec4(y + (c[0] - y) * k, y + (c[1] - y) * k, y + (c[2] - y) * k, std::min(1.0f, a)))}); };
    // one note is a small group of points, each with its own breath. It is the same group before the line and after it
    auto group = [&](ImVec2 p, double id, float rad, float a, const float* own, const float* tint) {
        const float mv = inP(p); float o[3], c[3]; std::memcpy(o, own, sizeof o); std::memcpy(c, tint, sizeof c); p.y += 3.5f * S * mv * cvBreath(id, 3.4f); dot(p, rad * (1 + 0.16f * mv * cvBreath(id + 5, 2.6f)), o, a);
        for (int n = 0; n < 5; n++) { const double q = id * 1.31 + n * 7.7; const float an = 6.2832f * cvR(q), d = (7 + 15 * cvR(q + 2)) * S; dot(ImVec2(p.x + std::cos(an) * d, p.y + std::sin(an) * d * 0.85f + 3.0f * S * mv * cvBreath(q, 2.8f + n * 0.4f)), rad * (0.34f + 0.30f * cvR(q + 4)) * (1 + 0.22f * mv * cvBreath(q + 1, 2.2f + n * 0.3f)), c, a * (0.40f + 0.40f * cvR(q + 6))); }
    };
    auto trace = [&](ImVec2 p, int k, float age, float al, double id) { const float n = std::exp(-age * 1.2f), a = al * std::min(1.0f, std::max(0.0f, p.x / (penX * 0.05f))); float w[3]; for (int q = 0; q < 3; q++) w[q] = 0.45f * ik[q] + 0.55f * canvasCol(k)[q]; group(p, id, (3.5f + 1.0f * n) * S, a, w, canvasCol(k)); };

    // what is coming: points waiting on the paper, close together far away, opening up towards the needle
    const float A = bedL - penX; static const float cool[3] = {0.45f, 0.62f, 1.0f}; const NatureSrc& N = gMagenta.nature; const bool nat = N.on.load();
    ImVec2 lp; float la = 99; auto ahead = [&](int k, float ah, float y, float al, double id) { const float u = std::min(1.0f, ah / 22.0f), nr = 1 - u; const float px_ = penX + A * u; const ImVec2 p(px_, into(k, px_) + y * lane * 0.82f + rise(-ah) * nr); const float r = (2.3f + 2.2f * nr) * S, a = al * (0.35f + 0.65f * nr) * std::min(1.0f, (bedL - p.x) / 40); if (!gCvBody && ah - la < 3.0f && ah > la) { const float dx = p.x - lp.x, dy = p.y - lp.y, dl = std::sqrt(dx * dx + dy * dy); for (float e = 11 * S; e < dl - 8 * S; e += 8 * S) dot(ImVec2(lp.x + dx * e / dl, lp.y + dy * e / dl), 1.3f * S, warm(k, p.x), 0.6f * a); } lp = p; la = ah; { float w[3]; std::memcpy(w, warm(k, p.x, true), sizeof w); group(p, id, r * 0.95f, a, w, warm(k, p.x)); } };
    for (int k = 0; k < kCvLanes - 1; k++) {
        la = 99; const CanvasLane& L = gCvLane[k]; if (L.fade < 0.02f) continue; if (false) line(ImVec2(penX, rowY(k)), ImVec2(penX + (30 + 110 * L.lvl) * S, rowY(k)), 0.9f * S, cool, 0.55f * L.fade, 8 * S, 0.25f * L.lvl);
        if (gCvLive) continue;
        if (gCvSong) {      // a song heard before: its own beats, still to come. A new one: nobody knows yet
            for (const SongHit& h : gSong.hits) if (h.k == k) { const float ah = h.t - (float)gSongPos; if (ah > 0.03f && ah < 22) ahead(k, ah, 0, L.fade * (0.45f + 0.55f * h.v), h.t); } continue;
        }
        if (NatureSrc::find(gMagenta.slots[k].text) >= 0) {      // a recorded sound: only what is really coming
            if (N.plan[k].empty()) for (float x = penX + 14 * S; x < bedL - 10; x += 9 * S) put(SoundCanvas::Dot, ImVec2(x, into(k, x)), 2.6f * S, 2.6f * S, warm(k, x), 0.75f * L.fade * gMagenta.heard(k, bandPieceT(22 * (x - penX) / A)) * (1 - 0.7f * (x - penX) / A));      // it simply goes on
            for (const auto& n : N.plan[k]) { const float ah = (float)(n.t - N.now()), win = ah < 34 ? gMagenta.heard(k, bandPieceT(ah)) : 0; if (win < 0.05f) continue; if (ah > 0) ahead(k, ah, -n.y, win * L.fade, n.t); else if (-ah * pps < penX * 1.2f) trace(at(k, -ah, -n.y * lane * 0.82f), k, -ah, 0.95f * win * L.fade, n.t); } continue; }
        static const float every[4] = {2.2f, 2.6f, 1.3f, 0.9f}; const float st = every[L.kind] * 0.5f;      // twice as many moments as before
        const double i0 = std::ceil(gCvT / st);
        for (int i = 0; i < 80; i++) { const double t = (i0 + i) * st; const float ah = (float)(t - gCvT); if (ah > 34) break; const float win = gMagenta.heard(k, bandPieceT(ah)); if (win > 0.05f && cvR(t + k) > 0.25f) ahead(k, ah, (cvR(t * 1.7 + k) - 0.5f) * 1.7f, win * L.fade, t); }
        for (int i = 1; i < 80; i++) { const double t = (i0 - i) * st; const float age = (float)(gCvT - t); if (t < 0 || age * pps > penX * 1.3f) break; const float win = gMagenta.heard(k, bandPieceT(-age)); if (win > 0.05f && cvR(t + k) > 0.25f) trace(at(k, age, (cvR(t * 1.7 + k) - 0.5f) * 1.7f * lane * 0.82f), k, age, 1.0f * std::min(1.0f, 1.3f * win) * L.fade, t); }      // an AI sound: the planned points stay where they were
    }
          // the five rows go on, faintly, where nothing has been played yet
    }
    for (int k = 0; k < 5; k++) { if (gCvLane[k].fade < 0.02f) continue; const float lv = gCvLane[k].lvl; ImVec2 p(penX, into(k, penX)); for (int i = 1; i <= 30; i++) { const float x = penX + (bedL - penX) * i / 30; const ImVec2 q(x, into(k, x)); line(p, q, (0.85f + 0.8f * lv) * S, warm(k, x), (0.30f + (0.22f + 0.3f * lv) * near(x)) * (1 - (i - 0.5f) / 30) * gCvLane[k].fade, 9 * S, (0.20f + 0.40f * lv) * near(x)); p = q; } }
    { int who[5]; float code = 0, by = 1; for (int z = 0; z < 5; z++) { who[z] = std::min(4, std::max(0, gCvBody ? z : chanSlot(z))); code += who[z] * by; by *= 8; }
      M& m = put(SoundCanvas::Braid, ImVec2(W / 2, H * 0.5f + cy), W / 2, H * 0.5f, canvasCol(who[3]), 0.95f, 0); std::memcpy(m.b, canvasCol(who[4]), sizeof m.b); for (int k = 0; k < 3; k++) std::memcpy(m.turn + 3 * k, canvasCol(who[k]), 3 * sizeof(float)); m.p0 = S; m.p1 = weave; m.l[0] = code; m.l[1] = brG; m.l[2] = penX; m.l[3] = lane * 0.62f; m.l[4] = std::max(0.0f, 1.0f - penX / pps * 16 / SoundCanvas::kHist); }
    { M& m = put(SoundCanvas::Light, ImVec2(penX, H * 0.5f + cy), 210 * S, H * 0.43f, ik, 1.0f - 0.10f * weave, 0); for (int i = 0; i < 3; i++) m.b[i] = glow[i]; m.scroll = kCvGap * 0.94f * zoom * mul / 0.43f * (1 - 0.80f * weave); m.p0 = split * 0.94f * zoom / 0.43f; m.p1 = weave; m.tex = SoundCanvas::Velvet; }
    return v;
}
// the five channels as one body: each gives its part of the shape and its colour, as much as it sounds. It stands in the middle of the bed
static GLuint canvasCore(float size, float scale, float mix[3], float& level) {
    static SoundCanvas one; static float form[6] = {0}, ca[3] = {0.5f, 0.6f, 1}, cb[3] = {0.8f, 0.8f, 1}, lvS = 0, turn[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; const float dt = std::min(0.05f, ImGui::GetIO().DeltaTime), e = 1 - std::exp(-dt * 3.0f);
    float f[6] = {0}, a[3] = {0}, b[3] = {0}, wa = 1e-4f, wb = 1e-4f, ws = 1e-4f, top = 0;
    for (int z = 0; z < 5; z++) {
        const int k = gCvBody ? z : chanSlot(z); if (k < 0 || k > 4) continue; const auto& q = gMagenta.slots[k]; const bool who = !gCvBody && !q.leaving && (q.text[0] || !q.preset.empty()); const float lv = gCvLane[k].lvl, w = (who || gCvBody ? 0.22f : 0.04f) + lv; const float* c = canvasCol(k);
        float l[6] = {0}; if (who) canvasForm(gMagenta.natVoice(q), bandRole(q), l); else { const int d = 5 - z; l[d] = 0.45f; }
        for (int n = 0; n < 6; n++) f[n] += l[n] * w; ws += w; top = std::max(top, lv); one.ch[z] += (std::min(1.0f, lv * 1.2f) - one.ch[z]) * (1 - std::exp(-dt * (lv > one.ch[z] ? 9.0f : 3.0f))); for (int n = 0; n < 3; n++) one.chC[z * 3 + n] += (c[n] - one.chC[z * 3 + n]) * e; const float hi = w * (1 - z / 4.0f), lo = w * z / 4.0f; for (int n = 0; n < 3; n++) { a[n] += c[n] * lo; b[n] += c[n] * hi; } wa += lo; wb += hi;
    }
    for (int n = 0; n < 6; n++) form[n] += (f[n] / ws * 1.45f * (1 + 0.25f * top) - form[n]) * e; for (int n = 0; n < 3; n++) { ca[n] += (a[n] / wa - ca[n]) * e; cb[n] += (b[n] / wb - cb[n]) * e; } lvS += (top - lvS) * (1 - std::exp(-dt * 7.0f));
    canvasTurn(turn, dt * 0.22f, dt * 0.09f); level = lvS; for (int n = 0; n < 3; n++) { mix[n] = 0.5f * (ca[n] + cb[n]); one.bg[n] = 0; }
    std::vector<SoundCanvas::Mark> v(1); SoundCanvas::Mark& m = v[0]; m.shape = SoundCanvas::Form; m.fine = true; m.x = m.y = m.w = m.h = size / 2; std::memcpy(m.l, form, sizeof form); { const float *hi = zoneTone(0), *lo = zoneTone(2); for (int n = 0; n < 3; n++) { m.a[n] = lo[n] * 0.8f + ca[n] * 0.2f; m.b[n] = 0.28f + 0.72f * hi[n]; } } m.scroll = 1; m.p0 = 0.85f + 0.45f * lvS; m.p1 = 0.2f + 0.8f * lvS; m.seed = 2.3f; std::memcpy(m.turn, turn, sizeof m.turn);
    return one.render(v, size, size, scale, (float)std::fmod(glfwGetTime(), 3000.0)) ? one.texture() : 0;
}
