// AVA OS — the band (agent_band.h) wired to Create. Included once in main.cpp, before magentaTick.
static AgentBand gBand;
// what kind of part a sound plays, when nobody has said: read from its name
static int bandRole(const MagentaSrc::Slot& s) {
    if (s.role >= 0) return s.role;
    std::string t = std::string(s.text) + " " + s.label + " " + s.name;
    for (char& c : t) c = (char)std::tolower((unsigned char)c);
    auto has = [&](std::initializer_list<const char*> w) { for (const char* x : w) if (t.find(x) != std::string::npos) return true; return false; };
    if (has({"drone", "didgeridoo", "tanpura", "hum"})) return AgentBand::Drone;
    if (has({"bell", "bowl", "gong", "chime", "glocken", "vibraphone", "kalimba"})) return AgentBand::Bells;
    if (has({"drum", "808", "percussion", "beat", "groove", "kick", "heartbeat"})) return AgentBand::Pulse;
    if (has({"bass", "sub"})) return AgentBand::Bass;
    if (has({"rain", "ocean", "wind", "noise", "texture", "water", "fire", "forest", "whale", "field"})) return AgentBand::Texture;
    if (has({"pad", "strings", "choir", "organ", "synth"})) return AgentBand::Pad;
    if (has({"piano", "cello", "violin", "flute", "guitar", "voice", "harp", "sax", "trumpet", "clarinet", "melody", "solo"})) return AgentBand::Melody;
    return AgentBand::AsItComes;
}
static float bandPieceT(float ahead) {      // where the piece will be, this many seconds from now (0 .. 1)
    const double len = std::max(1.0, pieceLen()); double t = (gPieceT + ahead) / len;
    if (gPieceLoop) t -= std::floor(t);
    return (float)std::min(1.0, std::max(0.0, t));
}
static void bandSeats() {
    for (int i = 0; i < MagentaSrc::kSlots; i++) {
        const MagentaSrc::Slot& s = gMagenta.slots[i];
        const bool here = i < MagentaSrc::kSlots - 1 && !s.leaving && s.target > 0.01f && (s.text[0] || !s.preset.empty());      // the last source is the journey's words, not a player
        if (!here && gBand.p[i].here) gBand.p[i].ask = AgentBand::Free;      // the chair is empty: the next to sit there starts fresh
        gBand.p[i].here = here; gBand.p[i].role = here ? bandRole(s) : -1;
    }
}
static void bandTick(float dt) {
    if (!gBand.energy) {
        gBand.energy = [](float a) { return curveHeard(bandPieceT(a)); };
        gBand.inPiece = [](int i, float a) { return MagentaSrc::window(gMagenta.slots[i], bandPieceT(a), gMagenta.pieceFade) > 0.02f; };
    }
    bandSeats();
    static const char* demo = getenv("AVA_BAND_DEMO");      // screenshots: AVA_BAND_DEMO=<seconds> is where the band would be by then, AVA_BAND_YOU=1 somebody is playing
    if (demo) {
        static bool done = false; const float y = getenv("AVA_BAND_YOU") ? 1.0f : 0.0f;
        if (!done) { done = true; gBand.on = true; for (int i = 0; i < MagentaSrc::kSlots - 1; i++) if (getenv("AVA_BAND_ALL")) gMagenta.slots[i].target = 0.6f; bandSeats(); const float s = (float)atof(demo); for (float t = 0; t < s; t += 1 / 60.0f) gBand.tick(1 / 60.0f, true, t > s - 3 ? y : 0.0f); }
        return;
    }
    const bool playing = gPiecePlaying && gMagenta.playing();
    static double last = 0;                                 // the piece was moved to another place: what was planned no longer fits
    if (std::fabs(gPieceT - last) > 1.0) gBand.reset();
    last = gPieceT;
    gBand.tick(dt, playing, gMicOn && gIn.running() && gJam.sup.micLive.load() ? gJam.sup.you.load() : 0.0f);
    for (int i = 0; i < MagentaSrc::kSlots; i++) {
        const bool m = gBand.p[i].here;
        gMagenta.bandGain[i] = m ? gBand.p[i].gain : 1.0f; gMagenta.bandDens[i] = m ? gBand.p[i].dens : 0.0f;
    }
}
static void bandSave(FILE* f) { fprintf(f, "band %d %g %g %d %d\n", (int)gBand.on, gBand.turnSec, gBand.give, (int)gBand.answers, (int)gBand.breaths); }
static bool bandLoad(const char* line) {
    int o, a, b; float s, g;
    if (sscanf(line, "band %d %f %f %d %d", &o, &s, &g, &a, &b) != 5) return false;
    gBand.on = o != 0; gBand.turnSec = std::min(60.0f, std::max(8.0f, s)); gBand.give = std::min(1.0f, std::max(0.0f, g)); gBand.answers = a != 0; gBand.breaths = b != 0;
    return true;
}
// what is coming, in piece time (0 .. 1), for the score
struct BandSpan { int slot; float t0, t1; int part; };
static const std::vector<BandSpan>& bandSpans() {
    static std::vector<BandSpan> v; v.clear();
    if (!gBand.on) return v;
    const double len = std::max(1.0, pieceLen());
    for (const auto& u : gBand.turns()) for (int i = 0; i < MagentaSrc::kSlots; i++) if (gBand.p[i].here)
        v.push_back({i, (float)((gPieceT + u.t0 - gBand.now) / len), (float)((gPieceT + u.t0 + u.dur - gBand.now) / len), u.part[i]});
    return v;
}
