// Included by main.cpp on Apple Silicon after the Create controls. Only the
// UI thread reads the surface and applies changes. Cue receives no audio.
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
    c.reply = std::async(std::launch::async, runCue, gMagenta.python(),
                         gMagenta.workerPath("cue_director.py"),
                         CueJson({{"words", words}, {"surface", surface}}).dump());
}

void pollMusicCue() {
    auto& c = musicCue;
    using namespace std::chrono;
    if (!c.reply.valid() || c.reply.wait_for(milliseconds(0)) != std::future_status::ready) return;
    const auto answer = c.reply.get();
    if (answer.empty()) c.status = "Check the Cue Python environment.";
    else if (steady_clock::now() - c.started > seconds(3) || c.before != cueSurface(true))
        c.status = "Controls changed or timed out. Try again.";
    else c.status = applyMusicCue(answer);
}

void drawCueField(float width) {
    auto& c = musicCue;
    const float x = ImGui::GetCursorPosX();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
    ImGui::SetNextItemWidth(width - 64);
    bool go = ImGui::InputTextWithHint("##musicCue", "Cue  /  Direct the music...", c.words,
                                      sizeof c.words, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("One music edit at a time. Try add cello, more cello, pluck it, make it more intense, loop four bars or set loop one to half.\nInstrument weights guide the generator. Loop faders change recorded volume.");
    ImGui::SameLine(0, 6);
    ImGui::BeginDisabled(c.reply.valid());
    go |= ImGui::Button("Apply", ImVec2(58, 0));
    ImGui::EndDisabled();
    ImGui::PopStyleVar(2);
    if (go && !c.reply.valid() && *c.words) { submitMusicCue(c.words); c.words[0] = 0; }
    if (gFontSmall) ImGui::PushFont(gFontSmall);
    ImGui::SetCursorPosX(x);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled("%s", c.status.c_str());
    ImGui::PopTextWrapPos();
    if (gFontSmall) ImGui::PopFont();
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
