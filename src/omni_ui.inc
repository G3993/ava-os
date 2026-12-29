// OMNISYNTH: the octagon as an instrument. A ring is a part of the body (and an octave), a side is a note.
// Press and slide to play; or let a light travel round every ring, each at its own pace, along one of the paths.
static OmniSynth gOmni;
static double gOmDirty = 0;
static int gOmRing = -1;                                      // whose sound is being chosen: -1 the whole body, else a zone
static const int kOmRow[5] = {HEAD, HEART, BELLY, ROOT, FEET};
static void omTouch() { gOmDirty = glfwGetTime(); }
static void saveOmni() {
    if (getenv("AVA_SHOT") || getenv("AVA_PULL")) return;
    FILE* f = fopen(appSupportFile("omni.txt").c_str(), "w"); if (!f) return;
    fprintf(f, "1 %d %d %d %.3f %.3f %.3f %.3f %.1f\n", gOmni.key.load(), gOmni.scale.load(), gOmni.way.load(), gOmni.bright.load(), gOmni.space.load(), gOmni.heard.load(), gOmni.felt.load(), gOmni.bpm.load());
    for (int z = 0; z < NZONES; z++) fprintf(f, "%d %d\n", gOmni.patch[z].load(), gOmni.speed[z].load());
    for (int p = 0; p < OmniSynth::NP; p++) fprintf(f, "%.3f %.3f %.3f\n", gOmni.knob[p].load(), gOmni.atk[p].load(), gOmni.rel[p].load());
    fclose(f);
}
static void loadOmni() {
    if (getenv("AVA_SHOT") || getenv("AVA_PULL")) return;
    FILE* f = fopen(appSupportFile("omni.txt").c_str(), "r"); if (!f) return;
    auto in = [](float v, float a, float b) { return v >= a ? std::min(v, b) : a; };      // also turns a broken number into the lowest one
    int v, k, s, w; float br, sp, h, fe, b;
    if (fscanf(f, "%d %d %d %d %f %f %f %f %f", &v, &k, &s, &w, &br, &sp, &h, &fe, &b) == 9 && v == 1) {
        gOmni.key = std::min(11, std::max(0, k)); gOmni.scale = std::min(OmniSynth::NSCALE - 1, std::max(0, s)); gOmni.way = std::min(OmniSynth::NPATH - 1, std::max(0, w));
        gOmni.bright = in(br, 0, 1); gOmni.space = in(sp, 0, 1); gOmni.heard = in(h, 0, 1); gOmni.felt = in(fe, 0, 1); gOmni.bpm = in(b, 40, 160);
        for (int z = 0; z < NZONES; z++) { int p, q; if (fscanf(f, "%d %d", &p, &q) != 2) break; gOmni.patch[z] = std::min(OmniSynth::NP - 1, std::max(0, p)); gOmni.speed[z] = std::min(4, std::max(0, q)); }
        for (int p = 0; p < OmniSynth::NP; p++) { float a, c, d; if (fscanf(f, "%f %f %f", &a, &c, &d) != 3) break; gOmni.knob[p] = in(a, 0, 1); gOmni.atk[p] = in(c, 0.002f, 3); gOmni.rel[p] = in(d, 0.05f, 6); }
    }
    fclose(f);
}
static void omOrbit(bool on) { gOmni.orbit.store(on); }

// ── hands: the mouse (id 1), the computer keyboard (100 ..), a MIDI keyboard (200 ..) ──
static int gOmZ = -1, gOmS = -1; static bool gOmDrag = false;
static bool gOmKey[4][8] = {{false}}, gOmSpace = false; static bool gOmMidi[128] = {false};
static void omKeysUp() { for (int r = 0; r < 4; r++) for (int k = 0; k < 8; k++) if (gOmKey[r][k]) { gOmKey[r][k] = false; gOmni.release(100 + r * 8 + k); } }
static void omKeys(const ImGuiKey rows[4][8], bool focused) {
    if (!focused || ImGui::GetIO().WantTextInput) { omKeysUp(); return; }
    static const int zone[4] = {HEAD, HEART, BELLY, ROOT};
    const bool cmd = ImGui::GetIO().KeySuper || ImGui::GetIO().KeyCtrl;
    for (int r = 0; r < 4; r++) for (int k = 0; k < 8; k++) {
        const bool d = ImGui::IsKeyDown(rows[r][k]) && !(cmd && !gOmKey[r][k]);
        if (d != gOmKey[r][k]) { gOmKey[r][k] = d; if (d) gOmni.press(100 + r * 8 + k, zone[r], k, 0.85f); else gOmni.release(100 + r * 8 + k); }
    }
    const bool sp = ImGui::IsKeyDown(ImGuiKey_Space); if (sp && !gOmSpace) omOrbit(!gOmni.orbit.load()); gOmSpace = sp;
}
#ifdef __APPLE__
// a keyboard plays its real notes; low ones at the feet, high ones at the head. A note let go after leaving the page still ends
static bool omMidi(const MidiEvent& e, bool here) {
    const int n = e.a & 127;
    if ((e.type == 0x80 || (e.type == 0x90 && e.b == 0)) && gOmMidi[n]) { gOmMidi[n] = false; gOmni.release(200 + n); return true; }
    if (!here) return false;
    if (e.type == 0x90 && e.b > 0) {
        const int z = n < 48 ? FEET : n < 60 ? ROOT : n < 72 ? BELLY : n < 84 ? HEART : HEAD, st = (((n - gOmni.key.load()) % 12) + 12) % 12;
        int s = 0, best = 99; for (int k = 0; k < 7; k++) { const int d = std::abs(OmniSynth::degree(gOmni.scale.load(), k) % 12 - st); if (d < best) { best = d; s = k; } }
        gOmMidi[n] = true; gOmni.note(200 + n, z, s, n, 0.25f + 0.75f * e.b / 127.0f); return true;
    }
    if (e.type == 0x80) return true;
    if (e.type == 0xE0) { gOmni.bend.store((((e.b << 7) | e.a) - 8192) / 8192.0f * 2.0f); return true; }
    return false;
}
#endif

// ── the octagon ──
static const float kOmB[6] = {0.17f, 0.35f, 0.50f, 0.65f, 0.80f, 0.96f};      // feet inside, head at the rim
static const int kOmZ[5] = {FEET, ROOT, BELLY, HEART, HEAD};
static int omRingOf(int z) { return z == FEET ? 0 : z == ROOT ? 1 : z == BELLY ? 2 : z == HEART ? 3 : 4; }
static ImVec2 omVert(ImVec2 c, float r, int k) { const float a = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4; return ImVec2(c.x + r * std::cos(a), c.y + r * std::sin(a)); }
// a point on ring radius r at a side position (0 = the middle of side 0), following the flat edges
static ImVec2 omOn(ImVec2 c, float r, float side) { const float a = -dsp::kPi / 2 + dsp::kPi / 4 + side * dsp::kPi / 4, d = (side - std::round(side)) * dsp::kPi / 4, q = r * std::cos(dsp::kPi / 8) / std::cos(d); return ImVec2(c.x + q * std::cos(a), c.y + q * std::sin(a)); }
static bool omCellAt(ImVec2 c, float R, ImVec2 m, int* z, int* s, float* deep) {
    const float dx = m.x - c.x, dy = m.y - c.y, u = (std::atan2(dy, dx) + dsp::kPi / 4) / (dsp::kPi / 4), d = (u - std::round(u)) * dsp::kPi / 4, f = std::hypot(dx, dy) * std::cos(d) / (R * std::cos(dsp::kPi / 8));
    for (int r = 0; r < 5; r++) if (f >= kOmB[r] && f < kOmB[r + 1]) { *z = kOmZ[r]; *s = (((int)std::round(u)) % 8 + 8) % 8; *deep = (f - kOmB[r]) / (kOmB[r + 1] - kOmB[r]); return true; }
    return false;
}
struct OmWave { int z, s; float t, v; };
static void omOctagon(ImDrawList* dl, ImVec2 c, float R) {
    ImGuiIO& io = ImGui::GetIO(); const float dt = std::min(0.05f, io.DeltaTime);
    static float lit[NZONES][8] = {{0}}, ang[NZONES], shown[NZONES] = {0}; static uint32_t seen[NZONES][8]; static bool first = true;
    static std::vector<OmWave> waves; static std::vector<std::pair<ImVec2, float>> trail;      // trail: where the finger slid, relative to the middle

    // the finger
    int z = -1, s = 0; float deep = 0.5f; const bool free = !ImGui::IsAnyItemHovered() && (gOmDrag || !ImGui::IsAnyItemActive()) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) && !gShowHealth;
    const bool over = free && omCellAt(c, R, io.MousePos, &z, &s, &deep);
    if (over) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseClicked(0)) gOmDrag = true; }
    if (gOmDrag && !ImGui::IsMouseDown(0)) { gOmDrag = false; gOmni.release(1); gOmZ = gOmS = -1; }
    if (gOmDrag && over && (z != gOmZ || s != gOmS)) { gOmni.release(1); gOmni.press(1, z, s, 0.6f + 0.4f * deep); gOmZ = z; gOmS = s; }
    if (gOmDrag) { const ImVec2 p(io.MousePos.x - c.x, io.MousePos.y - c.y); if (std::hypot(p.x, p.y) < R && (trail.empty() || std::hypot(p.x - trail.back().first.x, p.y - trail.back().first.y) > 3)) trail.push_back({p, 1.0f}); }
    for (auto& t : trail) t.second -= dt * 1.5f;
    while (!trail.empty() && (trail.front().second <= 0 || trail.size() > 200)) trail.erase(trail.begin());

    // what sounded since the last frame sets off a wave from its cell
    for (int q = 0; q < NZONES; q++) for (int k = 0; k < 8; k++) { const uint32_t h = gOmni.hits[q][k].load(); if (!first && h != seen[q][k]) { waves.push_back({q, k, 0, gOmni.hitVel[q][k].load()}); lit[q][k] = 1; } seen[q][k] = h; }
    if (first) for (int q = 0; q < NZONES; q++) ang[q] = 0;
    first = false; while (waves.size() > 20) waves.erase(waves.begin());
    for (auto& w : waves) w.t += dt;
    waves.erase(std::remove_if(waves.begin(), waves.end(), [](const OmWave& w) { return w.t > 1.3f; }), waves.end());

    for (int r = 0; r < 5; r++) {
        const int q = kOmZ[r]; const float r0 = R * kOmB[r], r1 = R * kOmB[r + 1], lvl = gOmni.level[q].load(); const bool chosen = gOmRing < 0 || gOmRing == q;
        for (int k = 0; k < 8; k++) {
            const bool held = gOmDrag && gOmZ == q && gOmS == k, on = held || (!gOmDrag && over && z == q && s == k);
            lit[q][k] = std::max(held ? 0.75f : 0.0f, lit[q][k] * std::exp(-dt / 0.45f));
            const ImVec2 mid = omOn(ImVec2(0, 0), (r0 + r1) / 2 / R, (float)k); float glow = 0;
            for (auto& w : waves) { const int wr = omRingOf(w.z); const ImVec2 o = omOn(ImVec2(0, 0), (kOmB[wr] + kOmB[wr + 1]) / 2, (float)w.s); const float d = (std::hypot(mid.x - o.x, mid.y - o.y) - w.t * 1.5f) / 0.15f, a = 1 - w.t / 1.3f; glow += w.v * a * a * 0.42f * std::exp(-d * d); }
            const ImVec2 raw[4] = {omVert(c, r1, k), omVert(c, r1, k + 1), omVert(c, r0, k + 1), omVert(c, r0, k)}; ImVec2 p[4]; insetConvexPoly(raw, 4, std::max(3.5f, R * 0.0135f), p);
            // the same grey glass as the bed on the other pages, brighter toward the feet; a note is white light inside it
            const float l = lit[q][k] * (0.55f + 0.45f * std::min(1.0f, lvl)), depth = std::max(2.5f, R * 0.013f), rad = std::max(5.0f, R * 0.030f), light = std::min(0.62f, 0.45f * glow + 0.62f * l);
            const int a = std::min(252, (int)(((held ? 252 : 95 + 14 * (4 - r) + (on ? 40 : 0)) + 90 * std::min(1.0f, glow + l)) * (chosen ? 1.0f : 0.5f)));
            glassSlab(dl, p, 4, rad, a, std::min(1.0f, lvl), held, depth, held ? 1.0f : 0.0f);
            if (light > 0.01f) { ImVec2 f[4]; const float up = -depth * 0.5f + (held ? depth * 0.55f : 0); for (int i = 0; i < 4; i++) f[i] = ImVec2(p[i].x, p[i].y + up); roundedPolyFill(dl, f, 4, rad, W(light), W(std::min(0.9f, light * 1.3f)), 1.2f); }
            if (r == 4 && gFontSmall) {      // the note of each side, at the rim
                const char* t = kKeyNames[(gOmni.key.load() + OmniSynth::degree(gOmni.scale.load(), k)) % 12]; ImGui::PushFont(gFontSmall); const ImVec2 ts = ImGui::CalcTextSize(t), at = omOn(c, (r0 + r1) / 2, (float)k);
                dl->AddText(ImVec2(std::floor(at.x - ts.x / 2), std::floor(at.y - ts.y / 2)), light > 0.34f ? IM_COL32(10, 10, 10, 235) : W(0.62f), t); ImGui::PopFont(); }
        }
    }
    {   // how to play it, until it has been played for a while
        static float hint = 1; if (gOmDrag || gOmni.orbit.load()) hint = std::max(0.0f, hint - dt / 4);
        const char* t = "press and slide  \xC2\xB7  keys 1 to 8 down to Z  \xC2\xB7  space starts the lights";
        if (hint > 0 && gFontSmall) { ImGui::PushFont(gFontSmall); const float tw = ImGui::CalcTextSize(t).x; dl->AddText(ImVec2(std::floor(c.x - tw / 2), std::floor(c.y + R * 0.96f)), W(0.42f * hint), t); ImGui::PopFont(); } }
    // the lights: one a ring, gliding to the side that sounds, and a thread through all of them that turns with the music
    const bool run = gOmni.orbit.load(); ImVec2 pts[6]; float al[6]; int np = 0;
    for (int r = 0; r < 5; r++) {
        const int q = kOmZ[r], a = gOmni.at[q].load(); shown[q] += (((run && a >= 0) ? 1.0f : 0.0f) - shown[q]) * (1 - std::exp(-dt / 0.2f));
        if (a >= 0) { float d = a - ang[q]; d -= 8 * std::round(d / 8); ang[q] += d * (1 - std::exp(-dt / 0.07f)); }
        if (shown[q] > 0.02f) { pts[np] = omOn(c, R * (kOmB[r] + kOmB[r + 1]) / 2, ang[q]); al[np++] = shown[q]; }
    }
    for (int i = 0; i + 1 < np; i++) dl->AddLine(pts[i], pts[i + 1], W(0.30f * std::min(al[i], al[i + 1])), 1.3f);
    for (int i = 0; i < np; i++) { dl->AddCircleFilled(pts[i], R * 0.021f, IM_COL32(0, 0, 0, (int)(150 * al[i]))); for (int g = 3; g > 0; g--) dl->AddCircleFilled(pts[i], R * 0.014f * (1 + g * 0.8f), W(0.09f * al[i])); dl->AddCircleFilled(pts[i], R * 0.014f, W(0.95f * al[i])); }
    for (size_t i = 1; i < trail.size(); i++) dl->AddLine(ImVec2(c.x + trail[i - 1].first.x, c.y + trail[i - 1].first.y), ImVec2(c.x + trail[i].first.x, c.y + trail[i].first.y), W(0.75f * trail[i].second * trail[i].second), 1 + 3 * trail[i].second);

    // the middle: the sound itself, bent into a ring. Press it to start or stop the lights
    static float sc[96] = {0}; const unsigned w = gOmni.scopeW.load(std::memory_order_acquire); const bool alive = gOmni.voices.load() > 0; ImVec2 ring[96]; const float rr = R * 0.105f;
    for (int i = 0; i < 96; i++) { const float seam = std::min(1.0f, std::min(i, 95 - i) / 10.0f), v = alive ? gOmni.scope[(w - 384 + i * 4) % OmniSynth::kScope] * seam : 0; sc[i] += (v - sc[i]) * 0.45f; const float a = 6.2831853f * i / 96 - 1.5707963f, q = rr * (1 + 0.55f * std::max(-1.0f, std::min(1.0f, sc[i] * 2.2f))); ring[i] = ImVec2(c.x + q * std::cos(a), c.y + q * std::sin(a)); }
    const bool mid = free && !gOmDrag && std::hypot(io.MousePos.x - c.x, io.MousePos.y - c.y) < R * 0.145f;
    if (mid) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseClicked(0)) omOrbit(!run); }
    dl->AddPolyline(ring, 96, W(mid ? 1.0f : 0.85f), ImDrawFlags_Closed, 1.8f);
    const float g = R * 0.030f; const ImU32 ic = W(mid ? 1.0f : 0.7f);
    if (run) { dl->AddRectFilled(ImVec2(c.x - g, c.y - g), ImVec2(c.x - g * 0.3f, c.y + g), ic, 1.5f); dl->AddRectFilled(ImVec2(c.x + g * 0.3f, c.y - g), ImVec2(c.x + g, c.y + g), ic, 1.5f); }
    else dl->AddTriangleFilled(ImVec2(c.x - g * 0.7f, c.y - g), ImVec2(c.x - g * 0.7f, c.y + g), ImVec2(c.x + g * 1.05f, c.y), ic);
}

// ── the two cards ──
static bool omSlide(const char* label, const char* val, float* v) { const bool c = artSlide(label, val, v); if (c) omTouch(); return c; }
static void omBody(int part) {
    const float w = ImGui::GetContentRegionAvail().x, gap = 8; char b[48]; ImVec2 p;
    const auto& zn = kArtZone;
    // a grid of pills: n of them, `per` in a row
    auto grid = [&](const char* id, int n, int per, float h, auto name, auto on, auto pick, auto tip) {
        p = ImGui::GetCursorScreenPos(); const float cw = (w - gap * (per - 1)) / per; char i2[24];
        for (int i = 0; i < n; i++) { snprintf(i2, sizeof i2, "##%s%d", id, i); if (artPill(i2, name(i), ImVec2(std::round(p.x + (i % per) * (cw + gap)), p.y + (i / per) * (h + gap)), ImVec2(std::round(p.x + (i % per) * (cw + gap) + cw) - std::round(p.x + (i % per) * (cw + gap)), h), on(i))) { pick(i); omTouch(); } if (ImGui::IsItemHovered()) if (const char* t = tip(i)) ImGui::SetTooltip("%s", t); }
        ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, ((n + per - 1) / per) * (h + gap) - gap));
    };
    auto none = [](int) -> const char* { return nullptr; };
    if (part == 1) {
        artHead("Sound", gOmRing < 0 ? "every ring" : zn[gOmRing]);
        grid("omr", 6, 6, 30, [&](int i) { return i ? zn[kOmRow[i - 1]] : "All"; }, [&](int i) { return i ? gOmRing == kOmRow[i - 1] : gOmRing < 0; }, [&](int i) { gOmRing = i ? kOmRow[i - 1] : -1; }, none);
        ImGui::Dummy(ImVec2(0, 6));
        grid("oms", OmniSynth::NP, 3, 48, [&](int i) { return OmniSynth::sound(i).name; },
             [&](int i) { if (gOmRing >= 0) return gOmni.patch[gOmRing].load() == i; for (auto& q : gOmni.patch) if (q.load() != i) return false; return true; },
             [&](int i) { for (int z = 0; z < NZONES; z++) if (gOmRing < 0 || z == gOmRing) gOmni.patch[z].store(i); }, [&](int i) { return OmniSynth::sound(i).from; });
        // which rings wear which sound: five places on the tile, head to feet, lit where it plays
        { const float cw = (w - gap * 2) / 3; ImDrawList* dl = ImGui::GetWindowDrawList(); for (int i = 0; i < OmniSynth::NP; i++) for (int r = 0; r < 5; r++) { const bool has = gOmni.patch[kOmRow[r]].load() == i; dl->AddCircleFilled(ImVec2(p.x + (i % 3) * (cw + gap) + cw / 2 + 9 * (r - 2), p.y + (i / 3) * (48 + gap) + 39), has ? 2.4f : 1.5f, has ? artBlue() : W(0.14f)); } }
        ImGui::Dummy(ImVec2(0, 14));
        const int s = gOmni.patch[gOmRing < 0 ? BELLY : gOmRing].load(); const OmniSynth::Sound& sd = OmniSynth::sound(s);
        artHead(sd.name, sd.from);
        float v = gOmni.knob[s].load(); snprintf(b, sizeof b, "%.0f", v * 100); if (omSlide(sd.knob, b, &v)) gOmni.knob[s].store(v);
        const float a = gOmni.atk[s].load(); v = std::log(a / 0.002f) / std::log(1500.0f); snprintf(b, sizeof b, a < 1 ? "%.0f ms" : "%.1f s", a < 1 ? a * 1000 : a); if (omSlide("Fade in", b, &v)) gOmni.atk[s].store(0.002f * std::pow(1500.0f, v));
        const float r = gOmni.rel[s].load(); v = std::log(r / 0.05f) / std::log(120.0f); snprintf(b, sizeof b, r < 1 ? "%.0f ms" : "%.1f s", r < 1 ? r * 1000 : r); if (omSlide("Fade out", b, &v)) gOmni.rel[s].store(0.05f * std::pow(120.0f, v));
        ImGui::Dummy(ImVec2(0, 12));
        artHead("All of it");
        v = gOmni.bright.load(); snprintf(b, sizeof b, "%.0f", v * 100); if (omSlide("Bright", b, &v)) gOmni.bright.store(v);
        v = gOmni.space.load(); snprintf(b, sizeof b, "%.0f", v * 100); if (omSlide("Space", b, &v)) gOmni.space.store(v);
    } else {
        const bool run = gOmni.orbit.load();
        artHead("Lights", OmniSynth::path(gOmni.way.load()).hint);
        grid("omw", OmniSynth::NPATH, 3, 34, [&](int i) { return OmniSynth::path(i).name; }, [&](int i) { return gOmni.way.load() == i; }, [&](int i) { gOmni.way.store(i); if (!run) omOrbit(true); }, [&](int i) { return OmniSynth::path(i).hint; });
        ImGui::Dummy(ImVec2(0, 8));
        for (int k = 0; k < 5; k++) {      // each ring's own pace: five dots, still to rapid
            const int z = kOmRow[k], sp = gOmni.speed[z].load(); static const char* word[5] = {"still", "slow", "steady", "quick", "rapid"}; ImDrawList* dl = ImGui::GetWindowDrawList();
            p = ImGui::GetCursorScreenPos(); if (gFontSmall) ImGui::PushFont(gFontSmall); dl->AddText(ImVec2(p.x, p.y + 6), W(sp ? 0.8f : 0.4f), zn[z]); const float ww = ImGui::CalcTextSize(word[sp]).x; dl->AddText(ImVec2(p.x + w - ww, p.y + 6), W(0.42f), word[sp]); if (gFontSmall) ImGui::PopFont();
            const float x0 = p.x + 62, x1 = p.x + w - 62, st = (x1 - x0) / 4; dl->AddLine(ImVec2(x0, p.y + 14), ImVec2(x1, p.y + 14), W(0.08f), 1.5f); if (sp) dl->AddLine(ImVec2(x0, p.y + 14), ImVec2(x0 + st * sp, p.y + 14), artBlue(0.55f), 2);
            for (int i = 0; i < 5; i++) { char id[24]; snprintf(id, sizeof id, "##omv%d_%d", k, i); ImGui::SetCursorScreenPos(ImVec2(x0 + st * i - st / 2, p.y)); if (ImGui::InvisibleButton(id, ImVec2(st, 28))) { gOmni.speed[z].store(i); omTouch(); } const bool h = ImGui::IsItemHovered(); dl->AddCircleFilled(ImVec2(x0 + st * i, p.y + 14), i == sp ? 6.0f : h ? 5.0f : 3.0f, i == sp ? (i ? artBlue() : W(0.6f)) : W(h ? 0.6f : 0.25f)); }
            ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(w, 28));
        }
        ImGui::Dummy(ImVec2(0, 6));
        float v = (gOmni.bpm.load() - 40) / 120; snprintf(b, sizeof b, "%.0f beats a minute", gOmni.bpm.load()); if (omSlide("Tempo", b, &v)) gOmni.bpm.store(std::round(40 + 120 * v));
        ImGui::Dummy(ImVec2(0, 4));
        artHead("Notes");
        grid("omk", 12, 6, 28, [&](int i) { return kKeyNames[i]; }, [&](int i) { return gOmni.key.load() == i; }, [&](int i) { gOmni.key.store(i); }, none);
        ImGui::Dummy(ImVec2(0, 2));
        grid("omc", OmniSynth::NSCALE, 4, 28, [&](int i) { return OmniSynth::scaleName(i); }, [&](int i) { return gOmni.scale.load() == i; }, [&](int i) { gOmni.scale.store(i); }, none);
        ImGui::Dummy(ImVec2(0, 4));
        artHead("Level");
        v = gOmni.heard.load(); snprintf(b, sizeof b, "%.0f", v * 100); if (omSlide("Heard", b, &v)) gOmni.heard.store(v);
        v = gOmni.felt.load(); snprintf(b, sizeof b, "%.0f", v * 100); if (omSlide("Felt", b, &v)) gOmni.felt.store(v);
    }
}
// once a frame on every page: saves when things have rested, and lets go of what was held when the page is left
static void omTick() {
    static bool was = false; const bool here = gMode == 3 && !gMini;
    if (was && !here) { omKeysUp(); gOmni.release(1); gOmDrag = false; gOmZ = gOmS = -1; gOmni.bend.store(0); } was = here;
    if (gOmDirty > 0 && glfwGetTime() - gOmDirty > 1.0) { gOmDirty = 0; saveOmni(); }
}
