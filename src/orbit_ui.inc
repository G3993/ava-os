// ARTIFACT > ORBITS: the bed's five rings with planets going round them. A planet sounds, and is felt on its ring, each time it
// passes a gate or another planet. Click a ring to add, drag to move, right-click to mute. Sound engine: orbit_synth.h
#include <thread>
#include <mutex>
static OrbitSynth gOrb;
static std::string natureDir();
static int gObP = -1, gObGz = -1, gObGi = -1, gObTool = 0, gObSnd = 0, gObUser = 0; static double gObDirty = 0; static std::string gObMsg; static double gObMsgT = -99;
static const int kObBuilt = 12; static std::string gObName[OrbitSynth::NB], gObFile[OrbitSynth::NB]; static std::atomic<int> gObBad{-1};
static void obSay(const std::string& s) { gObMsg = s; gObMsgT = glfwGetTime(); }

// ── sounds: eight recorded notes and four made here; any file of yours joins them ──
static void obPublish(int slot, std::vector<float> x, float midi, float keep) {
    float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v)); if (pk < 1e-5f || slot < 0 || slot >= OrbitSynth::NB) { gObBad = slot; return; }
    size_t a = 0; while (a < x.size() && std::fabs(x[a]) < pk * 0.01f) a++; a = a > 48 ? a - 48 : 0; x.erase(x.begin(), x.begin() + (long)a); if (x.size() > (size_t)(keep * 48000)) x.resize((size_t)(keep * 48000));
    auto* s = new OrbitSynth::Sample(); for (float& v : x) v *= 0.85f / pk;      // kept for as long as AVA runs: a planet may be reading it
    if (midi > 0) { float best = 99; for (int n = 20; n < 100; n++) { const int c = n % 12; if ((c == 0 || c == 2 || c == 4 || c == 7 || c == 9) && std::fabs(n - midi) < std::fabs(best)) best = n - midi; } s->tune = best; }      // every tuned sound lands on the same five notes
    for (int k = 0; k < OrbitSynth::kPeaks; k++) { const size_t i0 = x.size() * k / OrbitSynth::kPeaks, i1 = std::max(i0 + 1, x.size() * (k + 1) / OrbitSynth::kPeaks); for (size_t i = i0; i < i1 && i < x.size(); i++) s->peak[k] = std::max(s->peak[k], std::fabs(x[i])); }
    s->x = std::move(x); gOrb.bank[slot].store(s, std::memory_order_release);
}
static bool obDecode(const std::string& f, float sec, std::vector<float>& out) {
#ifdef __APPLE__
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)f.c_str(), (CFIndex)f.size(), false); ExtAudioFileRef a = nullptr; const OSStatus st = u ? ExtAudioFileOpenURL(u, &a) : -1; if (u) CFRelease(u); if (st || !a) return false;
    AudioStreamBasicDescription in = {}, d = {}; UInt32 sz = sizeof in; ExtAudioFileGetProperty(a, kExtAudioFileProperty_FileDataFormat, &sz, &in); const UInt32 ch = std::min<UInt32>(2, std::max<UInt32>(1, in.mChannelsPerFrame));
    d.mSampleRate = 48000; d.mFormatID = kAudioFormatLinearPCM; d.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked; d.mBitsPerChannel = 32; d.mChannelsPerFrame = ch; d.mFramesPerPacket = 1; d.mBytesPerFrame = d.mBytesPerPacket = 4 * ch;
    bool good = !ExtAudioFileSetProperty(a, kExtAudioFileProperty_ClientDataFormat, sizeof d, &d); std::vector<float> b((size_t)8192 * ch);
    while (good && out.size() < (size_t)(sec * 48000)) { AudioBufferList l; l.mNumberBuffers = 1; l.mBuffers[0] = {ch, (UInt32)(b.size() * 4), b.data()}; UInt32 n = 8192; if (ExtAudioFileRead(a, &n, &l)) good = false; if (!n || !good) break; for (UInt32 i = 0; i < n; i++) out.push_back(ch == 2 ? 0.5f * (b[i * 2] + b[i * 2 + 1]) : b[i]); }
    ExtAudioFileDispose(a); return good && !out.empty();
#else
    (void)f; (void)sec; (void)out; return false;
#endif
}
static void obLoadBuilt() {
    static const char* nm[kObBuilt] = {"Kalimba", "Glass", "Harp", "Piano", "Chimes", "Crystal", "Frame drum", "Hands", "Boom", "Bell", "Tick", "Shaker"};
    static const char* fl[kObBuilt] = {"kalimba_56.44", "glass_65.89", "harp_57.99", "piano_59.98", "chimes_54.12", "crystal_62.00", "frame_36", "hands_38", "", "", "", "shaker_38"};
    for (int i = 0; i < kObBuilt; i++) gObName[i] = nm[i];
    const std::string dir = natureDir();
    std::thread([dir] {
        for (int i = 0; i < kObBuilt; i++) {
            std::vector<float> x; const bool drum = i == 6 || i == 7 || i == 11; if (*fl[i] && !dir.empty()) obDecode(dir + "/" + fl[i] + ".m4a", 8, x);
            if (!x.empty()) { const char* us = strrchr(fl[i], '_'); obPublish(i, std::move(x), drum ? 0 : (float)atof(us + 1), 8); continue; }
            // made here: also what stands in where a recording cannot be read
            const float len = i == 8 ? 1.4f : i == 10 || drum ? 0.25f : 2.5f; x.resize((size_t)(len * 48000)); double ph = 0; uint32_t r = 9; float hp = 0;
            for (size_t n = 0; n < x.size(); n++) { const float t = n / 48000.0f; r ^= r << 13; r ^= r >> 17; r ^= r << 5; const float w = (float)(r >> 8) / 8388608.0f - 1; const float at = std::min(1.0f, t * 900);
                if (i == 8 || i == 6 || i == 7) { ph += (55 + 120 * std::exp(-t * 28)) / 48000 * (i == 8 ? 1 : 2.2f); x[n] = at * (float)std::sin(6.283185307 * ph) * std::exp(-t * (i == 8 ? 3.6f : 16)); }
                else if (i == 10 || i == 11) { hp += (w - hp) * 0.35f; x[n] = at * (i == 10 ? (float)std::sin(6.2831853f * 1760 * t) * std::exp(-t * 55) : (w - hp) * std::exp(-t * 32)); }
                else { const float f = i == 9 ? 440.0f : 330.0f; float s = 0; static const float ra[5] = {1, 2.0f, 2.76f, 4.07f, 5.4f}; for (int k = 0; k < 5; k++) s += std::sin(6.2831853f * f * ra[k] * t) * std::exp(-t * (1.6f + 1.9f * k)) / (1 + k); x[n] = at * s; } }
            obPublish(i, std::move(x), i == 8 ? 33 : i == 9 ? 69 : i == 10 ? 93 : 0, 8);
        } }).detach();
}
static int obUserSound(const std::string& f) {      // its place in the bank, at once; the sound arrives a moment later
    for (int i = kObBuilt; i < OrbitSynth::NB; i++) if (gObFile[i] == f) return i;
    if (kObBuilt + gObUser >= OrbitSynth::NB) { obSay("That is all the sounds that fit"); return -1; }
    const int k = kObBuilt + gObUser++; gObFile[k] = f; gObName[k] = std::filesystem::path(f).stem().string(); std::thread([f, k] { std::vector<float> x; if (obDecode(f, 20, x)) obPublish(k, std::move(x), 0, 20); else gObBad = k; }).detach(); return k;
}

// ── the scene: undo, saving ──
struct ObScene { struct P { bool on, mute; int ring, dir, snd; uint32_t seed; float beats, level, pitch, in, out, u; } p[OrbitSynth::NP]; float gv[5][OrbitSynth::NG], ga[5][OrbitSynth::NG]; };
static std::vector<ObScene> gObUndo;
static ObScene obTake() { ObScene s; for (int i = 0; i < OrbitSynth::NP; i++) { auto& q = gOrb.p[i]; s.p[i] = {q.on, q.mute, q.ring, q.dir, q.snd, q.seed, q.beats, q.level, q.pitch, q.in, q.out, q.u}; } for (int z = 0; z < 5; z++) for (int k = 0; k < OrbitSynth::NG; k++) { s.gv[z][k] = gOrb.g[z][k].vel; s.ga[z][k] = gOrb.g[z][k].at; } return s; }
static void obGive(const ObScene& s) { for (int i = 0; i < OrbitSynth::NP; i++) { auto& q = gOrb.p[i]; const auto& o = s.p[i]; q.mute = o.mute; q.ring = o.ring; q.dir = o.dir; q.snd = o.snd; q.seed = o.seed; q.beats = o.beats; q.level = o.level; q.pitch = o.pitch; q.in = o.in; q.out = o.out; if (o.on) { q.u = o.u; q.pos = OrbitSynth::place(o.u, o.seed, gOrb.gravity, gOrb.chaos); q.put = o.u; } q.on = o.on; } for (int z = 0; z < 5; z++) for (int k = 0; k < OrbitSynth::NG; k++) { gOrb.g[z][k].at = s.ga[z][k]; gOrb.g[z][k].vel = s.gv[z][k]; } }
static void obMark() { gObUndo.push_back(obTake()); if (gObUndo.size() > 40) gObUndo.erase(gObUndo.begin()); gObDirty = glfwGetTime(); }
static void obBack() { if (gObUndo.empty()) return; obGive(gObUndo.back()); gObUndo.pop_back(); gObP = gObGz = -1; gObDirty = glfwGetTime(); }
static int obAdd(int z, float pos, int snd) {
    static const float lap[5] = {6, 5, 3, 4, 8}, tone[5] = {12, 7, 0, -5, -12}; static uint32_t seed = (uint32_t)time(nullptr) | 1;
    for (int i = 0; i < OrbitSynth::NP; i++) if (auto& q = gOrb.p[i]; !q.on) { int same = 0; for (auto& o : gOrb.p) same += o.on && o.ring == z; seed = seed * 1664525u + 1013904223u; q.mute = false; q.ring = z; q.dir = same % 2 ? -1 : 1; q.snd = snd; q.seed = seed; q.beats = lap[z] + same; q.level = 0.8f; q.pitch = tone[z]; q.in = 0; q.out = 1;
        const float u = OrbitSynth::unplace(pos, seed, gOrb.gravity, gOrb.chaos); q.u = u; q.pos = pos; q.put = u; q.on = true; return i; }
    obSay("24 planets is all the bed holds"); return -1;
}
static void obStart() { for (auto& z : gOrb.g) for (auto& k : z) k.vel = 0; for (auto& z : gOrb.g) { z[0].at = 0; z[0].vel = 1; } for (auto& q : gOrb.p) q.on = false; }
static void obFirst() { obStart(); obAdd(FEET, 0.55f, 8); obAdd(BELLY, 0.80f, 0); obAdd(HEART, 0.30f, 2); obAdd(HEAD, 0.65f, 1); gOrb.g[BELLY][1].at = 0.5f; gOrb.g[BELLY][1].vel = 0.6f; }
static void saveOrbits() {
    if ((getenv("AVA_SHOT") && !getenv("AVA_ORBIT_TEST")) || getenv("AVA_PULL")) return; FILE* f = fopen(appSupportFile("orbits.txt").c_str(), "w"); if (!f) return;
    fprintf(f, "1 %.1f %.3f %.3f %.3f %.3f\n", gOrb.bpm.load(), gOrb.gravity.load(), gOrb.chaos.load(), gOrb.heard.load(), gOrb.felt.load()); const ObScene s = obTake();
    for (int z = 0; z < 5; z++) for (int k = 0; k < OrbitSynth::NG; k++) if (s.gv[z][k] > 0) fprintf(f, "g %d %.4f %.3f\n", z, s.ga[z][k], s.gv[z][k]);
    for (auto& o : s.p) if (o.on) fprintf(f, "p %d %d %d %u %.3f %.3f %.2f %.3f %.3f %.4f %d %s\n", o.mute, o.ring, o.dir, o.seed, o.beats, o.level, o.pitch, o.in, o.out, o.u, o.snd < kObBuilt ? o.snd : -1, o.snd < kObBuilt ? "-" : gObFile[o.snd].c_str());
    fclose(f);
}
static void loadOrbits() {
    obLoadBuilt(); FILE* f = (getenv("AVA_SHOT") && !getenv("AVA_ORBIT_TEST")) || getenv("AVA_PULL") ? nullptr : fopen(appSupportFile("orbits.txt").c_str(), "r"); float b, g, c, h, e; int v; char l[2400];
    if (!f || !fgets(l, sizeof l, f) || sscanf(l, "%d %f %f %f %f %f", &v, &b, &g, &c, &h, &e) != 6 || v != 1) { if (f) fclose(f); obFirst(); return; }
    auto in = [](float x, float a, float z) { return x >= a ? std::min(x, z) : a; }; obStart(); for (auto& z : gOrb.g) z[0].vel = 0;
    gOrb.bpm = in(b, 45, 190); gOrb.gravity = in(g, 0, 1); gOrb.chaos = in(c, 0, 1); gOrb.heard = in(h, 0, 1); gOrb.felt = in(e, 0, 1); int n = 0, gn[5] = {0};
    while (fgets(l, sizeof l, f)) { int z, m, d, s, at = 0; unsigned sd; float x, y, a[6]; l[strcspn(l, "\n")] = 0;
        if (sscanf(l, "g %d %f %f", &z, &x, &y) == 3 && z >= 0 && z < 5 && gn[z] < OrbitSynth::NG) { gOrb.g[z][gn[z]].at = in(x, 0, 0.9999f); gOrb.g[z][gn[z]++].vel = in(y, 0.25f, 1.4f); }
        else if (n < OrbitSynth::NP && sscanf(l, "p %d %d %d %u %f %f %f %f %f %f %d %n", &m, &z, &d, &sd, a, a + 1, a + 2, a + 3, a + 4, a + 5, &s, &at) == 11 && z >= 0 && z < 5 && at) { if (s < 0) s = obUserSound(l + at); if (s < 0 || s >= OrbitSynth::NB) s = 0; auto& q = gOrb.p[n++]; q.mute = m != 0; q.ring = z; q.dir = d < 0 ? -1 : 1; q.seed = sd; q.beats = in(a[0], 0.5f, 32); q.level = in(a[1], 0, 1.5f); q.pitch = in(a[2], -24, 24); q.in = in(a[3], 0, 0.98f); q.out = in(a[4], 0.02f, 1); q.snd = s; const float u = in(a[5], 0, 0.9999f); q.u = u; q.pos = OrbitSynth::place(u, sd, gOrb.gravity, gOrb.chaos); q.put = u; q.on = true; } }
    fclose(f);
}

// ── recording what the planets play ──
static FILE* gObWav = nullptr; static uint32_t gObWavN = 0; static std::string gObWavPath;
static void obWavHead() { const uint32_t d = gObWavN * 4, r = 36 + d, sr = 48000, br = sr * 4, sz = 16; const uint16_t one = 1, two = 2, al = 4, bits = 16; fseek(gObWav, 0, SEEK_SET); fwrite("RIFF", 1, 4, gObWav); fwrite(&r, 4, 1, gObWav); fwrite("WAVEfmt ", 1, 8, gObWav); fwrite(&sz, 4, 1, gObWav); fwrite(&one, 2, 1, gObWav); fwrite(&two, 2, 1, gObWav); fwrite(&sr, 4, 1, gObWav); fwrite(&br, 4, 1, gObWav); fwrite(&al, 2, 1, gObWav); fwrite(&bits, 2, 1, gObWav); fwrite("data", 1, 4, gObWav); fwrite(&d, 4, 1, gObWav); }
static void obDrain() { unsigned r = gOrb.fr.load(); const unsigned w = gOrb.fw.load(std::memory_order_acquire); if (gObWav) { std::vector<int16_t> b; b.reserve(w - r); for (; r != w; r++) b.push_back((int16_t)std::lrint(32767 * std::min(1.0f, std::max(-1.0f, gOrb.fifo[r & (OrbitSynth::kFifo - 1)])))); if (!b.empty()) gObWavN += (uint32_t)(fwrite(b.data(), 2, b.size(), gObWav) / 2); } gOrb.fr.store(w, std::memory_order_release); }
static void obRecord(bool on) {
    if (on == (gObWav != nullptr)) return;
    if (on) { const char* h = getenv("HOME"); if (!h) h = getenv("USERPROFILE"); const std::string dir = std::string(h ? h : ".") + "/Music/AVA OS"; std::error_code ec; std::filesystem::create_directories(dir, ec); char st[40]; const time_t t = time(nullptr); strftime(st, sizeof st, "%Y-%m-%d %H.%M.%S", localtime(&t)); gObWavPath = dir + "/Orbits " + st + ".wav"; gObWav = fopen(gObWavPath.c_str(), "wb"); if (!gObWav) { obSay("Could not write to Music > AVA OS"); return; } gObWavN = 0; obWavHead(); gOrb.fr.store(gOrb.fw.load()); gOrb.recLost = false; gOrb.rec = true; }
    else { gOrb.rec = false; obDrain(); obWavHead(); const bool bad = ferror(gObWav) != 0; fclose(gObWav); gObWav = nullptr; if (!gObWavN) { std::error_code ec; std::filesystem::remove(gObWavPath, ec); obSay("Nothing was recorded: AVA's sound is off"); } else obSay(bad ? "The recording could not be saved whole" : gOrb.recLost ? "Saved in Music > AVA OS, with a gap in it" : "Saved in Music > AVA OS"); }
}

static void obPlay(bool on) { if (on && !gPlaying && !getenv("AVA_MUTE")) { startAudio(); if (!gPlaying) { obSay("No sound output: pick one under Output"); return; } } gOrb.run = on; }

// ── the bed ──
static float obEdge(float t) { const float a = t * 8; return std::cos((a - std::round(a)) * dsp::kPi / 4); }      // how much further out the octagon is at this part of the way round
static ImVec2 obPt(ImVec2 c, float ap, float t) { const float a = -dsp::kPi / 2 + t * dsp::kTwoPi, r = ap / obEdge(t); return ImVec2(c.x + r * std::cos(a), c.y + r * std::sin(a)); }
static int obRing(int z) { return omRingOf(z); }
static float obMid(int z, float R) { const int i = obRing(z); return R * std::cos(dsp::kPi / 8) * (kOmB[i] + kOmB[i + 1]) / 2; }
static bool obAt(ImVec2 c, float R, ImVec2 m, int* z, float* t) { const float dx = m.x - c.x, dy = m.y - c.y; *t = OrbitSynth::frac(std::atan2(dy, dx) / dsp::kTwoPi + 0.25f); const float q = std::hypot(dx, dy) * obEdge(*t) / (R * std::cos(dsp::kPi / 8)); for (int i = 0; i < 5; i++) if (q >= (i ? kOmB[i] : 0.08f) && q < kOmB[i + 1]) { *z = kOmZ[i]; return true; } return false; }
static void obPick(int i) { gObP = i; gObGz = gObGi = -1; if (i >= 0) gObSnd = gOrb.p[i].snd; }
static void obCut() { if (gObP >= 0 && gOrb.p[gObP].on) { obMark(); gOrb.p[gObP].on = false; } else if (gObGz >= 0) { obMark(); gOrb.g[gObGz][gObGi].vel = 0; } gObP = gObGz = gObGi = -1; }
static void obField(ImDrawList* dl, ImVec2 c, float R) {
    ImGuiIO& io = ImGui::GetIO(); const float dt = std::min(0.05f, io.DeltaTime), now = (float)glfwGetTime(); const ImVec2 m = io.MousePos;
    static int drag = 0; static ImVec2 from; static bool moved = false; static float flash[5] = {0}; static uint32_t seen[OrbitSynth::NP]; static bool first = true; struct Hit { ImVec2 d; float t; int z; }; static std::vector<Hit> hits;
    const bool free = !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) && !gShowHealth;
    int hp = -1, hgz = -1, hgi = -1, hz = -1; float ht = 0;
    if (free && !drag) {
        float best = 17; for (int i = 0; i < OrbitSynth::NP; i++) if (auto& q = gOrb.p[i]; q.on) { const ImVec2 o = obPt(c, obMid(q.ring, R), q.pos); const float d = std::hypot(m.x - o.x, m.y - o.y); if (d < best) { best = d; hp = i; } }
        if (obAt(c, R, m, &hz, &ht) && hp < 0) { best = 11; for (int k = 0; k < OrbitSynth::NG; k++) if (gOrb.g[hz][k].vel > 0) { const ImVec2 o = obPt(c, obMid(hz, R), gOrb.g[hz][k].at), q = obPt(c, obMid(hz, R), ht); const float d = std::hypot(q.x - o.x, q.y - o.y); if (d < best) { best = d; hgz = hz; hgi = k; } } }
        if (hp >= 0 || hz >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(0)) { from = m; moved = false;
            if (hp >= 0) { obPick(hp); drag = 1; } else if (hgi >= 0) { gObP = -1; gObGz = hgz; gObGi = hgi; drag = 2; }
            else if (hz >= 0 && gObTool == 0) { obMark(); const int i = obAdd(hz, ht, gObSnd); if (i >= 0) { obPick(i); gOrb.p[i].poke = 0.8f; obPlay(true); drag = 1; moved = true; } else gObUndo.pop_back(); }
            else if (hz >= 0) { int k = 0; while (k < OrbitSynth::NG && gOrb.g[hz][k].vel > 0) k++; if (k < OrbitSynth::NG) { obMark(); gOrb.g[hz][k].at = ht; gOrb.g[hz][k].vel = 1; gObP = -1; gObGz = hz; gObGi = k; drag = 2; moved = true; } else obSay("Eight gates is all a ring holds"); }
            else if (std::hypot(m.x - c.x, m.y - c.y) < R * 1.1f) gObP = gObGz = gObGi = -1; }
        if (ImGui::IsMouseClicked(1) && hp >= 0) { obMark(); gOrb.p[hp].mute = !gOrb.p[hp].mute; obPick(hp); }
        else if (ImGui::IsMouseClicked(1) && hgi >= 0) { gObP = -1; gObGz = hgz; gObGi = hgi; obCut(); hgi = hgz = -1; }
        if (hp >= 0) { auto& q = gOrb.p[hp]; ImGui::SetTooltip("%s, %s\ndrag to move  \xC2\xB7  right-click to %s", gObName[q.snd].c_str(), kArtZone[q.ring], q.mute ? "unmute" : "mute"); } else if (hgi >= 0) ImGui::SetTooltip("Gate, %s\ndrag to move  \xC2\xB7  right-click to remove", kArtZone[hgz]);
    }
    if (drag) {
        if (!ImGui::IsMouseDown(0) || (drag == 1 ? gObP < 0 : gObGz < 0)) { drag = 0; }
        else { if (!moved && std::hypot(m.x - from.x, m.y - from.y) > 4) { obMark(); moved = true; }
            int z; float t; const bool in = obAt(c, R, m, &z, &t); if (moved && (m.x != from.x || m.y != from.y)) { gObDirty = glfwGetTime(); if (drag == 1) { auto& q = gOrb.p[gObP]; if (in) q.ring = z; const float u = OrbitSynth::unplace(t, q.seed, gOrb.gravity, gOrb.chaos); q.pos = t; q.u = u; q.put = u; } else gOrb.g[gObGz][gObGi].at = t; } }
    }
    for (int i = 0; i < OrbitSynth::NP; i++) { auto& q = gOrb.p[i]; const uint32_t n = q.hits; if (!first && n != seen[i] && q.on) { const ImVec2 o = obPt(c, obMid(q.ring, R), q.pos); hits.push_back({ImVec2(o.x - c.x, o.y - c.y), 0, q.ring}); flash[q.ring] = 1; } seen[i] = n; } first = false; if (hits.size() > 80) hits.erase(hits.begin(), hits.end() - 80);

    // the rings, stacked like Tune's; each one brightens when it is struck
    ImVec2 v[8];
    for (int i = 4; i >= 0; i--) { const int z = kOmZ[i]; flash[z] *= std::exp(-dt * 5); const float lit = std::min(1.0f, 0.6f * flash[z] + 0.5f * gOrb.level[z]), hov = hz == z && hp < 0 ? 5.0f : 0; for (int s = i < 4 ? 4 : 0; s > 0; s--) { for (int k = 0; k < 8; k++) { v[k] = omVert(c, R * kOmB[i + 1] + s * 1.6f, k); v[k].y += s; } dl->AddConvexPolyFilled(v, 8, IM_COL32(0, 0, 0, 20)); }
        for (int k = 0; k < 8; k++) v[k] = omVert(c, R * kOmB[i + 1], k); const int g = (int)(29 + 2.5f * (4 - i) + hov), b = (int)(46 * lit); dl->AddConvexPolyFilled(v, 8, IM_COL32(g + (int)(b * 0.55f), g + 1 + (int)(b * 0.8f), g + 4 + b, 255)); dl->AddPolyline(v, 8, IM_COL32(150 + (int)(35 * lit), 175 + (int)(50 * lit), 205 + (int)(50 * lit), (int)(50 + 190 * lit)), ImDrawFlags_Closed, 1.0f + 0.6f * lit); }
    for (int k = 0; k < 8; k++) v[k] = omVert(c, R * kOmB[0], k); dl->AddConvexPolyFilled(v, 8, IM_COL32(14, 14, 16, 255)); dl->AddPolyline(v, 8, W(0.18f), ImDrawFlags_Closed, 1);
    for (int i = 0; i < 5; i++) { for (int k = 0; k < 8; k++) v[k] = omVert(c, R * (kOmB[i] + kOmB[i + 1]) / 2, k); dl->AddPolyline(v, 8, W(0.09f), ImDrawFlags_Closed, 1); }
    // gates: a stronger one is longer
    auto gate = [&](int z, float t, float vel, ImU32 col, float th) { const float half = R * 0.92f * (kOmB[obRing(z) + 1] - kOmB[obRing(z)]) / 2 * (0.30f + 0.48f * vel); const ImVec2 a = obPt(c, obMid(z, R) - half, t), b = obPt(c, obMid(z, R) + half, t); dl->AddLine(a, b, col, th); };
    for (int z = 0; z < 5; z++) for (int k = 0; k < OrbitSynth::NG; k++) if (const float vel = gOrb.g[z][k].vel; vel > 0) { const bool on = gObGz == z && gObGi == k; if (on) gate(z, gOrb.g[z][k].at, vel, artBlue(0.25f), 8); gate(z, gOrb.g[z][k].at, vel, on ? artBlue() : W((hgz == z && hgi == k ? 1.0f : 0.45f) + 0.3f * flash[z]), 2.2f); }
    if (!drag && hz >= 0 && hp < 0 && hgi < 0) { if (gObTool) gate(hz, ht, 1, W(0.3f), 2); else dl->AddCircle(obPt(c, obMid(hz, R), ht), 8, W(0.4f), 24, 1.4f); }      // what a click would add
    for (auto& h : hits) { h.t += dt; const float k = h.t / 0.7f; if (k < 1) dl->AddCircle(ImVec2(c.x + h.d.x, c.y + h.d.y), 9 + 30 * (1 - (1 - k) * (1 - k)), artBlue(0.75f * (1 - k) * (1 - k)), 40, 1.8f); } hits.erase(std::remove_if(hits.begin(), hits.end(), [](const Hit& h) { return h.t > 0.7f; }), hits.end());
    // planets, each with the way it came behind it
    static float glow[OrbitSynth::NP] = {0}; static uint32_t gs[OrbitSynth::NP] = {0};
    for (int i = 0; i < OrbitSynth::NP; i++) if (auto& q = gOrb.p[i]; q.on) {
        if (q.hits != gs[i]) { gs[i] = q.hits; glow[i] = 1; } glow[i] *= std::exp(-dt * 6); const float ap = obMid(q.ring, R), t = q.pos, r = 6 + 3.5f * std::min(1.5f, q.level.load()) + 3 * glow[i], al = q.mute ? 0.28f : 1; const ImVec2 o = obPt(c, ap, t);
        if (gOrb.run) { ImVec2 pv = o; for (int k = 1; k <= 22; k++) { const ImVec2 n = obPt(c, ap, OrbitSynth::frac(t - q.dir * k * 0.0065f)); const float f = 1 - k / 22.0f; dl->AddLine(pv, n, W(0.42f * al * f * f), 1 + 3.5f * f); pv = n; } }
        for (int g = 4; g > 0; g--) dl->AddCircleFilled(o, r + g * 2.6f, q.mute ? W(0) : artBlue(0.035f + 0.09f * glow[i]), 32); dl->AddCircleFilled(o, r + 1.5f, IM_COL32(10, 11, 14, 200), 32); dl->AddCircleFilled(o, r, IM_COL32(222, 228, 238, (int)(255 * al)), 32); if (!q.mute) dl->AddCircleFilled(ImVec2(o.x - r * 0.28f, o.y - r * 0.3f), r * 0.42f, W(0.75f), 20);
        if (gObP == i) dl->AddCircle(o, r + 6, artBlue(), 40, 1.8f); else if (hp == i) dl->AddCircle(o, r + 6, W(0.5f), 40, 1.3f); }
    { bool any = false; for (auto& q : gOrb.p) any |= q.on.load(); const char* t = now - gObMsgT < 4 ? gObMsg.c_str() : !any ? "Click a ring to add a planet" : nullptr; if (t) { const ImVec2 s = ImGui::CalcTextSize(t); dl->AddText(ImVec2(std::floor(c.x - s.x / 2), std::floor(c.y + R * 0.96f + 14)), W(0.75f), t); } }
}

// ── the cards ──
static void obBody(int part) {
    const float w = ImGui::GetContentRegionAvail().x, gap = 8; char b[64]; ImVec2 p; ImDrawList* dl = ImGui::GetWindowDrawList(); static bool dragging = false; if (part == 1 && !ImGui::IsMouseDown(0)) dragging = false;
    auto cell = [&](int i, int per, float h) { const float cw = (w - gap * (per - 1)) / per; return ImVec4(std::round(p.x + (i % per) * (cw + gap)), p.y + (i / per) * (h + gap), std::floor(cw), h); };
    auto pill = [&](const char* id, const char* t, ImVec4 c, bool on) { return artPill(id, t, ImVec2(c.x, c.y), ImVec2(c.z, c.w), on); };
    auto end = [&](int rows, float h) { ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, rows * (h + gap) - gap)); };
    auto slide = [&](const char* l, const char* v, float* x, bool scene) { const ObScene was = scene && !dragging ? obTake() : ObScene(); const bool c = artSlide(l, v, x); if (c) { if (scene && !dragging) { gObUndo.push_back(was); if (gObUndo.size() > 40) gObUndo.erase(gObUndo.begin()); dragging = true; } gObDirty = glfwGetTime(); } return c; };
    if (part == 1) {
        artHead("Add", "click a ring"); p = ImGui::GetCursorScreenPos(); if (pill("##obt0", "Planet", cell(0, 2, 34), gObTool == 0)) gObTool = 0; if (pill("##obt1", "Gate", cell(1, 2, 34), gObTool == 1)) gObTool = 1; end(1, 34); ImGui::Dummy(ImVec2(0, 8));
        const bool sel = gObP >= 0 && gOrb.p[gObP].on;
        artHead("Sound", sel ? "of the chosen planet" : "of the next planet"); p = ImGui::GetCursorScreenPos();
        auto take = [&](int s) { if (s < 0) return; gObSnd = s; if (sel) { if (gOrb.p[gObP].snd != s) { obMark(); gOrb.p[gObP].snd = s; gOrb.p[gObP].in = 0; gOrb.p[gObP].out = 1; } gOrb.p[gObP].poke = 0.8f; } };
        for (int i = 0; i < kObBuilt; i++) { snprintf(b, sizeof b, "##obs%d", i); if (pill(b, gObName[i].c_str(), cell(i, 3, 34), gObSnd == i)) take(i); } end(4, 34);
        ImGui::Dummy(ImVec2(0, 0)); p = ImGui::GetCursorScreenPos(); { std::string t = gObSnd >= kObBuilt ? gObName[gObSnd] : "Your own sound..."; if (t.size() > 30) t = t.substr(0, 28) + "..."; if (pill("##obfile", t.c_str(), cell(0, 1, 34), gObSnd >= kObBuilt)) { const std::string f = pickAudioFileDialog("A sound for this planet"); if (!f.empty()) take(obUserSound(f)); } end(1, 34); }
        ImGui::Dummy(ImVec2(0, 10));
        if (sel) {
            auto& q = gOrb.p[gObP]; artHead("Planet", kArtZone[q.ring]);
            // the sound's shape; drag either end to keep only a part of it
            { p = ImGui::GetCursorScreenPos(); const float h = 46; ImGui::InvisibleButton("##obwave", ImVec2(w, h)); static int side = 0; const float x = std::min(1.0f, std::max(0.0f, (ImGui::GetIO().MousePos.x - p.x) / w)); if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
              if (ImGui::IsItemActivated()) { obMark(); side = std::fabs(x - q.in) < std::fabs(x - q.out) ? 0 : 1; } if (ImGui::IsItemActive()) { if (side == 0) q.in = std::min(x, q.out - 0.02f); else q.out = std::max(x, q.in + 0.02f); gObDirty = glfwGetTime(); } if (ImGui::IsItemDeactivated()) q.poke = 0.8f;
              const auto* s = gOrb.bank[q.snd].load(); const int n = OrbitSynth::kPeaks / 2; for (int k = 0; k < n; k++) { const float f = (k + 0.5f) / n, y = s ? std::max(1.0f, std::sqrt(std::max(s->peak[k * 2], s->peak[k * 2 + 1])) * h * 0.46f) : 1; const bool in = f >= q.in && f <= q.out; const float px = std::floor(p.x + f * w); dl->AddRectFilled(ImVec2(px, p.y + h / 2 - y), ImVec2(px + 2, p.y + h / 2 + y), W(in ? 0.7f : 0.14f), 1); }
              for (float f : {q.in.load(), q.out.load()}) { const float px = std::min(p.x + w - 2, std::max(p.x + 1, p.x + f * w)); dl->AddLine(ImVec2(px, p.y), ImVec2(px, p.y + h), artBlue(0.9f), 2); } ImGui::Dummy(ImVec2(0, 4)); }
            float v = q.level / 1.5f; snprintf(b, sizeof b, "%.0f", q.level * 100); if (slide("Volume", b, &v, true)) q.level = v * 1.5f;
            v = (q.pitch + 24) / 48; snprintf(b, sizeof b, "%+.0f", q.pitch.load()); if (slide("Pitch", b, &v, true)) q.pitch = std::round(v * 48 - 24);
            static const float laps[12] = {0.5f, 1, 1.5f, 2, 3, 4, 5, 6, 7, 8, 12, 16}; int li = 0; for (int i = 0; i < 12; i++) if (std::fabs(laps[i] - q.beats) < std::fabs(laps[li] - q.beats)) li = i; v = li / 11.0f; snprintf(b, sizeof b, "%g beat%s", laps[li], laps[li] == 1 ? "" : "s"); if (slide("One lap", b, &v, true)) q.beats = laps[(int)std::lround(v * 11)];
            p = ImGui::GetCursorScreenPos(); if (pill("##obdir", "Turn around", cell(0, 3, 32), false)) { obMark(); q.dir = -q.dir; } if (pill("##obmute", "Mute", cell(1, 3, 32), q.mute)) { obMark(); q.mute = !q.mute; } if (pill("##obdel", "Remove", cell(2, 3, 32), false)) obCut(); end(1, 32);
        } else if (gObGz >= 0 && gOrb.g[gObGz][gObGi].vel > 0) {
            auto& g = gOrb.g[gObGz][gObGi]; artHead("Gate", kArtZone[gObGz]); float v = (g.vel - 0.25f) / 1.15f; snprintf(b, sizeof b, "%.0f", v * 100); if (slide("How hard it hits", b, &v, true)) g.vel = 0.25f + 1.15f * v; p = ImGui::GetCursorScreenPos(); if (pill("##obgdel", "Remove", cell(0, 3, 32), false)) obCut(); end(1, 32);
        } else { ImGui::PushStyleColor(ImGuiCol_Text, W(0.42f)); if (gFontSmall) ImGui::PushFont(gFontSmall); ImGui::TextWrapped("Click a planet or a gate to change it. Drag it along its ring, or a planet to another ring."); if (gFontSmall) ImGui::PopFont(); ImGui::PopStyleColor(); }
        return;
    }
    const bool run = gOrb.run; int n = 0; for (auto& q : gOrb.p) n += q.on; snprintf(b, sizeof b, "%d planet%s", n, n == 1 ? "" : "s"); artHead("Orbits", b);
    p = ImGui::GetCursorScreenPos(); if (ImGui::InvisibleButton("##obplay", ImVec2(w, 46))) obPlay(!run); { const bool h = ImGui::IsItemHovered(); const char* t = run ? "Stop" : "Play"; dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 46), h ? IM_COL32(255, 255, 255, 255) : IM_COL32(238, 238, 240, 255), 23); const ImVec2 s = ImGui::CalcTextSize(t); dl->AddText(ImVec2(std::floor(p.x + (w - s.x) / 2), std::floor(p.y + (46 - s.y) / 2)), IM_COL32(10, 10, 12, 255), t); }
    ImGui::Dummy(ImVec2(0, 4)); p = ImGui::GetCursorScreenPos();
    if (pill("##obundo", "Undo", cell(0, 2, 34), false)) obBack();
    if (pill("##obline", "Line up", cell(1, 2, 34), false)) { obMark(); for (auto& q : gOrb.p) if (q.on) { const float u = q.dir > 0 ? 0.999f : 0.001f; q.u = u; q.pos = OrbitSynth::place(u, q.seed, gOrb.gravity, gOrb.chaos); q.put = u; } } if (ImGui::IsItemHovered()) ImGui::SetTooltip("every planet back to the top, to start together");
    if (gObWav) snprintf(b, sizeof b, "Stop  %u:%02u", gObWavN / 48000 / 60, gObWavN / 48000 % 60); if (artPill("##obrec", gObWav ? b : "Record", ImVec2(cell(2, 2, 34).x, cell(2, 2, 34).y), ImVec2(cell(2, 2, 34).z, 34), gObWav != nullptr, gObWav ? IM_COL32(255, 80, 72, 255) : 0)) obRecord(!gObWav);
    if (pill("##obclear", "Clear", cell(3, 2, 34), false)) { obMark(); obStart(); gObP = gObGz = gObGi = -1; } end(2, 34);
    ImGui::Dummy(ImVec2(0, 12)); artHead("Motion"); float v = (gOrb.bpm - 45) / 145; snprintf(b, sizeof b, "%.0f beats a minute", gOrb.bpm.load()); if (slide("Tempo", b, &v, false)) gOrb.bpm = std::round(45 + 145 * v);
    v = gOrb.gravity; snprintf(b, sizeof b, "%.0f", v * 100); if (slide("Gravity", b, &v, false)) gOrb.gravity = v; if (ImGui::IsItemHovered()) ImGui::SetTooltip("planets linger at the top and fall through the bottom");
    v = gOrb.chaos; snprintf(b, sizeof b, "%.0f", v * 100); if (slide("Chaos", b, &v, false)) gOrb.chaos = v; if (ImGui::IsItemHovered()) ImGui::SetTooltip("uneven steps; a lap still takes as long");
    ImGui::Dummy(ImVec2(0, 12)); artHead("Level"); v = gOrb.heard; snprintf(b, sizeof b, "%.0f", v * 100); if (slide("Heard", b, &v, false)) gOrb.heard = v; v = gOrb.felt; snprintf(b, sizeof b, "%.0f", v * 100); if (slide("Felt", b, &v, false)) gOrb.felt = v;
    ImGui::Dummy(ImVec2(0, 10)); ImGui::PushStyleColor(ImGuiCol_Text, W(0.42f)); if (gFontSmall) ImGui::PushFont(gFontSmall); ImGui::TextWrapped("Space plays and stops. Delete removes. Cmd Z undoes."); if (gFontSmall) ImGui::PopFont(); ImGui::PopStyleColor();
}
static void obKeys() { ImGuiIO& io = ImGui::GetIO(); if (io.WantTextInput) return; if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) obPlay(!gOrb.run); if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false) || ImGui::IsKeyPressed(ImGuiKey_Delete, false)) obCut(); if ((io.KeySuper || io.KeyCtrl) && ImGui::IsKeyPressed(ImGuiKey_Z, true)) obBack(); }
static void obTick() {      // once a frame, on every page
    for (int z = 0; z < 5; z++) gOrb.hz[z] = gTuneHz[z]; obDrain();
    if (gOrb.run && !gPlaying && !getenv("AVA_MUTE")) gOrb.run = false;      // AVA's sound was stopped, and the planets with it
    if (static int t = getenv("AVA_ORBIT_TEST") && atoi(getenv("AVA_ORBIT_TEST")) == 2 ? 30 : -1; t >= 0 && t-- == 0) obRecord(true);      // test: record until the window closes
    if (const int k = gObBad.exchange(-1); k >= 0) obSay("AVA could not read " + gObName[k]);
    if (gObDirty > 0 && glfwGetTime() - gObDirty > 1.0) { gObDirty = 0; saveOrbits(); }
}
