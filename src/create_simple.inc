// AVA OS — Create, the two calm pages (inside drawComposer). 0 choose: what should the music do?
// 1 play: the bed, play, and one line about what comes next. Everything else is page 2, the tools,
// behind one button. Uses drawComposer's own helpers.
gCvSongTest = getenv("AVA_CANVAS_SONG") != nullptr; songWatch(playing || wantPlay);
{ static bool met = false; if (gCvSong && !met && gCreatePage == 0 && gCanvasOn) gCreatePage = 1; met = gCvSong; }      // a song is on: open on it, once ("Change" still goes to the pieces)
static double begunAt = -9; static bool beginNext = false;      // Begin was pressed: the journey starts by itself, one frame later (choosing it may have changed what plays)
if (beginNext) { beginNext = false; if (!playing && !wantPlay && !gCvSong) playToggle(); }
if (gCreatePage < 2) {
    const float cx = std::floor(W_ / 2); const ImVec2 C = sh.C;
    auto mid = [&](float x, float y, ImU32 col, const char* t, float size) { text(ImVec2(x - textW(t, size) / 2, y), col, t, size); };
    auto calm = [](std::string t) { const size_t cm = t.find(','); if (cm != std::string::npos) t.resize(cm); if (!t.empty()) t[0] = (char)std::toupper((unsigned char)t[0]); return t; };
#if defined(__APPLE__) && defined(__arm64__)
    pollMusicCue();
#endif
    if (gCreatePage == 0) {
        // ── choose ──
        static const char* kDoes[6] = {"Real sea, birds, kalimba and glass. No AI.", "A deep pulse that keeps rising.", "Slow, warm waves and long silences.", "Steady low drums that climb to a peak.", "Wide, slow swells that open into light.", "Quiet, then huge. One long build."};
        // one journey fills the screen: its five lines leave together, climb and fall as the music will, and its sound travels along them.
        // The six names stand under it: point at one and the picture becomes that journey; press it and it is chosen; Begin starts it
        static const float kTone[6][2][3] = {{{0.55f, 0.95f, 0.35f}, {0.05f, 0.62f, 0.38f}}, {{1.0f, 0.50f, 0.10f}, {1.0f, 0.10f, 0.16f}}, {{0.70f, 0.95f, 1.0f}, {0.30f, 0.68f, 0.95f}}, {{1.0f, 0.88f, 0.30f}, {0.98f, 0.62f, 0.05f}}, {{1.0f, 0.45f, 0.95f}, {0.48f, 0.20f, 1.0f}}, {{0.96f, 0.97f, 1.0f}, {0.16f, 0.24f, 0.85f}}};
        static const float kWild[6] = {0.75f, 1.25f, 0.55f, 1.05f, 0.80f, 0.95f}, kForm[6][6] = {{0.05f, 0.42f, 0.22f, 0, 0, 0}, {0, 0, 0, 0.12f, 0.20f, 0.62f}, {0.03f, 0.07f, 0, 0, 0, 0}, {0, 0, 0.66f, 0, 0, 0}, {0, 0.05f, 0, 0.14f, 0.60f, 0}, {0, 0.62f, 0, 0.42f, 0, 0}};
        // how each one moves: height of the waves, how many, how fast, size of the shape, how far apart the lines run
        static const float kMove[6][5] = {{1.0f, 0.85f, 0.7f, 0.92f, 1.2f}, {1.5f, 2.6f, 2.8f, 1.0f, 0.8f}, {0.28f, 0.5f, 0.35f, 0.66f, 1.5f}, {1.0f, 1.5f, 1.7f, 0.98f, 0.45f}, {1.7f, 1.0f, 0.9f, 1.0f, 2.2f}, {2.3f, 0.5f, 0.45f, 1.08f, 1.8f}}; static float mv[5] = {1, 1, 1, 1, 1}, ph = 0;
        static int sel = std::min(5, std::max(0, getenv("AVA_START") ? atoi(getenv("AVA_START")) : 0)), hov = -1; static float A[65] = {0}, tone[2][3] = {{0}}, wild = 1, form[6] = {0}; static bool first = true; static SoundCanvas big; static float turn[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        // the selection point: it slides under the names, and between two of them the picture is something of both
        static float want = -1, at = -1; if (want < 0) want = at = (float)sel; at += (want - at) * (1 - std::exp(-std::min(0.05f, io.DeltaTime) * 6)); const int i0 = std::min(4, std::max(0, (int)at)), i1 = i0 + 1; const float mixT = std::min(1.0f, std::max(0.0f, at - i0));
        auto mx = [&](float a, float b) { return a + (b - a) * mixT; }; hov = -1; const int see = std::min(5, std::max(0, (int)std::lround(want))); const MagMood& mm = kMagMoods[kIntent[see]]; const float dt = std::min(0.05f, io.DeltaTime), e = first ? 1.0f : 1 - std::exp(-dt * 3.2f), tt = (float)std::fmod(glfwGetTime(), 6283.0); first = false;
        auto arcOf = [&](int which, float t) { const auto& Q = kMagArc[kMagMoods[kIntent[which]].arc]; int k = 0; while (k + 1 < 5 && Q[k + 1][0] >= 0 && t > Q[k + 1][0]) k++; if (k + 1 >= 5 || Q[k + 1][0] < 0) return Q[k][1]; float u = (t - Q[k][0]) / std::max(0.001f, Q[k + 1][0] - Q[k][0]); u = u * u * (3 - 2 * u); return Q[k][1] + (Q[k + 1][1] - Q[k][1]) * u; };
        for (int n = 0; n <= 64; n++) A[n] += (mx(arcOf(i0, n / 64.0f), arcOf(i1, n / 64.0f)) - A[n]) * e; for (int c = 0; c < 2; c++) for (int q = 0; q < 3; q++) tone[c][q] += (mx(kTone[i0][c][q], kTone[i1][c][q]) - tone[c][q]) * e; wild += (mx(kWild[i0], kWild[i1]) - wild) * e; for (int l = 0; l < 6; l++) form[l] += (mx(kForm[i0][l], kForm[i1][l]) - form[l]) * e; for (int q = 0; q < 5; q++) mv[q] += (mx(kMove[i0][q], kMove[i1][q]) - mv[q]) * e; ph += io.DeltaTime * mv[2];
        const float sTop = top + 74, sBot = bottom - 236, sh2 = sBot - sTop, xa = -20, xb = W_ + 20; auto lift = [&](float t) { const float f = std::min(63.999f, std::max(0.0f, t * 64)); const int n = (int)f; return A[n] + (A[n + 1] - A[n]) * (f - n); };
        const float oy = sTop + sh2 * 0.47f, sz = std::min(sh2 * 0.92f, 330.0f) * mv[3]; auto lineY = [&](int k, float t) { const float dx = (xa + (xb - xa) * t - cx) / (sz * 1.05f), in = std::exp(-dx * dx); const float a = lift(t), base = sBot - sh2 * (0.12f + 0.66f * a), am = sh2 * (0.045f + 0.11f * a) * mv[0], f = (5.0f + 0.9f * k) * mv[1]; const float free = base + am * (0.75f * std::sin(t * f * 1.9f - ph * (0.32f + 0.07f * k) + k * 2.513f) + 0.35f * std::sin(t * f * 0.8f + ph * 0.21f + k * 1.257f)) + (k - 2) * sh2 * 0.022f * mv[4]; return free + (oy + (k - 2) * sz * 0.035f - free) * in; };
        auto col = [&](float m, float al) { return ImGui::ColorConvertFloat4ToU32(ImVec4(tone[0][0] + (tone[1][0] - tone[0][0]) * m, tone[0][1] + (tone[1][1] - tone[0][1]) * m, tone[0][2] + (tone[1][2] - tone[0][2]) * m, al)); };
        dl->PushClipRect(ImVec2(0, top - 10), ImVec2(W_, bottom + 10), true);
        { const int N = 72; for (int n = 0; n < N; n++) { const float t0 = (float)n / N, t1 = (float)(n + 1) / N, a0 = lift(t0), a1 = lift(t1), y0 = sBot - sh2 * (0.12f + 0.66f * a0), y1 = sBot - sh2 * (0.12f + 0.66f * a1); const ImU32 c0 = col(t0, 0.02f + 0.13f * a0), c1 = col(t1, 0.02f + 0.13f * a1), z0 = col(t0, 0); const float x0 = xa + (xb - xa) * t0, x1 = xa + (xb - xa) * t1; const ImVec2 wp = ImGui::GetFontTexUvWhitePixel(); auto quad = [&](ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 cd) { dl->PrimReserve(6, 4); const ImDrawIdx v = (ImDrawIdx)dl->_VtxCurrentIdx; for (int q : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx((ImDrawIdx)(v + q)); dl->PrimWriteVtx(a, wp, ca); dl->PrimWriteVtx(b, wp, cb); dl->PrimWriteVtx(c, wp, cc); dl->PrimWriteVtx(d, wp, cd); }; const float up0 = sh2 * 0.16f * (0.3f + a0), up1 = sh2 * 0.16f * (0.3f + a1); quad(ImVec2(x0, y0), ImVec2(x1, y1), ImVec2(x1, sBot + 40), ImVec2(x0, sBot + 40), c0, c1, z0, z0); quad(ImVec2(x0, y0 - up0), ImVec2(x1, y1 - up1), ImVec2(x1, y1), ImVec2(x0, y0), z0, z0, c1, c0); } }      // the light under the path
        for (int g = 4; g >= 0; g--) for (int k = 0; k < 5; k++) { static ImVec2 pts[131]; for (int n = 0; n <= 130; n++) { const float t = n / 130.0f; pts[n] = ImVec2(xa + (xb - xa) * t, lineY(k, t)); } dl->AddPolyline(pts, 131, col(k / 4.0f, g ? 0.022f + 0.012f * (4 - g) : 0.80f), 0, g ? 2.0f + g * g * 2.6f : 1.6f); }
        for (int n = 0; n < 90; n++) { const float r1 = cvR(n * 1.37), r2 = cvR(n * 7.1 + 3), t = std::fmod(r1 + tt * 0.006f * (0.5f + r2) * (0.5f + wild), 1.0f), y = lineY(n % 5, t) + (r2 - 0.5f) * sh2 * 0.34f * (0.25f + lift(t)); const float tw2 = 0.5f + 0.5f * std::sin(tt * (0.5f + r2) + n); dl->AddCircleFilled(ImVec2(xa + (xb - xa) * t, y), 0.8f + 1.3f * r2, col(r1, 0.10f + 0.45f * tw2 * lift(t)), 10); }
        {   // the sound itself: it stays in the middle and only its form changes
            const float lv = 0.75f, al = 1.0f; const ImVec2 o(cx, oy);
            for (int r = 0; r < 4; r++) { const float u = std::fmod(ph * 0.16f + r * 0.25f, 1.0f); dl->AddCircle(o, sz * (0.34f + 0.26f * u), col(0.5f, 0.22f * al * (1 - u) * std::min(1.0f, u * 6)), 72, 1.5f + 5 * u); } for (int r = 14; r > 0; r--) dl->AddCircleFilled(o, sz * (0.26f + 0.024f * r), col(0.4f, 0.016f * al * (0.6f + lv)), 56);
            std::vector<SoundCanvas::Mark> v(1); SoundCanvas::Mark& m = v[0]; m.shape = SoundCanvas::Form; m.fine = true; m.x = m.y = 130; m.w = m.h = 130; for (int l = 0; l < 6; l++) m.l[l] = form[l] * (1.15f + 0.05f * std::sin(tt * 0.7f + l)); for (int q = 0; q < 3; q++) { m.a[q] = tone[0][q] * 0.2f + tone[1][q] * 0.8f; m.b[q] = 0.12f + 0.88f * tone[0][q]; big.bg[q] = 0.0f; } m.p0 = 1.1f + 0.5f * lv; m.p1 = 0.3f + 0.6f * lv; m.seed = 3.1f; std::memcpy(m.turn, turn, sizeof m.turn);
            if (big.render(v, 260, 260, std::max(1.0f, io.DisplayFramebufferScale.x), tt)) { dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { glBlendFunc(GL_SRC_ALPHA, GL_ONE); }, nullptr); dl->AddImageRounded((ImTextureID)(intptr_t)big.texture(), ImVec2(o.x - sz / 2, o.y - sz / 2), ImVec2(o.x + sz / 2, o.y + sz / 2), ImVec2(0, 1), ImVec2(1, 0), IM_COL32(255, 255, 255, (int)(255 * al)), sz * 0.40f); dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr); }      // light on light: its dark ground adds nothing
        }
        dl->PopClipRect();
        mid(cx, top + 22, K(0.95f), "Where should the sound take you?", 26.0f);
        // how long each one is: its own length until another is picked. Begin chooses it and starts it
        static int mins[6] = {0}; auto lenOf = [&](int i) { return mins[i] ? mins[i] : kMagMoods[kIntent[i]].minutes; };
        auto begin = [&](int i) { magMood(kIntent[i]); if (mins[i]) { setPieceLen(mins[i] * 60.0); savePiece(); } gShapeOpen = -1; gCreatePage = 1; beginNext = true; begunAt = glfwGetTime(); if (getenv("AVA_MOUSE")) fprintf(stderr, "[start] begin %s\n", kMagMoods[kIntent[i]].name); };
        if (!io.WantTextInput && !gShowHealth && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {      // the arrows choose, Return begins
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) sel = std::max(0, sel - 1); if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) sel = std::min(5, sel + 1);
            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) begin(sel); }
        // the names
        const float ch = 0, y0 = bottom - 190, tw = std::min(W_ - 2 * M, 1120.0f), cw = tw / 6, x0 = cx - tw / 2; (void)ch; int over = -1;
        for (int i = 0; i < 6; i++) { const ImVec2 a(x0 + i * cw, y0 - 18); ImGui::SetCursorScreenPos(a); ImGui::PushID(7000 + i); if (ImGui::InvisibleButton("##jn", ImVec2(cw, 44))) { sel = i; want = (float)i; } if (ImGui::IsItemHovered()) { over = i; ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseDoubleClicked(0)) begin(i); } ImGui::PopID();
            static float la[6] = {0}; la[i] += ((i == see ? 1.0f : 0.0f) - la[i]) * std::min(1.0f, dt * 10); mid(a.x + cw / 2, y0 - 8, K(0.55f + 0.42f * la[i]), kMagMoods[kIntent[i]].name, 17.0f); }
        {   // the point: take it anywhere on its line. Let go, and it settles on the nearest journey
            const float ly = y0 + 30, l0 = x0 + cw / 2, l1 = x0 + cw * 5.5f, X = l0 + (l1 - l0) * at / 5; ImGui::SetCursorScreenPos(ImVec2(l0 - 16, ly - 12)); ImGui::InvisibleButton("##jpoint", ImVec2(l1 - l0 + 32, 24)); const bool hp = ImGui::IsItemHovered() || ImGui::IsItemActive(); if (hp) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemActive()) want = std::min(5.0f, std::max(0.0f, (io.MousePos.x - l0) / (l1 - l0) * 5)); else if (ImGui::IsItemDeactivated()) { sel = std::min(5, std::max(0, (int)std::lround(want))); want = (float)sel; } else want = over >= 0 ? (float)over : (float)sel;
            dl->AddLine(ImVec2(l0, ly), ImVec2(l1, ly), K(0.16f), 1.2f); for (int i = 0; i < 6; i++) dl->AddCircleFilled(ImVec2(l0 + (l1 - l0) * i / 5, ly), 2.2f, K(0.38f), 12); for (int g = 4; g > 0; g--) dl->AddCircleFilled(ImVec2(X, ly), 6.0f + g * 3.5f, col(0.4f, 0.07f), 32); dl->AddCircleFilled(ImVec2(X, ly), hp ? 8.0f : 6.5f, kWhite == 0 ? 0 : IM_COL32(255, 255, 255, 255), 28);
        }
        {   // what it is, how long, and who plays
            char l[200]; snprintf(l, sizeof l, "%s", kDoes[see]); mid(cx, y0 + 50, K(0.85f), l, 17.0f); std::string who; for (int k = 0; k < 4; k++) if (mm.lvl[k] > 0) { if (!who.empty()) who += "  \xC2\xB7  "; who += calm(mm.snd[k]); } mid(cx, y0 + 75, K(0.55f), who.c_str(), 13.0f);
            { static const int kLen[5] = {6, 12, 20, 30, 60}; float x = cx - (5 * 64 + 4 * 8) / 2.0f; for (int n : kLen) { char t[12], id[12]; snprintf(t, sizeof t, "%d min", n); snprintf(id, sizeof id, "##jm%d", n); if (artPill(id, t, ImVec2(std::floor(x), y0 + 104), ImVec2(64, 28), lenOf(see) == n)) mins[sel] = n; if (ImGui::IsItemHovered()) ImGui::SetTooltip("how long the journey is"); x += 72; } }
            const ImVec2 b0(cx - 100, y0 + 148), b1(cx + 100, y0 + 192); ImGui::SetCursorScreenPos(b0); if (ImGui::InvisibleButton("##begin", ImVec2(200, 44))) begin(sel); const bool hb = ImGui::IsItemHovered(); if (hb) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(b0, b1, K(hb ? 1.0f : 0.94f), 22); mid(cx, y0 + 162, kWhite, "Begin", 17.0f);
        }
        const char* kp = playing ? "Back to what is playing" : "Keep the piece I have"; const float kw = textW(kp, 14.0f), ky = bottom + 20;
        ImGui::SetCursorScreenPos(ImVec2(cx - kw / 2 - 14, ky - 9)); if (ImGui::InvisibleButton("##chkeep", ImVec2(kw + 28, 32))) gCreatePage = 1;
        mid(cx, ky, K(ImGui::IsItemHovered() ? 1.0f : 0.6f), kp, 14.0f);
    } else if (gCanvasOn) {
#include "create_canvas.inc"
    } else {
        // ── play ──
        drawOctagon(dl, C, sh.R);
        const bool hears = gMicOn && gJam.sup.micLive.load() && playing;
        // left: one card. What is on, play, the journey, and who is in it
        {
            int n = 0; for (int k = 0; k < NI; k++) n += used(k) && !gMagenta.slots[k].leaving && gMagenta.slots[k].target > 0.01f;
            const float x0 = M + 28, iw = LW - 56, ch = 22 + 40 + 16 + 48 + 28 + 84 + 26 + n * 30.0f + (n ? 22 : 0); float y = top + 22;
            card(ImVec2(M, top), ImVec2(M + LW, top + ch));
            const std::string nm = gMood >= 0 && gMood < kMagMoodN ? up(kMagMoods[gMood].name) : std::string("YOUR PIECE");
            spaced(ImVec2(x0, y + 12), K(0.95f), nm.c_str(), 15.0f, 3.4f);
            {   // another purpose
                const float w = 96; const ImVec2 q(x0 + iw - w, y);
                ImGui::SetCursorScreenPos(q); if (ImGui::InvisibleButton("##plchg", ImVec2(w, 40))) gCreatePage = 0;
                const bool hv = ImGui::IsItemHovered(); dl->AddRectFilled(q, ImVec2(q.x + w, q.y + 40), IM_COL32(255, 255, 255, hv ? 30 : 16), 20); dl->AddRect(q, ImVec2(q.x + w, q.y + 40), kLine, 20);
                spacedC(ImVec2(q.x + w / 2, q.y + 20), K(0.95f), "CHANGE", 12.0f, 1.6f);
                if (hv) ImGui::SetTooltip(playing ? "choose what the music should do: it crosses over, it does not stop" : "choose what the music should do");
            }
            y += 56;
            {   // PLAY
                std::string why; const bool inst = st != MagentaSrc::Off || gMagenta.installed(&why), wait = wantPlay && !playing;
                ImGui::SetCursorScreenPos(ImVec2(x0, y)); if (ImGui::InvisibleButton("##plgo", ImVec2(iw, 48)) && inst) playToggle();
                const bool hv = ImGui::IsItemHovered() && inst;
                dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + iw, y + 48), K(!inst ? 0.25f : hv ? 0.88f : 1.0f), 24);
                const char* t = !inst ? "NOT INSTALLED" : st == MagentaSrc::Failed ? "TRY AGAIN" : wait ? "LOADING" : playing ? "PAUSE" : "PLAY"; const float tw = spacedW(t, 16.0f, 3.0f), gx = x0 + iw / 2 - (tw + 30) / 2, yc = y + 24;
                if (wait) { const float q = (float)glfwGetTime() * 4; dl->PathArcTo(ImVec2(gx + 8, yc), 7, q, q + 4.2f, 24); dl->PathStroke(kWhite, 0, 2.0f); }
                else if (playing) { dl->AddRectFilled(ImVec2(gx + 2, yc - 8), ImVec2(gx + 6, yc + 8), kWhite, 1); dl->AddRectFilled(ImVec2(gx + 10, yc - 8), ImVec2(gx + 14, yc + 8), kWhite, 1); }
                else dl->AddTriangleFilled(ImVec2(gx, yc - 9), ImVec2(gx, yc + 9), ImVec2(gx + 15, yc), kWhite);
                spaced(ImVec2(gx + 30, yc - 8), kWhite, t, 16.0f, 3.0f);
                y += 48 + 28;
            }
            {   // the journey, and where it is
                const float h = 84, now = clamp01((float)(gPieceT / len)); ImVec2 pv; const int N = 90;
                for (int k = 0; k <= N; k++) { const float t = (float)k / N; const ImVec2 q(x0 + iw * t, y + h * (1 - 0.94f * curveHeard(t))); if (k) { dl->AddQuadFilled(pv, q, ImVec2(q.x, y + h), ImVec2(pv.x, y + h), P(t <= now ? 60 : 26)); dl->AddLine(pv, q, P(t <= now ? 255 : 140), 2.0f); } pv = q; }
                if (now > 0.001f) dl->AddLine(ImVec2(x0 + iw * now, y), ImVec2(x0 + iw * now, y + h), K(0.8f), 1.5f);
                y += h + 26;
            }
            for (int k = 0; k < NI; k++) if (used(k) && !gMagenta.slots[k].leaving && gMagenta.slots[k].target > 0.01f) {      // lit while it leads, dim while it rests
                const bool seat = bandLive && gBand.p[k].here, leads = seat && !gBand.personLeads() && gBand.leader() == k, rests = seat && gBand.p[k].part == AgentBand::Rest;
                dl->AddRectFilled(ImVec2(x0, y + 2), ImVec2(x0 + 3, y + 14), layerCol(k, rests ? 90 : 255), 1.5f);
                dl->PushClipRect(ImVec2(x0, y - 4), ImVec2(x0 + iw, y + 22), true);
                text(ImVec2(x0 + 14, y), K(rests ? 0.4f : leads ? 1.0f : 0.72f), calmName(k).c_str(), 14.0f);
                dl->PopClipRect(); if (leads) text(ImVec2(x0 + iw - textW("leads", 14.0f), y), layerCol(k, 255), "leads", 14.0f);
                y += 30;
            }
        }
        // right: one control, how much AVA leads
        {
            const float x = W_ - M - RW, rx = x + 28, rw = RW - 56; float y = top + 34;
            card(ImVec2(x, top), ImVec2(x + RW, top + 156));
            { const ImVec2 q(x, top + 170); ImGui::SetCursorScreenPos(q); if (ImGui::InvisibleButton("##tocv", ImVec2(RW, 44))) { gCanvasOn = true; canvasSave(); } const bool h = ImGui::IsItemHovered(); dl->AddRectFilled(q, ImVec2(q.x + RW, q.y + 44), IM_COL32(255, 255, 255, h ? 30 : 16), 22); spacedC(ImVec2(q.x + RW / 2, q.y + 22), K(0.95f), "SHOW THE CANVAS", 12.0f, 1.6f); }
            JamSupport& u = gJam.sup; float v = u.amount.load(); const float yo = hears ? u.you.load() : 0.0f;
            spaced(ImVec2(rx, y), K(0.95f), "AVA", 15.0f, 3.4f);
            { const char* t = !gMicOn ? "mic off" : !hears ? "listens once it plays" : yo > 0.5f ? "steps back for you" : "listening for you"; text(ImVec2(rx + rw - textW(t, 13.0f), y + 1), yo > 0.5f ? P(255) : K(0.5f), t, 13.0f); }
            y += 50; if (slider("##plsup", ImVec2(rx + 8, y), rw - 16, &v)) u.amount.store(v);
            if (ImGui::IsItemDeactivated()) saveLive();
            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("left: the AI leads. right: it supports whoever plays into the mic.\nThe mic is the round button, bottom right.");
            y += 20; text(ImVec2(rx, y), K(v < 0.34f ? 0.95f : 0.45f), "leads", 13.0f); text(ImVec2(rx + rw - textW("supports", 13.0f), y), K(v > 0.66f ? 0.95f : 0.45f), "supports", 13.0f);
        }
        {   // under the bed: the one thing that comes next
            const auto& ev = upcoming();
            size_t e = 0; while (e + 1 < ev.size() && ev[e].lead && bandLive && ev[e].k == gBand.leader()) e++;      // it leads already: that is not news
            if (!ev.empty()) { const int s = (int)std::max(0.0, (ev[e].t - gPieceT / len) * len); char l[160]; snprintf(l, sizeof l, "Next: %s in %d:%02d", ev[e].what, s / 60, s % 60); mid(cx, std::min(bottom + 4, C.y + sh.R * 0.94f + 8), K(0.6f), l, 14.0f); }
        }
    }
}
// the one button to everything else, always in the same place
if (gCreatePage > 0) {
    // one switch, always in the same place: the canvas or the tools
    static float at = gCreatePage == 2 ? 1.0f : 0.0f; at += ((gCreatePage == 2 ? 1.0f : 0.0f) - at) * std::min(1.0f, io.DeltaTime * 14); const float w = 92, h = 36; const ImVec2 p(W_ - M - 2 * w, 66);
    dl->AddRect(p, ImVec2(p.x + 2 * w, p.y + h), IM_COL32(62, 62, 68, 255), 10); artChoice(dl, ImVec2(p.x + w * at, p.y), ImVec2(p.x + w * (at + 1), p.y + h), true, false, 10);
    for (int i = 0; i < 2; i++) { const char* t = i ? "Tools" : "Canvas"; ImGui::PushID(i); ImGui::SetCursorScreenPos(ImVec2(p.x + w * i, p.y)); if (ImGui::InvisibleButton("##cpage", ImVec2(w, h)) && gCreatePage != i + 1) { gCreatePage = i + 1; gShapeOpen = -1; } const bool hv = ImGui::IsItemHovered(), on = gCreatePage == i + 1; if (hv) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::PopID(); text(ImVec2(p.x + w * (i + 0.5f) - textW(t, 14.5f) / 2, p.y + h / 2 - 8), artInk(on, hv), t, 14.5f); }
}
