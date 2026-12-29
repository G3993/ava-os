// Included by main.cpp on Apple Silicon after the Create controls. Only the
// UI thread reads the surface and applies changes. Cue receives no audio.
#include <deque>
std::string runCue(const std::string&, const std::string&, std::string);

namespace {
using CueJson = nlohmann::json;
constexpr int cueParts = MagentaSrc::kSlots - 1; // keep the piece description private

const MagBank* cueBank(const std::string& name) {
    for (const auto& bank : kMagBank)
        for (const char* t : bank.t) if (name == t) return &bank;
    return nullptr;
}

bool cueEmpty(int i) {
    const auto& s = gMagenta.slots[i];
    return !s.text[0] && s.preset.empty() && !s.leaving;
}

// local includes exact edit values for stale-reply detection. It never leaves
// AVA. Expose only catalog sounds to the director, otherwise use a slot alias.
CueJson cueSurface(bool local) {
    CueJson parts = CueJson::array(), loops = CueJson::array(), levels = CueJson::array();
    bool free = false, freeLoop = false;
    for (int i = 0; i < cueParts; ++i) {
        if (cueEmpty(i)) { free = true; continue; }
        const auto& s = gMagenta.slots[i];
        std::string name = !s.text2[0] && s.preset.empty() && cueBank(s.text) ?
            s.text : "part " + std::to_string(i+1);
        parts.push_back({{"slot", i+1}, {"name", name}, {"percent", (int)std::lround(100*s.target)},
                         {"leaving", s.leaving}, {"shapes", gMagenta.shapes(i)}});
        if (local) parts.back()["controls"] = {s.text, s.text2, s.preset, s.mix, s.target, s.play,
                                               s.artic, s.rot, s.rotAxis, s.pos[0], s.pos[1], s.pos[2]};
    }
    for (int i = 0; i < LiveJam::kLoops; ++i) {
        const auto& lp = gJam.loops[i];
        int state = lp.state.load();
        if (state == 0) freeLoop = true;
        if (state == 1) loops.push_back(i+1);
        if (local) levels.push_back({state, lp.gain.load()});
        else levels.push_back((int)std::lround(100*lp.gain.load()));
    }
    CueJson surface = {{"parts", parts}, {"selected", gMagPick+1}, {"free", free},
                       {"playing", gMagenta.playing()}, {"loops", loops},
                       {"loop_levels", levels}, {"free_loop", freeLoop}};
    if (local) {
        surface["piece"] = {gMood, pieceLen(), gMagenta.drums};
        for (const auto& p : gCurve) surface["curve"].push_back({p.x, p.y});
    } else {
        for (const auto& bank : kMagBank)
            for (const char* t : bank.t) surface["available"].push_back(t);
    }
    return surface;
}

std::string applyMusicCue(const std::string& response) {
    const std::string invalid = "Cue could not apply that change.";
    const auto j = CueJson::parse(response, nullptr, false);
    if (!j.is_object() || !j.contains("tool") || !j["tool"].is_string()) return invalid;
    const std::string tool = j["tool"];
    if (tool == "observe.pass" && j.contains("reason") && j["reason"].is_string())
        return j["reason"].get<std::string>();
    if (j.size() != 2 || !j.contains("arguments") || !j["arguments"].is_object()) return invalid;
    const auto& a = j["arguments"];
    auto number = [&](const char* k) -> int {
        if (!a.contains(k) || !a[k].is_number_integer() || a[k] < 0 || a[k] > 100) return -1;
        return a[k].get<int>();
    };
    auto word = [&](const char* k) -> std::string {
        return a.contains(k) && a[k].is_string() ? a[k].get<std::string>() : "";
    };
    auto option = [&](const std::string& value, std::initializer_list<const char*> names) {
        int i = 0;
        for (auto t : names) { if (value == t) return i; ++i; }
        return -1;
    };
    const int k = number("slot") - 1, percent = number("percent");
    if (tool == "instrument.add" && a.size() == 1) {
        const std::string name = word("sound");
        if (!cueBank(name)) return invalid;
        for (int i = 0; i < cueParts; ++i) if (cueEmpty(i)) {
            composerSound(i, name.c_str(), true);
            return "Added " + name;
        }
        return "No free instrument slot.";
    }
    if (tool == "journey.bend" && a.size() == 1) {
        const auto d = word("direction");
        if (d != "up" && d != "down") return invalid;
        bendJourney(d == "up" ? 0.25f : -0.25f);
        return "Journey bent " + d;
    }
    if (tool == "loop.grab" && a.size() == 1 && gMagenta.playing()) {
        const int bars = number("bars");
        if (bars != 4 && bars != 8) return invalid;
        auto g = gJam.grab(bars);
        if (g.slot < 0) return g.why;
        gCreateRight = 2;
        char line[100];
        snprintf(line, sizeof line, "Loop %d  /  %.1f s%s", g.slot+1, g.seconds, g.beat ? "" : " (estimated)");
        return line;
    }
    if (a.size() != 2 || k < 0) return invalid;
    const auto index = std::to_string(k+1);
    if (tool == "loop.level") {
        if (!gMagenta.playing() || k >= LiveJam::kLoops || gJam.loops[k].state.load() != 1 || percent < 0) return invalid;
        gJam.loops[k].gain.store(percent * 0.01f);
        return "Loop " + index + " at " + std::to_string(percent) + "%";
    }
    if (k >= cueParts || cueEmpty(k) || gMagenta.slots[k].leaving) return invalid;
    auto& s = gMagenta.slots[k];
    std::string result = "Part " + index + "  /  ";
    if (tool == "instrument.weight" && percent >= 0) {
        composerWeight(k, percent * 0.01f);
        result += "weight " + std::to_string(percent) + "%";
    } else if (tool == "instrument.when") {
        const auto mode = word("mode");
        int v = option(mode, {"always", "touch", "waves"});
        if (v < 0) return invalid;
        s.play = v;
        result += mode;
    } else if (tool == "instrument.articulation" && gMagenta.shapes(k) && gMagenta.articulations()) {
        const auto style = word("style");
        int v = option(style, {"natural", "bow", "pluck", "strike", "swell", "glide"});
        if (v < 0) return invalid;
        s.artic = v - 1;
        result += style;
    } else if (tool == "instrument.step" && gMagenta.shapes(k)) {
        const auto toward = word("toward");
        int v = option(toward, {"soft", "intense", "still", "moving", "close", "vast"});
        if (v < 0) return invalid;
        float q[3];
        MagentaSrc::spin(s.rotAxis, s.rot, s.pos, q);
        q[v/2] = std::clamp(q[v/2] + (v%2 ? 0.25f : -0.25f), -1.f, 1.f);
        MagentaSrc::spin(s.rotAxis, -s.rot, q, s.pos);
        result += toward;
    } else return invalid;
    gMagPick = k;
    gMagenta.save();
    return result;
}

struct MusicCue {
    char words[256] = {};
    std::string status = "Try add cello or increase intensity";
    std::string asked;                                   // the cue being worked on
    struct Past { std::string words, result; bool done; };   // done: it changed the music (not a refusal)
    std::deque<Past> past;                               // the last cues and what each did, newest first
    std::deque<std::string> queue;                       // AVA_CUE_TEST: cues sent one after another (screenshots)
    CueJson before;
    std::future<std::string> reply;
    std::chrono::steady_clock::time_point started;
    int revision = 0;
} musicCue;

void submitMusicCue(const char* words) {
    auto& c = musicCue;
    if (c.reply.valid() || !*words) return;
    auto surface = cueSurface(false);
    surface["revision"] = ++c.revision;
    c.before = cueSurface(true);
    c.started = std::chrono::steady_clock::now();
    c.status = "Reading the controls...";
    c.asked = words;
    c.reply = std::async(std::launch::async, runCue, gMagenta.python(),
                         gMagenta.workerPath("cue_director.py"),
                         CueJson({{"words", words}, {"surface", surface}}).dump());
}

void pollMusicCue() {
    auto& c = musicCue;
    using namespace std::chrono;
    if (!c.reply.valid() || c.reply.wait_for(milliseconds(0)) != std::future_status::ready) return;
    const auto answer = c.reply.get();
    bool done = false;
    if (answer.empty()) {
        // say what is actually missing: Cue is one bundled script run by a Python 3
        const std::string py = gMagenta.python(), script = gMagenta.workerPath("cue_director.py");
        if (access(py.c_str(), X_OK) != 0) c.status = "Cue needs Python 3 and found none at " + py;
        else if (access(script.c_str(), R_OK) != 0) c.status = "Cue's script is missing from the app (cue_director.py): build AVA OS again";
        else c.status = "Cue did not answer within 3 seconds (" + py + "). Try again.";
    }
    else if (steady_clock::now() - c.started > seconds(3) || c.before != cueSurface(true))
        c.status = "The controls moved while Cue was reading them. Try again.";
    else {
        c.status = applyMusicCue(answer);
        const auto j = CueJson::parse(answer, nullptr, false);
        done = j.is_object() && j.value("tool", std::string()) != "observe.pass" && c.status != "Cue could not apply that change."
            && c.status != "No free instrument slot.";
    }
    c.past.push_front({c.asked, c.status, done});
    while (c.past.size() > 8) c.past.pop_back();
    c.asked.clear();
}

// AVA_CUE_TEST="add cello;pluck cello": send these one after another, nothing saved (for screenshots)
bool cueTestBusy() {
    auto& c = musicCue;
    static bool once = false;
    if (!once) {
        once = true;
        if (const char* t = getenv("AVA_CUE_TEST")) {
            gMagenta.noSave = true;
            std::string all = t; size_t a = 0;
            while (a <= all.size()) { const size_t b = std::min(all.find(';', a), all.size()); if (b > a) c.queue.push_back(all.substr(a, b - a)); a = b + 1; }
        }
    }
    static auto rest = std::chrono::steady_clock::now();      // a moment between cues, as a person leaves
    if (c.reply.valid()) rest = std::chrono::steady_clock::now();
    else if (!c.queue.empty() && std::chrono::steady_clock::now() - rest > std::chrono::milliseconds(700)) {
        static int hold = 0;                      // AVA_CUE_HOLD: stop before the last one answers, to picture it working
        if (c.queue.size() == 1 && getenv("AVA_CUE_HOLD")) { if (!hold++) { c.asked = c.queue.front(); c.started = std::chrono::steady_clock::now(); } return hold < 30; }
        submitMusicCue(c.queue.front().c_str()); c.queue.pop_front();
    }
    return c.reply.valid() || !c.queue.empty();
}

// The field, a round send button (Enter sends too), and under it what is going on:
// the cue being worked on, then the last cues with what each one did.
float cueLineH() { return (gFontSmall ? gFontSmall : ImGui::GetFont())->FontSize + 4; }
void drawCueField(float width, int lines) {
    auto& c = musicCue;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool held = !c.reply.valid() && !c.asked.empty();      // the screenshot hook only
    const bool busy = c.reply.valid() || held;
    const float bh = 32, bw = 32;
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, bh / 2);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, (bh - ImGui::GetFontSize()) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::SetNextItemWidth(width - bw - 8);
    static bool refocus = false;
    if (refocus) { ImGui::SetKeyboardFocusHere(); refocus = false; }
    bool go = ImGui::InputTextWithHint("##musicCue", "Cue: tell the music what to do...", c.words,
                                      sizeof c.words, ImGuiInputTextFlags_EnterReturnsTrue);
    if (go) refocus = true;                                      // Enter keeps the field, for the next cue
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("Type one change and press Enter (or the arrow).\nadd cello  \xC2\xB7  more cello  \xC2\xB7  set cello to 65%%  \xC2\xB7  pluck cello  \xC2\xB7  let cello play in waves\nmake cello more intense  \xC2\xB7  increase intensity  \xC2\xB7  bring it down\nloop four bars  \xC2\xB7  set loop one to half   (loops need the music playing)\nInstrument weights guide what is written next. Loop faders change recorded volume.");
    ImGui::PopStyleVar(3);
    // send: a filled circle with an arrow, bright once there is something to send
    const ImVec2 bc(p0.x + width - bw / 2, p0.y + bh / 2);
    ImGui::SetCursorScreenPos(ImVec2(bc.x - bw / 2, p0.y));
    const bool can = *c.words && !busy;
    if (ImGui::InvisibleButton("##cueSend", ImVec2(bw, bh)) && can) go = true;
    const bool hv = ImGui::IsItemHovered();
    const double now = ImGui::GetTime();
    if (busy) {      // working: a turning arc where the arrow was
        dl->AddCircle(bc, bw / 2 - 1, IM_COL32(255, 255, 255, 40), 32, 1.5f);
        const float a0 = (float)std::fmod(now * 5.0, 6.2831853);
        dl->PathArcTo(bc, bw / 2 - 1, a0, a0 + 1.9f, 16); dl->PathStroke(IM_COL32(120, 190, 255, 255), 0, 2.2f);
    } else {
        dl->AddCircleFilled(bc, bw / 2, can ? IM_COL32(255, 255, 255, hv ? 220 : 255) : IM_COL32(255, 255, 255, 26), 32);
        const ImU32 ink = can ? IM_COL32(10, 10, 12, 255) : IM_COL32(255, 255, 255, 110);
        dl->AddLine(ImVec2(bc.x, bc.y + 6), ImVec2(bc.x, bc.y - 6), ink, 2.0f);
        dl->AddLine(ImVec2(bc.x - 5, bc.y - 1), ImVec2(bc.x, bc.y - 6.5f), ink, 2.0f);
        dl->AddLine(ImVec2(bc.x + 5, bc.y - 1), ImVec2(bc.x, bc.y - 6.5f), ink, 2.0f);
    }
    if (hv) ImGui::SetTooltip(busy ? "Cue is working on it" : can ? "send (Enter)" : "type a change first");
    if (go && !c.reply.valid() && *c.words) { submitMusicCue(c.words); c.words[0] = 0; }

    // what is going on, newest first
    ImFont* f = gFontSmall ? gFontSmall : ImGui::GetFont();
    const float fs = f->FontSize, lh = fs + 4;
    float y = p0.y + bh + 7;
    const ImVec2 clipA(p0.x, y - 2), clipB(p0.x + width, y + lines * lh);
    dl->PushClipRect(clipA, clipB, true);
    auto line = [&](const std::string& words, const std::string& result, ImU32 cw, ImU32 cr, int mark) {
        float x = p0.x + 2;
        // 0 a tick: it changed the music · 1 a dash: it did not · 2 working
        if (mark == 0) { dl->AddLine(ImVec2(x, y + fs * 0.55f), ImVec2(x + 3, y + fs * 0.8f), cr, 1.6f); dl->AddLine(ImVec2(x + 3, y + fs * 0.8f), ImVec2(x + 8, y + fs * 0.25f), cr, 1.6f); }
        else if (mark == 1) dl->AddLine(ImVec2(x + 1, y + fs * 0.55f), ImVec2(x + 7, y + fs * 0.55f), cr, 1.6f);
        else dl->AddCircleFilled(ImVec2(x + 4, y + fs * 0.55f), 2.5f + 1.0f * (float)std::sin(now * 6.0), cr, 12);
        x += 15;
        const std::string q = "\"" + words + "\"";
        dl->AddText(f, fs, ImVec2(x, y), cw, q.c_str());
        x += f->CalcTextSizeA(fs, FLT_MAX, 0, q.c_str()).x + 8;
        dl->AddText(f, fs, ImVec2(x, y), cr, result.c_str());
        y += lh;
    };
    int n = 0;
    if (busy && n < lines) {
        static const char* dots[4] = {"working", "working.", "working..", "working..."};
        line(c.asked, dots[(int)(now * 3.0) % 4], IM_COL32(255, 255, 255, 235), IM_COL32(120, 190, 255, 255), 2); n++;
    }
    for (size_t i = 0; i < c.past.size() && n < lines; i++, n++) {
        const auto& h = c.past[i];
        const int fade = n == 0 ? 255 : n == 1 ? 150 : 100;
        line(h.words, h.result, IM_COL32(255, 255, 255, fade * 150 / 255), h.done ? IM_COL32(120, 190, 255, fade) : IM_COL32(255, 196, 120, fade), h.done ? 0 : 1);
    }
    dl->PopClipRect();
    // the lines are cut at the card's edge: the whole of each is on hover
    ImGui::SetCursorScreenPos(clipA);
    ImGui::Dummy(ImVec2(width, lines * lh));
    if (ImGui::IsItemHovered() && (!c.past.empty() || busy)) {
        ImGui::BeginTooltip();
        ImGui::TextDisabled("WHAT CUE DID");
        if (busy) ImGui::Text("\"%s\"  working...", c.asked.c_str());
        for (const auto& h : c.past) ImGui::Text("\"%s\"  %s", h.words.c_str(), h.result.c_str());
        ImGui::EndTooltip();
    }
}
} // namespace

// No devices, tap, microphone permissions or changes to the saved session.
// Pace small callback blocks independently while the UI submits real Cue edits.
static int runMrt3Test(bool extended) {
    using namespace std::chrono;
    std::string d = appSupportFile("magenta");
    mkdir(d.c_str(), 0755);
    gMagenta.setDirs(d);
    gMagenta.noSave = true;
    gMagenta.mic = &gJam;
    std::string why;
    if (!gMagenta.mrt3() || !gMagenta.installed(&why)) {
        fprintf(stderr, "Set AVA_MRT3=1 (or AVA_MRT3_PYTHON). %s\n", why.c_str());
        return 1;
    }
    gPiece.push_back({"Test", {}, 60});
    magMood(2);
    gMagenta.power(true);
    while (gMagenta.state() == MagentaSrc::Loading) std::this_thread::sleep_for(milliseconds(20));
    if (gMagenta.state() != MagentaSrc::Ready) {
        fprintf(stderr, "%s\n", gMagenta.status().c_str());
        return 1;
    }
    gMagenta.tick(0.01f);
    const int duration = extended ? 6000 : 1400; // 10 ms callbacks
    gMagenta.guide.store(false);
    gMagenta.play();
    double energy = 0;
    int first = -1;
    std::atomic<int> blocks{0};
    constexpr int N = 480;
    std::thread callbacks([&] {
        float l[N], r[N], cl[N], cr[N];
        auto next = steady_clock::now();
        for (int b = 0; b < duration; ++b) {
            for (int i = 0; i < N; ++i)
                l[i] = r[i] = 0.08f * std::sin(6.2831853 * (b < 600 ? 220 : 330) * (b*N+i) / 48000.);
            gJam.pushMic(l, r, N);
            if (!MagentaSrc::readCb(&gMagenta, l, r, N)) { blocks = -1; return; }
            for (int i = 0; i < N; ++i) {
                if (first < 0 && std::fabs(l[i]) > 1e-5f) first = b;
                energy += l[i]*l[i] + r[i]*r[i];
            }
            gJam.process(l, r, N, cl, cr);
            blocks = b+1;
            next += milliseconds(10);
            std::this_thread::sleep_until(next);
        }
    });
    const auto origin = curveAt(0.43f);
    const char* requests[] = {"add low cello", "set cello to 65%", "make cello more intense",
                              "pluck cello", "let cello play in waves", "increase intensity",
                              "loop four bars", "set loop one to half"};
    float maxMs = 0;
    int sent = 0, lastDrop = 0;
    while (blocks >= 0 && blocks < duration) {
        gMagenta.guide.store(blocks >= 250); // first prove PLAY works with FOLLOW off
        gPieceT = blocks.load() * 0.01;
        const float height = curveAt((float)(gPieceT / pieceLen()));
        gMagenta.lean[0] = (height - 0.5f) * 0.9f;
        gMagenta.journeyLevel.store(journeyGain(height));
        gMagenta.tick(0.01f);
        maxMs = std::max(maxMs, gMagenta.frameMs);
        if (gMagenta.dropped != lastDrop) {
            lastDrop = gMagenta.dropped;
            fprintf(stderr, "interruption at %.2fs, last frame %.1f ms, longest observed %.1f ms\n",
                    blocks.load() * 0.01, gMagenta.frameMs, maxMs);
        }
        if (musicCue.reply.valid()) {
            pollMusicCue();
            if (!musicCue.reply.valid()) fprintf(stderr, "%s -> %s\n", requests[sent-1], musicCue.status.c_str());
        } else if (sent < 8 && blocks >= (sent < 6 ? 75 + 100*sent : 1150 + 100*(sent-6))) {
            submitMusicCue(requests[sent++]);
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
    callbacks.join();
    gMagenta.pause();
    const auto& s = gMagenta.slots[4];
    const double rms = std::sqrt(energy / (double(duration) * N * 2));
    bool ok = first >= 0 && first < 200 && std::isfinite(rms) && rms > 1e-4 && blocks == duration &&
        gMagenta.dropped == 0 && sent == 8 && !musicCue.reply.valid() && strstr(s.text, "cello") &&
        std::fabs(s.target - 0.65f) < 0.001f && s.artic == 1 && s.play == 2 && s.pos[0] > 0.2f &&
        curveAt(0.43f) > origin && gJam.loops[0].state.load() == 1 && gJam.loops[0].gain.load() == 0.5f;
    fprintf(stderr, "MRT3 blocks=%d rms=%.5f first_ms=%d gaps_or_overruns=%d %s\n",
            blocks.load(), rms, first*10, gMagenta.dropped, ok ? "PASS" : "FAIL");
    gMagenta.power(false);
    return ok ? 0 : 1;
}
