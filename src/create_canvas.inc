        // AVA OS — Create > play, the canvas (inside create_simple.inc): the bed small at the top left, what steers the
        // music under it, and the composition as large as the window allows. No names on the picture: rest the pointer on it.
        const float lw = std::floor(LW), rx = W_ - M - lw;      // what steers it stands on the right
        const float colW = std::floor(std::min((rx - 16 - M) * 0.33f, (bottom - top - 126) * 0.80f));      // the bed's column, on the left
        static int openK = -1, gChanAdd = -1;      // gChanAdd: the instrument chosen next goes here
        {   // what steers the music
            const float y0 = top, x0 = rx + 26, iw = lw - 52; card(ImVec2(rx, y0), ImVec2(rx + lw, bottom)); float y = y0 + 24;
            openK = -1; std::string why; const bool inst = st != MagentaSrc::Off || gMagenta.installed(&why), wait = wantPlay && !playing;
            if (gCvSong && !playing && !wait) {      // a song is on the canvas and the button below is the song's: the piece is started here
            ImGui::SetCursorScreenPos(ImVec2(x0, y)); if (ImGui::InvisibleButton("##cvgo", ImVec2(iw, 46)) && inst) playToggle();
            const bool hv = ImGui::IsItemHovered() && inst; dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + iw, y + 46), K(!inst ? 0.25f : hv ? 0.88f : 1.0f), 23);
            spacedC(ImVec2(x0 + iw / 2, y + 23), kWhite, !inst ? "NOT INSTALLED" : st == MagentaSrc::Failed ? "TRY AGAIN" : wait ? "LOADING" : "PLAY ALONG", 14.0f, 2.5f); y += 46 + 14; }
            {   // what it is for
                const std::string nm = gMood >= 0 && gMood < kMagMoodN ? std::string(kMagMoods[gMood].name) : std::string("Your piece"); text(ImVec2(x0, y + 4), K(0.95f), nm.c_str(), 17.0f);
const float w = textW("Change", 13.0f) + 28; const ImVec2 q0(x0 + iw - w, y - 3), q1(x0 + iw, y + 27); ImGui::SetCursorScreenPos(q0); if (ImGui::InvisibleButton("##cvchg", ImVec2(w, 30))) gCreatePage = 0; const bool hv = ImGui::IsItemHovered(); if (hv) ImGui::SetTooltip("choose another journey"); artChoice(dl, q0, q1, false, hv, 10); text(ImVec2(q0.x + 14, q0.y + 8), artInk(false, hv), "Change", 13.0f); y += 48;
            }
            auto orb = [&](int i, ImVec2 p, float z) { const float u = (i % 9) / 9.0f, v = 1 - (i / 9) / 3.0f; dl->AddImage((ImTextureID)(intptr_t)gOrbs.texture(), p, ImVec2(p.x + z, p.y + z), ImVec2(u, v), ImVec2(u + 1 / 9.0f, v - 1 / 3.0f)); };
            if (!gMagenta.nature.on.load()) {      // the song Spotify is playing can lean the AI towards itself
                float v = gMagenta.infl; text(ImVec2(x0, y + 4), K(v > 0.01f ? 0.95f : 0.5f), "Spotify influence", 13.0f); char pc[12]; snprintf(pc, sizeof pc, v > 0.01f ? "%.0f%%" : "off", v * 100); text(ImVec2(x0 + iw - textW(pc, 13.0f), y + 4), K(0.6f), pc, 13.0f); static float sv; sv = v; if (slider("##cvsp", ImVec2(x0 + 8, y + 30), iw - 16, &sv)) gMagenta.infl = sv < 0.03f ? 0 : sv; if (ImGui::IsItemDeactivated()) gMagenta.save(); y += 66; }
            // the instruments: what they are, and how much of each. The rest of what steers the AI is in the tools
            const int n = 5; static int dragK = -1; static bool moved = false; const float listY = y;      // one line a channel, head to feet, as on the canvas. Drag an instrument to another line and the two change places
            const float step = std::min(74.0f, (bottom - 18 - y) / std::max(1, n));
            const int over = std::min(4, std::max(0, (int)std::floor((io.MousePos.y - listY + 8) / step)));
            for (int zz = 0; zz < NI; zz++) {
                const int k = chanSlot(zz); const float* zc = zoneTone(zz); const ImU32 zcol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.25f + 0.75f * zc[0], 0.25f + 0.75f * zc[1], 0.25f + 0.75f * zc[2], 1));
                if (dragK >= 0 && moved && over == zz) dl->AddRectFilled(ImVec2(x0 - 14, y - 9), ImVec2(x0 + iw + 10, y + step - 12), K(0.08f), 12);
                text(ImVec2(x0 + 32, y + 4), K(0.62f), kArtZone[zz], 14.0f);
                if (!used(k) || gMagenta.slots[k].leaving) { ImGui::PushID(100 + zz); ImGui::SetCursorScreenPos(ImVec2(x0 + 86, y - 5)); if (ImGui::InvisibleButton("##put", ImVec2(iw - 90, 30))) { gChanAdd = k; } text(ImVec2(x0 + 90, y + 4), K(ImGui::IsItemHovered() ? 1.0f : 0.45f), "+ Add instrument", 14.0f); ImGui::PopID(); dl->AddCircle(ImVec2(x0 + 6, y + 11), 6, zcol, 20, 1.3f); y += step; continue; }
                MagentaSrc::Slot& q = gMagenta.slots[k]; ImGui::PushID(k); const float* c = canvasCol(k); const float glowA = 0.55f + 0.45f * gCvLane[k].lvl;
                (void)c; (void)glowA; orb(k, ImVec2(x0 - 12, y - 7), 36); ImGui::SetCursorScreenPos(ImVec2(x0 - 12, y - 7)); if (ImGui::InvisibleButton("##orb", ImVec2(iw - 30, 34)) && !moved) openK = k; if (ImGui::IsItemActivated()) { dragK = k; moved = false; } if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 9)) { moved = true; ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS); } if (ImGui::IsItemHovered() && dragK < 0) ImGui::SetTooltip("press: shape its sound\ndrag: move it to another channel");
                dl->PushClipRect(ImVec2(x0, y), ImVec2(x0 + iw - 26, y + 24), true); text(ImVec2(x0 + 90, y + 4), K(q.target > 0.02f ? 0.92f : 0.45f), calmName(k).c_str(), 14.0f); dl->PopClipRect();
                { const ImVec2 xc(x0 + iw - 8, y + 11); ImGui::SetCursorScreenPos(ImVec2(xc.x - 14, xc.y - 14)); if (ImGui::InvisibleButton("##out", ImVec2(28, 28))) { gMagenta.remove(k); gMagenta.save(); } const float al = ImGui::IsItemHovered() ? 1.0f : 0.35f; dl->AddLine(ImVec2(xc.x - 4, xc.y - 4), ImVec2(xc.x + 4, xc.y + 4), K(al), 1.3f); dl->AddLine(ImVec2(xc.x - 4, xc.y + 4), ImVec2(xc.x + 4, xc.y - 4), K(al), 1.3f); if (ImGui::IsItemHovered()) ImGui::SetTooltip("take it out"); }
                static float amt[MagentaSrc::kSlots]; amt[k] = q.target; if (slider("##amt", ImVec2(x0 + 8, y + std::min(35.0f, step * 0.66f)), iw - 16, &amt[k])) { q.target = std::max(0.0f, amt[k]); q.w += (q.target - q.w) * 0.35f; } if (ImGui::IsItemDeactivated()) gMagenta.save();
                ImGui::PopID(); y += step;
            }
            if (dragK >= 0 && !ImGui::IsMouseDown(0)) { if (moved) chanMove(dragK, over); dragK = -1; } if (dragK < 0) moved = false;
        }
        {   // the journey: the whole piece, and the part of it that the canvas is looking at
            const ImVec2 p(M, bottom - 112), q(rx - 16, bottom); card(p, q); const float x0 = p.x + 24, x1 = q.x - 24, y0 = p.y + 40, y1 = q.y - 14;
            {   // play and pause for what the canvas shows, and other colors
                const SpotifyState& sp = spotifyGet(); bool& held = gSongHeld; static double pressed = -9; const bool wait = wantPlay && !playing; if ((sp.player == 1 && glfwGetTime() - pressed > 2.5) || sp.player == 0 || playing || wait) held = false; const bool song = (gCvSong || held) && !playing && !wait, on = song ? !held && (gCvSongTest || sp.player == 1) : playing || wait, can = song || st != MagentaSrc::Off || gMagenta.installed(nullptr);
                const float yb = H_ - 52; const ImVec2 g(M + 26, yb), r(M + 84, yb);      // the bottom left corner
                ImGui::SetCursorScreenPos(ImVec2(g.x - 26, g.y - 26)); if (ImGui::InvisibleButton("##cvplay", ImVec2(52, 52)) && can) { if (song) { held = on; pressed = glfwGetTime(); spotifyCmd(kSpotifyPlayPause); } else playToggle(); } const bool hp = ImGui::IsItemHovered();
                if (hp) { const char* w2 = !can ? "AVA's music model is not installed" : wait ? "loading" : song ? (on ? "pause Spotify" : "play Spotify") : on ? "pause this piece" : "play this piece"; ImGui::SetTooltip("%s", w2); }
                dl->AddCircleFilled(g, 26, K(!can ? 0.25f : hp ? 0.88f : 1.0f), 48); const ImU32 ic = IM_COL32(8, 8, 8, 255);
                if (wait) { const float w0 = (float)ImGui::GetTime() * 4; dl->PathArcTo(g, 10, w0, w0 + 4.2f, 28); dl->PathStroke(ic, 0, 2.5f); }
                else if (on) { dl->AddRectFilled(ImVec2(g.x - 8, g.y - 9), ImVec2(g.x - 3, g.y + 9), ic, 1.5f); dl->AddRectFilled(ImVec2(g.x + 3, g.y - 9), ImVec2(g.x + 8, g.y + 9), ic, 1.5f); }
                else dl->AddTriangleFilled(ImVec2(g.x - 6, g.y - 10), ImVec2(g.x - 6, g.y + 10), ImVec2(g.x + 11, g.y), ic);
                ImGui::SetCursorScreenPos(ImVec2(r.x - 22, r.y - 22)); if (ImGui::InvisibleButton("##cvpal", ImVec2(44, 44))) { gCvPal = (gCvPal + 1) % canvasPals(); canvasSave(); } const bool hr = ImGui::IsItemHovered(); const ImU32 rc = K(hr ? 1.0f : 0.7f);
                dl->AddCircle(r, 21, K(hr ? 0.30f : 0.14f), 40, 1.2f); dl->PathArcTo(r, 8, -0.9f, 4.2f, 28); dl->PathStroke(rc, 0, 1.7f); const ImVec2 t(r.x + 8 * std::cos(-0.9f), r.y + 8 * std::sin(-0.9f)); dl->AddTriangleFilled(ImVec2(t.x - 5, t.y - 3), ImVec2(t.x + 3, t.y - 5), ImVec2(t.x + 2, t.y + 4), rc); if (hr) ImGui::SetTooltip("new colors");
            }
            auto X = [&](float t) { return x0 + (x1 - x0) * t; }; auto Y = [&](float v) { return y1 - (y1 - y0) * v; };
            if (gCvSong) {
                const float now = clamp01((float)(gSongPos / std::max(1.0f, gSong.dur))); size_t got = 0; for (unsigned char q : gSong.seen) got += q; char l[96]; snprintf(l, sizeof l, "%d:%02d of %d:%02d", (int)gSongPos / 60, (int)gSongPos % 60, (int)gSong.dur / 60, (int)gSong.dur % 60); text(ImVec2(x0, p.y + 14), K(0.85f), l, 13.0f); snprintf(l, sizeof l, "%.0f%% of this song is mapped", std::min(100.0, 100.0 * got / std::max(1.0f, gSong.dur * 10))); text(ImVec2(x1 - textW(l, 13.0f), p.y + 14), K(0.5f), l, 13.0f);
                const int N2 = 240; for (int k = 0; k < NI; k++) { const float* c = canvasCol(k); const float rh = (y1 - y0) / NI, yy = y0 + rh * (k + 0.5f); for (int i = 0; i < N2; i++) { const size_t f0 = (size_t)(gSong.dur * 10 * i / N2), f1 = std::max(f0 + 1, (size_t)(gSong.dur * 10 * (i + 1) / N2)); int sum = 0, n = 0; for (size_t f = f0; f < f1 && f < gSong.seen.size(); f++) if (gSong.seen[f]) { sum += gSong.lv[f * 5 + k]; n++; } const float h = n ? 0.6f + rh * 0.55f * sum / n / 255 : 0.5f; dl->AddRectFilled(ImVec2(X((float)i / N2), yy - h), ImVec2(X((i + 0.7f) / N2), yy + h), n ? ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], (float)i / N2 <= now ? 0.95f : 0.5f)) : K(0.14f)); } }
                dl->AddLine(ImVec2(X(now), y0 - 5), ImVec2(X(now), y1 + 5), K(1), 1.5f);
            } else {
            { float x = x0; for (int mn : {6, 12, 20, 30, 60}) { char l[16]; snprintf(l, sizeof l, "%d min", mn); const float w = textW(l, 13.0f) + 22; ImGui::PushID(mn); ImGui::SetCursorScreenPos(ImVec2(x, p.y + 9)); if (ImGui::InvisibleButton("##jl", ImVec2(w, 24))) { setPieceLen(mn * 60.0); savePiece(); } const bool on = std::fabs(len - mn * 60.0) < 1; const bool lh = ImGui::IsItemHovered(); artChoice(dl, ImVec2(x, p.y + 9), ImVec2(x + w, p.y + 33), on, lh, 10); text(ImVec2(x + 11, p.y + 14), artInk(on, lh), l, 13.0f); ImGui::PopID(); x += w + 6; } }
            const float now = clamp01((float)(gPieceT / len)); const ImU32 bl = artBlue(); ImVec2 pv; for (int i = 0; i <= 160; i++) { const float t = i / 160.0f; const ImVec2 g(X(t), Y(curveHeard(t))); if (i) { dl->AddQuadFilled(pv, g, ImVec2(g.x, y1), ImVec2(pv.x, y1), t <= now ? artBlue(0.28f) : artBlue(0.09f)); dl->AddLine(pv, g, t <= now ? bl : artBlue(0.5f), 2.0f); } pv = g; }
            const float wl = std::max(X(0), X(now - (float)(15 / len)) - 3), wr = std::min(X(1), X(now + (float)(22 / len)) + 3); dl->AddRect(ImVec2(wl, y0 - 3), ImVec2(wr, y1 + 3), K(0.55f), 5); dl->AddCircleFilled(ImVec2(X(now), Y(curveHeard(now))), 5, K(1), 24);
            static int grab = -2; int near = -1; for (int i = 0; i < (int)gCurve.size(); i++) { const ImVec2 g(X(gCurve[i].x), Y(gCurve[i].y)); if (std::hypot(io.MousePos.x - g.x, io.MousePos.y - g.y) < 13) near = i; dl->AddCircleFilled(g, near == i || grab == i ? 6.0f : 4.0f, bl, 20); }
            ImGui::SetCursorScreenPos(ImVec2(x0 - 8, y0 - 6)); ImGui::InvisibleButton("##jour", ImVec2(x1 - x0 + 16, y1 - y0 + 14)); const float mt = clamp01((io.MousePos.x - x0) / (x1 - x0)), mv = clamp01((y1 - io.MousePos.y) / (y1 - y0));
            if (ImGui::IsItemActivated()) grab = glfwGetTime() - begunAt < 0.8 ? -3 : near;      /* the second half of a double click on Begin, which stood here, is not a jump */
             if (ImGui::IsItemActive()) { if (grab >= 0 && grab < (int)gCurve.size()) { gCurve[grab].y = mv; if (grab > 0 && grab + 1 < (int)gCurve.size()) gCurve[grab].x = std::min(gCurve[grab + 1].x - 0.01f, std::max(gCurve[grab - 1].x + 0.01f, mt)); } else if (grab == -1) pieceSeek(mt * len); } if (ImGui::IsItemDeactivated()) { grab = -2; savePiece(); }
            if (ImGui::IsItemHovered() && near >= 0) ImGui::SetTooltip("drag: higher is stronger");
            }
        }
        // the canvas
        const float jh = 112; const ImVec2 a(M + colW, top), b(rx - 16, bottom - jh - 14); const float cw = b.x - a.x, ch2 = b.y - a.y, sc = std::min(gMagenta.nature.on.load() || !playing ? 1.6f : 1.2f, std::max(1.0f, io.DisplayFramebufferScale.x));
        static bool demo = getenv("AVA_CANVAS_DEMO") != nullptr; static bool ran = false;
        if (demo && !ran) { ran = true; for (int i = 0; i < 60 * 40; i++) canvasStep(1 / 60.0f, true, true); }
        canvasLive(playing || wantPlay); canvasStep(std::min(io.DeltaTime, 0.1f), playing && !gCvBody, demo);
        gCanvas.makeSwatches(2.0f);
        // thirty pictures a second are enough for paper, and leave the graphics chip to the music model
        static double drawn = -1; static bool okC = false; static ImVec2 was2; if (glfwGetTime() - drawn > (gMagenta.nature.on.load() || !playing ? 1 / 62.0 : gMagenta.ahead < 0.5f ? 1 / 9.0 : gMagenta.ahead < 0.72f ? 1 / 18.0 : 1 / 31.0)      /* the music first: draw less while the AI is behind */ || was2.x != cw || was2.y != ch2) { drawn = glfwGetTime(); was2 = ImVec2(cw, ch2); static double orbT = -1; if (glfwGetTime() - orbT > (gMagenta.nature.on.load() || !playing ? 1 / 15.0 : 1 / 6.0)) { orbT = glfwGetTime(); canvasOrbs(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ? 5 + NatureSrc::kVoices : 5); } okC = gCanvas.render(canvasMarks(cw, ch2, playing), cw, ch2, sc, (float)std::fmod(gCvT, 3000.0)); }
        const float bedW = a.x - M; const ImU32 paper = ImGui::ColorConvertFloat4ToU32(ImVec4(gCanvas.bg[0], gCanvas.bg[1], gCanvas.bg[2], 1));      // one sheet: the bed on its left, the music in the middle
        dl->AddRectFilled(ImVec2(M, a.y), b, paper, 22);
        if (okC) dl->AddImageRounded((ImTextureID)(intptr_t)gCanvas.texture(), a, b, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 22, ImDrawFlags_RoundCornersRight);
        if (okC) { dl->PushClipRect(ImVec2(a.x, a.y + 2), ImVec2(b.x - 2, b.y - 40), true); for (const auto& d : gCvDots) { const ImVec2 q(a.x + d.x, a.y + d.y); if (d.r > 2.2f) dl->AddCircleFilled(q, d.r * 2.1f, (d.c & 0x00FFFFFF) | ((((d.c >> 24) * 22) / 100) << 24), 16); dl->AddCircleFilled(q, d.r, d.c, d.r > 2.2f ? 16 : 8); } dl->PopClipRect(); }
        else { dl->AddRectFilled(a, b, IM_COL32(8, 8, 10, 255), 22); mid((a.x + b.x) / 2, (a.y + b.y) / 2, K(0.6f), "The canvas could not start on this graphics card.", 14.0f); }
        if (static const bool timing = getenv("AVA_CANVAS_TIME") != nullptr; timing) { gCanvas.finish(); static double sum = 0; static int n = 0; const double t0 = glfwGetTime(); gCanvas.render(canvasMarks(cw, ch2, playing), cw, ch2, sc, 1); gCanvas.finish(); sum += glfwGetTime() - t0; if (++n % 20 == 0) fprintf(stderr, "[canvas] %.2f ms a frame\n", 1000 * sum / n); }
        dl->AddRect(ImVec2(M, a.y), b, K(0.10f), 22);
        const bool ink = gCanvas.light(); auto Q = [&](float al) { return ink ? IM_COL32(10, 10, 14, (int)(al * 255)) : IM_COL32(255, 255, 255, (int)(al * 255)); };
        {   // the bed itself, standing where the lines arrive: what is played runs into it
            const ImVec2 o(M + bedW / 2 - 12, a.y + ch2 / 2 + 8); const float r = std::min(bedW / 2 - 32, ch2 * 0.36f);
            gCanvas.oct[0] = canvasPenX(cw, ch2); gCanvas.oct[1] = o.y - a.y; gCanvas.oct[2] = r * 0.98f; 
            auto outline = [&](ImVec2 c, float lit) { ImVec2 v[8]; for (int n = 0; n < 8; n++) { const float an = 3.14159265f * (n / 4.0f + 0.125f), R8 = r / 0.88f * 0.935f; v[n] = ImVec2(c.x + std::cos(an) * R8, c.y + std::sin(an) * R8); } for (int g = 3; g >= 0; g--) { roundedPolyPath(dl, v, 8, 9.0f); const float al = lit * (g ? 0.05f : 1.0f); dl->PathStroke(gCanvas.light() ? IM_COL32(10, 10, 14, (int)(255 * al)) : K(al), ImDrawFlags_Closed, g ? 1.4f + g * 2.6f : 1.4f); } };
            {      // the tuner, small: five orbs on a ruler, each tied to the bed. The same tuning as the Tune page
                static int drag = -1; static bool sounds = false; static float hz0 = 0, mx0 = 0; static bool fine = false; const float tw = std::min(r * 1.9f, bedW - 56), tx = o.x - tw / 2, ry = o.y + r + 34, oy = ry + 40, ln8 = std::log(8.0f), now = (float)glfwGetTime();
                auto X8 = [&](float hz) { return tx + tw * std::log(std::min(80.0f, std::max(10.0f, hz)) / 10) / ln8; };
                ImGui::SetCursorScreenPos(ImVec2(tx - 14, oy - 16)); ImGui::InvisibleButton("##cvtune", ImVec2(tw + 28, 32)); const bool in = ImGui::IsItemHovered(), took = ImGui::IsItemActivated(); int hot = drag; if (hot < 0 && in) { float best = 17; for (int i = 0; i < 5; i++) { const float d = std::fabs(io.MousePos.x - X8(gTuneHz[kTuneOrder[i]])); if (d < best) { best = d; hot = i; } } }
                if (hot >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (took && hot >= 0) { drag = hot; const int z = kTuneOrder[drag]; hz0 = gTuneHz[z]; mx0 = io.MousePos.x; fine = io.KeyShift; if (!gTuneDrone[z]) { sounds = true; armZoneVoice(z, PAD_PURE); gEngine.params.padHz[z].store(gTuneHz[z]); gEngine.params.padVel[z].store(0.9f); gEngine.params.padGate[z].store(1); } }      // you feel it while you hold it
                if (drag >= 0) { const int z = kTuneOrder[drag]; if (io.MouseDown[0]) { if (fine != io.KeyShift) { fine = io.KeyShift; hz0 = gTuneHz[z]; mx0 = io.MousePos.x; } if (std::fabs(io.MousePos.x - mx0) > 0.5f) setZoneHz(z, std::min(80.0f, std::max(10.0f, hz0 * std::exp(ln8 * (io.MousePos.x - mx0) / tw * (fine ? 0.08f : 1.0f))))); if (sounds) gEngine.params.padHz[z].store(gTuneHz[z]); /* what you feel follows the hand */ if (static const bool tell = getenv("AVA_MOUSE") != nullptr; tell) { static float said = 0; if (std::fabs(said - gTuneHz[z]) > 2) { said = gTuneHz[z]; fprintf(stderr, "\n[tuner] %d at %.1f Hz, held tone %.1f Hz, music on it %.1f Hz\n", drag + 1, said, gEngine.params.padHz[z].load(), gChanFeel.tune[z].load()); } } } else { if (sounds && !zoneHeldElsewhere(z)) gEngine.params.padGate[z].store(0); sounds = false; drag = -1; gTunerDirtyT = now; } }
                dl->AddLine(ImVec2(tx, ry), ImVec2(tx + tw, ry), K(0.22f), 1); for (int hz : {10, 15, 20, 30, 40, 50, 60, 80}) { const bool big = hz == 10 || hz == 20 || hz == 40 || hz == 80; dl->AddLine(ImVec2(X8((float)hz), ry), ImVec2(X8((float)hz), ry + (big ? 7 : 4)), K(big ? 0.40f : 0.22f), 1); if (big) { char l[8]; snprintf(l, sizeof l, "%d", hz); text(ImVec2(X8((float)hz) - textW(l, 11.0f) / 2, ry + 8), K(0.38f), l, 11.0f); } }
                for (int i = 0; i < 5; i++) { const int z = kTuneOrder[i]; const float x = X8(gTuneHz[z]), lv = gEngine.meter[2 + z].load(), y0 = o.y + r * 0.50f; const ImVec2 p0(o.x + (x - o.x) * 0.22f, y0), p1(x, oy - 11); dl->AddBezierCubic(p0, ImVec2(p0.x, p0.y + (p1.y - p0.y) * 0.5f), ImVec2(p1.x, p1.y - (p1.y - p0.y) * 0.5f), p1, K(hot == i ? 0.75f : 0.14f + 0.35f * lv), hot == i ? 1.5f : 1.0f); }
                for (int n = 0; n < 6; n++) { const int i = n < 5 ? n : hot; if (i < 0 || (n < 5 && n == hot)) continue; const int z = kTuneOrder[i]; const float x = X8(gTuneHz[z]), lv = std::min(1.0f, gEngine.meter[2 + z].load()), v = std::min(1.0f, 0.34f + 0.5f * lv + (hot == i ? 0.45f : 0)); if (lv > 0.04f) dl->AddCircleFilled(ImVec2(x, oy), 13 + 6 * lv, K(0.12f * lv), 32); dl->AddCircleFilled(ImVec2(x, oy), 11, IM_COL32(8, 8, 10, 255), 32); dl->AddCircleFilled(ImVec2(x, oy), 11, K(v), 32); char l[24]; snprintf(l, sizeof l, "%d", i + 1); text(ImVec2(x - textW(l, 12.0f) / 2, oy - 7), v > 0.55f ? IM_COL32(8, 8, 8, 255) : K(0.95f), l, 12.0f); }
                if (hot >= 0) { static const char* nm[5] = {"Feet", "Butt", "Belly", "Heart", "Head"}; char l[40]; snprintf(l, sizeof l, "%s  %.1f Hz", nm[hot], gTuneHz[kTuneOrder[hot]]); text(ImVec2(o.x - textW(l, 13.0f) / 2, oy + 18), K(0.9f), l, 13.0f); }
            }
            {      // the same bed again on the line, only its outline: what crosses here is felt there
                static float lv = 0; float all = 0; for (int k = 0; k < 5; k++) all = std::max(all, gCvLane[k].lvl); lv += (all - lv) * std::min(1.0f, io.DeltaTime * 5); const ImVec2 c(a.x + canvasPenX(cw, ch2), o.y);
                outline(c, 0.30f + 0.12f * lv);
            }
            float mixc[3], lvl = 0; const float sz = r * 1.30f, tt = (float)std::fmod(glfwGetTime(), 1000.0); const GLuint core = canvasCore(120, std::max(1.0f, io.DisplayFramebufferScale.x), mixc, lvl); auto C = [&](const float* c, float al) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], al)); };
            for (int g = 12; g > 0; g--) dl->AddCircleFilled(o, r * (0.16f + 0.0155f * g), IM_COL32(4, 4, 9, 70), 48);      // the middle goes dark for it
            for (int g = 12; g > 0; g--) dl->AddCircleFilled(o, r * (0.06f + 0.032f * g), C(mixc, 0.008f + 0.020f * lvl), 56);
            for (int z = 0; z < 5; z++) {      // the five channels, over the pads and into one body
                const int k = gCvBody ? z : chanSlot(z); if (k < 0 || k > 4) continue; const float* c0 = canvasCol(k); const float yy = (0.30f * c0[0] + 0.55f * c0[1] + 0.15f * c0[2]) * 0.80f, c[3] = {yy, yy, yy}; const float lv = 0.5f * gCvLane[k].lvl, an = (z - 2) * 0.42f; const float yk = (z - 2) * 0.37f, penW = canvasPenX(cw, ch2); (void)an; const ImVec2 p0(a.x + 0.36f * penW, a.y + gCvChanY[z]), p1(o.x + std::sqrt(1 - yk * yk) * sz * 0.27f, o.y + yk * sz * 0.29f), m0(p0.x - (p0.x - o.x) * 0.66f, p0.y), m1(o.x + r * 0.62f, p1.y);      // each line arrives at its own slice of the body
                auto on = [&](float u) { const float v = 1 - u; return ImVec2(v * v * v * p0.x + 3 * v * v * u * m0.x + 3 * v * u * u * m1.x + u * u * u * p1.x, v * v * v * p0.y + 3 * v * v * u * m0.y + 3 * v * u * u * m1.y + u * u * u * p1.y); };
                static ImVec2 P[61]; for (int n = 0; n <= 60; n++) P[n] = on(n / 60.0f);
                for (int g = 3; g >= 0; g--) { const float al = g ? 0.05f + 0.10f * lv : 0.70f + 0.30f * lv, th = g ? 2.0f + g * (2.2f + 2.5f * lv) : 1.6f; const int v0 = dl->VtxBuffer.Size; dl->AddPolyline(P, 61, C(c, al), 0, th);
                    for (int n = v0; n < dl->VtxBuffer.Size; n++) { ImDrawVert& q = dl->VtxBuffer[n]; float u = ((q.pos.x - a.x) / penW - 0.10f) / 0.24f; u = u < 0 ? 0 : u > 1 ? 1 : u; q.col = (q.col & 0x00FFFFFF) | ((ImU32)((q.col >> 24) * (1 - u * u * (3 - 2 * u))) << 24); } }      // it hands over to the canvas without a seam
            }
            if (core) { dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { glBlendFunc(GL_SRC_ALPHA, GL_ONE); }, nullptr); dl->AddImage((ImTextureID)(intptr_t)core, ImVec2(o.x - sz / 2, o.y - sz / 2), ImVec2(o.x + sz / 2, o.y + sz / 2), ImVec2(0, 1), ImVec2(1, 0)); dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr); }
        }
        {   // the grid: five dashed rows still to come, and time along the bottom, a dot a second
            const float px = a.x + canvasPenX(cw, ch2), bl_ = b.x, st = (bl_ - px) / 22, yb = b.y - 24; 
            const double t0 = std::floor(gCvT); for (int i = -20; i <= 23; i++) { const double t = t0 + i; const float d = (float)(t - gCvT), x = px + d * (d < 0 ? gCvPps : st); if (x < a.x + 18 || x > b.x - 14) continue; const bool four = std::fmod(t + 4000, 4.0) < 0.5; dl->AddCircleFilled(ImVec2(x, yb), four ? 3.6f : 1.6f, Q(d < 0 ? 0.40f : 0.85f), 16); if (four && std::fabs(x - px) > 6) for (float y = a.y + 74; y < yb - 14; y += 9) dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 1, y + 2), Q(0.16f)); }
        }
        auto swatch = [&](int t, ImVec2 p, ImVec2 q, float r) { const float ux = (t % 4) / 4.0f, uy = (t / 4) / 3.0f; const float ar = (q.x - p.x) / (q.y - p.y), cu = std::min(1.0f, ar * 110 / 200), cv = std::min(1.0f, 200 / (110 * ar)); dl = ImGui::GetWindowDrawList(); dl->AddImageRounded((ImTextureID)(intptr_t)gCanvas.swatches(), p, q, ImVec2(ux + (1 - cu) / 8, 1 - (uy + (1 - cv) / 6)), ImVec2(ux + (1 + cu) / 8, 1 - (uy + (1 + cv) / 6)), IM_COL32_WHITE, r); };
        ImDrawList* page = dl; const int maxI = NI; int freeK = -1; for (int z = maxI - 1; z >= 0; z--) if (const int k = chanSlot(z); !used(k)) freeK = k; if (gChanAdd >= 0 && !used(gChanAdd)) freeK = gChanAdd;
        static int pickK = -1; static bool shotAdd = getenv("AVA_CANVAS_ADD") != nullptr, shotGround = getenv("AVA_CANVAS_GROUND") != nullptr;
        {   // top right: the ground, and a new instrument
            const float w = 156, h = 40; const ImVec2 p(b.x - 16 - w, a.y + 16); ImGui::SetCursorScreenPos(p); const bool go = ImGui::InvisibleButton("##cvadd", ImVec2(w, h)); const bool hv = ImGui::IsItemHovered();
            const bool full = freeK < 0; dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Q(full ? 0.30f : hv ? 0.86f : 1.0f), 20); const char* t = "Add instrument"; text(ImVec2(p.x + (w - textW(t, 14.0f)) / 2, p.y + 13), ink ? K(1) : kWhite, t, 14.0f);
            if (hv && full) ImGui::SetTooltip("five instruments are playing: remove one first (the small x on the left)");
            if (go) gChanAdd = -1; static int asked = -1; const bool ask = gChanAdd >= 0 && gChanAdd != asked; asked = gChanAdd; if ((go && !full) || shotAdd || ask) { shotAdd = false; ImGui::OpenPopup("##cvlib"); } else if (gChanAdd >= 0 && !ImGui::IsPopupOpen("##cvlib")) gChanAdd = asked = -1;
            const ImVec2 g(p.x - 32, p.y + 20); ImGui::SetCursorScreenPos(ImVec2(g.x - 20, g.y - 20)); if (ImGui::InvisibleButton("##cvgr", ImVec2(40, 40)) || shotGround) { shotGround = false; ImGui::OpenPopup("##cvground"); }
            dl->AddCircleFilled(g, 13, ImGui::ColorConvertFloat4ToU32(ImVec4(gCanvas.bg[0], gCanvas.bg[1], gCanvas.bg[2], 1)), 32); dl->AddCircle(g, 14, Q(ImGui::IsItemHovered() ? 1.0f : 0.6f), 32, 1.5f); if (ImGui::IsItemHovered()) ImGui::SetTooltip("the color of the canvas");
        }
        {   // how it is laid out is how it is heard
            static const char* nm[3] = {"Mono", "Stereo", "Spatial"}; static const char* tip[3] = {"every channel feels the same", "left and right", "each instrument on its own channel"}; const int modeOf[3] = {2, gCircleBed ? 3 : 1, 4}, now = canvasLayout(); float x = M + 14;
            for (int i = 0; i < 3; i++) { const float w = textW(nm[i], 14.0f) + 28; ImGui::PushID(i); ImGui::SetCursorScreenPos(ImVec2(x, a.y + 18)); if (ImGui::InvisibleButton("##cvlay", ImVec2(w, 36))) gEngine.params.engineMode.store(modeOf[i]); ImGui::PopID(); const bool hv = ImGui::IsItemHovered(); if (now == i || hv) { dl->AddRectFilled(ImVec2(x, a.y + 20), ImVec2(x + w, a.y + 52), Q(now == i ? 0.30f : 0.06f), 10); dl->AddRect(ImVec2(x, a.y + 20), ImVec2(x + w, a.y + 52), Q(0.25f), 10); } text(ImVec2(x + 14, a.y + 29), Q(now == i ? 1.0f : hv ? 0.8f : 0.45f), nm[i], 14.0f); if (hv) ImGui::SetTooltip("%s", tip[i]); x += w + 2; }
        }
        {   // the needle: take it and move it
            const float px = a.x + canvasPenX(cw, ch2); ImGui::SetNextItemAllowOverlap(); ImGui::SetCursorScreenPos(ImVec2(px - 12, a.y + 70)); ImGui::InvisibleButton("##cvpen", ImVec2(24, ch2 - 140)); if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ImGui::IsItemActive()) gCvPen = std::min(0.8f, std::max(0.25f, (io.MousePos.x - a.x) / cw)); if (ImGui::IsItemDeactivated()) canvasSave();
        }
        {   // tests: AVA_CANVAS_SET="sound;sound;..." puts these in, AVA_CANVAS_OPEN = n opens one, 9 the library
            static int hk = 0; if (++hk == 10) if (const char* e = getenv("AVA_CANVAS_OPEN"); e && getenv("AVA_CANVAS_DRAG")) openK = std::min(NI - 1, atoi(e)); if (hk == 40) { if (const char* e = getenv("AVA_CANVAS_SET")) { std::string t = e; size_t i = 0; for (int k = 0; k < NI && i < t.size(); k++) { const size_t j = std::min(t.find(';', i), t.size()); composerSound(k, t.substr(i, j - i).c_str(), true); i = j + 1; } } }
            if (hk == 120) if (const char* e = getenv("AVA_CANVAS_OPEN")) { const int n = atoi(e); if (n < NI) openK = n; else ImGui::OpenPopup("##cvlib"); }
        }
        {   // the tempo: the drums' own when AVA plays them, otherwise what is heard. The dot lights on every hit
            bool own = false; for (int k = 0; k < NI && !gCvBody; k++) if (used(k)) { const int v = NatureSrc::find(gMagenta.slots[k].text); own |= v >= 0 && NatureSrc::voice(v).kind == NatureSrc::Beat; }
            const float heard = gEngine.analyzer.out.bpmShown.load(), bpm = own ? gMagenta.nature.bpm.load() : (playing || gCvBody) ? heard : 0.0f; char n[12]; if (bpm > 0) snprintf(n, sizeof n, "%.0f", bpm); else snprintf(n, sizeof n, "--");
            const float wl = textW("BPM", 12.0f), wn = textW(n, 24.0f), rx1 = b.x - 24, ty = a.y + 66; text(ImVec2(rx1 - wl, ty + 10), Q(0.55f), "BPM", 12.0f); text(ImVec2(rx1 - wl - 7 - wn, ty + (bpm > 0 ? 0 : 6)), Q(bpm > 0 ? 0.95f : 0.4f), n, 24.0f);
            if (gMagenta.looping && playing) { const Looper::At c = Looper::at(gPieceT, gMagenta.pieceSec); char t1[96], t2[96]; snprintf(t1, sizeof t1, gMagenta.newName[0] && c.kind == Looper::New ? "%s: %s" : "%s", Looper::name(c.kind), gMagenta.newName); text(ImVec2(rx1 - textW(t1, 14.0f), ty + 34), Q(0.9f), t1, 14.0f);
                if (c.kind != Looper::Leaving) { const Looper::At nx = Looper::at(gPieceT + c.left + 0.05, gMagenta.pieceSec); snprintf(t2, sizeof t2, "%s in %d:%02d", Looper::name(nx.kind), (int)c.left / 60, (int)c.left % 60); text(ImVec2(rx1 - textW(t2, 12.0f), ty + 53), Q(0.5f), t2, 12.0f); } }
            static float hit = 0; hit = std::max(hit * std::exp(-io.DeltaTime * 7), std::min(1.0f, gEngine.analyzer.out.onsetFlash.load())); if (bpm > 0) dl->AddCircleFilled(ImVec2(rx1 - wl - wn - 20, ty + 15), 3.0f + 2.0f * hit, Q(0.30f + 0.70f * hit), 20);
            ImGui::SetCursorScreenPos(ImVec2(rx1 - wl - wn - 28, ty - 2)); ImGui::InvisibleButton("##bpmr", ImVec2(wl + wn + 28, 30)); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", bpm <= 0 ? "no steady beat heard" : own ? "the tempo AVA's drums play" : "the tempo of what you hear");
        }
        if (openK >= 0) { pickK = openK; openK = -1; ImGui::OpenPopup("##cvone"); }
        for (int z = 0; z < NI; z++) {      // the five channels, always: what each is tuned to, and who plays on it
            const int k = gCvBody ? z : chanSlot(z); const float y = a.y + gCvChanY[z]; const float* c = canvasCol(k); const bool who = !gCvBody && used(k); (void)c;      /* its small solid is drawn on the canvas itself */
            {   // its circle on the line: what comes from the right goes through it and becomes sound. Press it to open the sound
                static float gl[5] = {0}; static bool over0[5] = {false}; const float lv = gCvLane[std::min(4, std::max(0, k))].lvl; gl[z] += (lv - gl[z]) * std::min(1.0f, io.DeltaTime * (lv > gl[z] ? 14.0f : 4.0f)); const ImVec2 q(a.x + canvasPenX(cw, ch2), a.y + gCvNodeY[z] + 3.0f * cvBreath(z * 5.3 + 1, 3.6f)); const bool on = who || gCvBody; const float rr = (3.4f + 1.8f * gl[z]) * (1 + 0.12f * cvBreath(z * 2.9 + 7, 2.8f)) * (over0[z] ? 1.35f : 1.0f); auto C = [&](float al) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], al)); };
                bool over = false; if (who) { ImGui::PushID(940 + z); ImGui::SetCursorScreenPos(ImVec2(q.x - 16, q.y - 16)); const bool press = ImGui::InvisibleButton("##node", ImVec2(32, 32)); over = ImGui::IsItemHovered(); ImGui::PopID(); if (press) { pickK = k; ImGui::OpenPopup("##cvone"); } if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); }
                over0[z] = over; const float hot = on ? 0.45f + 0.55f * std::min(1.0f, gl[z] * 1.3f) : 0.12f, far = 11 + 15 * gl[z];      // a small light: a soft glow, then its color, then a bright heart
                for (int g = 14; g > 0; g--) dl->AddCircleFilled(q, rr + far * g / 14.0f, C(0.052f * hot), 40);
                dl->AddCircleFilled(q, rr, C(0.35f + 0.65f * hot), 24); const auto up = [&](int n) { return c[n] + (1 - c[n]) * 0.8f; }; dl->AddCircleFilled(q, rr * 0.58f, ImGui::ColorConvertFloat4ToU32(ImVec4(up(0), up(1), up(2), hot)), 20);
            }
        }
        if (gJamSong) { dl->PushClipRect(ImVec2(a.x + 18, b.y - 78), ImVec2(b.x - 230, b.y - 48), true); text(ImVec2(a.x + 24, b.y - 72), Q(0.62f), ("Playing along with " + spotifyGet().name).c_str(), 13.5f); dl->PopClipRect(); }
        if (gCvLive) text(ImVec2(a.x + 24, a.y + 28), Q(0.62f), "Listening", 13.5f);
        if (gCvSong) {      // the song, and where each layer is felt
            const bool hears = gCvSongTest || (gPlaying && gTap.running());
            dl->PushClipRect(ImVec2(a.x + 18, a.y + 24), ImVec2(b.x - 230, a.y + 50), true); text(ImVec2(a.x + 24, a.y + 28), Q(0.62f), gSong.title.c_str(), 13.5f); dl->PopClipRect();
            if (!hears) { const char* t = "Listen to this song"; const float w = textW(t, 15.0f) + 44; const ImVec2 q(a.x + cw / 2 - w / 2, a.y + ch2 / 2 - 22); ImGui::SetCursorScreenPos(q); if (ImGui::InvisibleButton("##cvlisten", ImVec2(w, 44))) { gListenOn.store(true); if (!gPlaying) startAudio(); if (!gTap.running()) startTapAsync(); } dl->AddRectFilled(q, ImVec2(q.x + w, q.y + 44), Q(ImGui::IsItemHovered() ? 0.85f : 1.0f), 22); text(ImVec2(q.x + 22, q.y + 13), ink ? IM_COL32(255, 255, 255, 255) : IM_COL32(10, 10, 14, 255), t, 15.0f); if (ImGui::IsItemHovered()) ImGui::SetTooltip("starts AVA's output, so the bed will move with the song"); }
        }
        // a row: its name when the pointer rests on it, more or less of it when pressed
        if (!ImGui::IsAnyItemHovered() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && ImGui::IsMouseHoveringRect(ImVec2(a.x, a.y + 60), b)) {
            const float my = io.MousePos.y - a.y; int best = -1; float bd = ch2 * 0.055f; for (int k = 0; k < NI; k++) if (gCvLane[k].on && used(k)) { const float dd = std::min(std::fabs(my - gCvRowY[0][k]), gCvTwo ? std::fabs(my - gCvRowY[1][k]) : 1e9f); if (dd < bd) { bd = dd; best = k; } }
            if (gCvBody) best = -1; static int was = -1; static float held = 0; held = best == was ? held + io.DeltaTime : 0; was = best; if (best >= 0) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseClicked(0)) { pickK = best; ImGui::OpenPopup("##cvone"); } }
        }
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 20.0f); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 18));
        ImGui::SetNextWindowPos(ImVec2(b.x - 16 - 156 - 32, a.y + 64), ImGuiCond_Always, ImVec2(0.5f, 0));
        if (ImGui::BeginPopup("##cvground")) {
            static const float g[10][3] = {{0.02f, 0.02f, 0.028f}, {0.05f, 0.07f, 0.16f}, {0.13f, 0.05f, 0.13f}, {0.03f, 0.11f, 0.11f}, {0.15f, 0.06f, 0.04f}, {0.97f, 0.965f, 0.955f}, {0.97f, 0.91f, 0.84f}, {0.98f, 0.86f, 0.86f}, {0.83f, 0.90f, 0.98f}, {0.86f, 0.94f, 0.86f}};
            for (int i = 0; i < 10; i++) { if (i % 5) ImGui::SameLine(0, 10); ImGui::PushID(i); if (ImGui::ColorButton("##g", ImVec4(g[i][0], g[i][1], g[i][2], 1), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder, ImVec2(42, 42)) | (ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), K(ImGui::IsItemHovered() ? 0.8f : 0.22f), ImGui::GetStyle().FrameRounding), false)) { for (int c = 0; c < 3; c++) gCanvas.bg[c] = g[i][c]; canvasSave(); } ImGui::PopID(); }
            ImGui::Dummy(ImVec2(1, 6)); ImGui::SetNextItemWidth(250); ImGui::ColorPicker3("##gp", gCanvas.bg, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_PickerHueBar); if (ImGui::IsItemDeactivatedAfterEdit()) canvasSave();
            ImGui::EndPopup();
        }
        const ImVec4 solid(0.043f, 0.045f, 0.051f, 1.0f); ImGui::PushStyleColor(ImGuiCol_PopupBg, solid);
        ImGui::SetNextWindowPos(ImVec2(M + 14, top + 14), ImGuiCond_Appearing);      // over the bed: the lines it changes stay in sight
        if (ImGui::BeginPopup("##cvone")) {
            if (pickK < 0 || pickK >= NI || !used(pickK)) ImGui::CloseCurrentPopup();
            else {      // one instrument: its solid, to turn by hand, and the three ways its sound can lean. Turning it leans the sound too
                MagentaSrc::Slot& q = gMagenta.slots[pickK]; dl = ImGui::GetWindowDrawList(); const float w = 380, h = 336; bool done = false; static ImVec2 vel; static int velK = -1; if (velK != pickK) { velK = pickK; vel = ImVec2(0, 0); }
                ImVec2 p = ImGui::GetCursorScreenPos(); text(ImVec2(p.x, p.y + 2), K(1), calmName(pickK).c_str(), 17.0f);
                float col[3]; std::memcpy(col, canvasCol(pickK), sizeof col); ImGui::SetCursorScreenPos(ImVec2(p.x + w - 26, p.y - 2)); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 13.0f); if (ImGui::ColorEdit3("##col", col, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoTooltip)) gCvOwn[canvasKey(q)] = {col[0], col[1], col[2]}; if (ImGui::IsItemDeactivatedAfterEdit()) canvasSave(); ImGui::PopStyleVar(); if (ImGui::IsItemHovered()) ImGui::SetTooltip("its color");
                p.y += 34; for (int z = 0; z < 5; z++) { const float pw = (w - 16) / 5; const ImVec2 c0(p.x + z * (pw + 4), p.y); ImGui::PushID(z); ImGui::SetCursorScreenPos(c0); if (ImGui::InvisibleButton("##ch", ImVec2(pw, 26))) chanMove(pickK, z); const bool on = gChan[pickK] == z; const float* zc = zoneTone(z); dl->AddRectFilled(c0, ImVec2(c0.x + pw, c0.y + 26), on ? ImGui::ColorConvertFloat4ToU32(ImVec4(0.3f + 0.7f * zc[0], 0.3f + 0.7f * zc[1], 0.3f + 0.7f * zc[2], 1)) : K(ImGui::IsItemHovered() ? 0.16f : 0.07f), 13); text(ImVec2(c0.x + (pw - textW(kZoneNames[z], 11.5f)) / 2, c0.y + 7), on ? kWhite : K(0.75f), kZoneNames[z], 11.5f); ImGui::PopID(); }
                p.y += 34;
                {   // the sound's own space, drawn through the solid: three lines, a word at each end. Move the solid and the sound goes with it; pull a line's
                    // two marks for how far it wanders by itself; press a word to choose another, or another opposite
                    static float yaw = 0.52f, pitch = 0.36f; static int grab = -1; static ImVec2 last; static int wa = 0, we = 0; const float sc3 = 104; const ImVec2 o(p.x + w / 2, p.y + h / 2);
                    auto pj = [&](float X, float Y, float Z) { const float zc = -X * std::sin(yaw) + Z * std::cos(yaw); return ImVec2(o.x + sc3 * (X * std::cos(yaw) + Z * std::sin(yaw)), o.y - sc3 * (Y * std::cos(pitch) + zc * std::sin(pitch))); };
                    auto onAx = [&](int a, float t) { return pj(a == 0 ? t : 0, a == 1 ? t : 0, a == 2 ? t : 0); }; ImVec2 e3[3]; for (int a = 0; a < 3; a++) { const ImVec2 u = onAx(a, 1); e3[a] = ImVec2(u.x - o.x, u.y - o.y); }
                    static const ImU32 ac[3] = {IM_COL32(120, 226, 220, 255), IM_COL32(178, 134, 255, 255), IM_COL32(98, 160, 255, 255)}; auto fade = [](ImU32 c, float al) { return (c & 0x00FFFFFF) | ((ImU32)(255 * al) << 24); };
                    ImGui::SetCursorScreenPos(p); ImGui::InvisibleButton("##space", ImVec2(w, h)); const bool hold = ImGui::IsItemActive(), over = ImGui::IsItemHovered(); const ImVec2 mp = io.MousePos; auto near = [&](ImVec2 c) { return std::hypot(mp.x - c.x, mp.y - c.y); };
                    float at3[3]; gMagenta.roamed(pickK, at3); const ImVec2 oc = pj(at3[0], at3[1], at3[2]); auto len2 = [&](int a) { return std::sqrt(e3[a].x * e3[a].x + e3[a].y * e3[a].y); }; auto gapOf = [&](int a) { return 27.0f / std::max(20.0f, len2(a)); };
                    ImVec2 wp[3][2]; float ww[3][2]; for (int a = 0; a < 3; a++) for (int e = 0; e < 2; e++) { const char* n = MagentaSrc::kStyles[q.sty[a][e]].name; ww[a][e] = textW(n, 14.0f); const float L = 1 + 20.0f / std::max(20.0f, len2(a)); ImVec2 c = onAx(a, e ? L : -L); const float ux = e3[a].x / std::max(1.0f, len2(a)) * (e ? 1 : -1); c.x += ux * ww[a][e] * 0.5f; c.x = std::min(p.x + w - ww[a][e] / 2 - 2, std::max(p.x + ww[a][e] / 2 + 2, c.x)); wp[a][e] = c; }
                    int hot = -1;      // 0-5 a word · 6-11 a range mark · 12-14 a place on a line · 15 the solid · 16 the view
                    if (over || hold) { hot = 16; if (near(oc) < 44) hot = 15; for (int a = 0; a < 3; a++) if (near(onAx(a, q.pos[a])) < 9) hot = 12 + a; for (int a = 0; a < 3; a++) for (int e = 0; e < 2; e++) if (near(onAx(a, q.pos[a] + (e ? 1 : -1) * (q.span[a] + gapOf(a)))) < 10) hot = 6 + a * 2 + e; for (int a = 0; a < 3; a++) for (int e = 0; e < 2; e++) if (std::fabs(mp.x - wp[a][e].x) < ww[a][e] / 2 + 7 && std::fabs(mp.y - wp[a][e].y) < 12) hot = a * 2 + e; if (hot >= 6 && near(oc) < 20) hot = 15; }
                    if (ImGui::IsItemActivated()) { grab = hot; last = mp; if (hot >= 0 && hot < 6) { wa = hot / 2; we = hot % 2; ImGui::OpenPopup("##word"); } }
                    if (hold && grab >= 6) {
                        const ImVec2 d(mp.x - last.x, mp.y - last.y); last = mp; auto lim = [](float v) { return std::min(1.0f, std::max(-1.0f, v)); };
                        if (grab == 15) { const float det = e3[0].x * e3[1].y - e3[1].x * e3[0].y; if (std::fabs(det) > 50) { q.pos[0] = lim(q.pos[0] + (d.x * e3[1].y - e3[1].x * d.y) / det); q.pos[1] = lim(q.pos[1] + (e3[0].x * d.y - d.x * e3[0].y) / det); } canvasTurn(gCvTurn[pickK], d.x * 0.014f, d.y * 0.014f); }
                        else if (grab == 16) { yaw = std::min(1.15f, std::max(0.15f, yaw - d.x * 0.006f)); pitch = std::min(0.95f, std::max(0.12f, pitch + d.y * 0.006f)); }
                        else { const int a = grab >= 12 ? grab - 12 : (grab - 6) / 2; const float t = ((mp.x - o.x) * e3[a].x + (mp.y - o.y) * e3[a].y) / std::max(1.0f, len2(a) * len2(a)); if (grab >= 12) q.pos[a] = lim(t); else q.span[a] = std::min(1.0f, std::max(0.0f, (grab % 2 ? t - q.pos[a] : q.pos[a] - t) - gapOf(a))); if (q.span[a] < 0.03f && grab < 12) q.span[a] = 0; }
                    } else canvasTurn(gCvTurn[pickK], 0.25f * io.DeltaTime, 0);
                    if (ImGui::IsItemDeactivated()) { grab = -1; done = true; } if (over && io.MouseWheel != 0) { q.pos[2] = std::min(1.0f, std::max(-1.0f, q.pos[2] + io.MouseWheel * 0.06f)); done = true; } if (over || hold) ImGui::SetMouseCursor(hot == 16 && !hold ? ImGuiMouseCursor_Arrow : ImGuiMouseCursor_Hand);
                    // the box: floor and the two walls behind
                    for (int i = 0; i <= 4; i++) { const float t = -1 + i * 0.5f; const ImU32 g = K(i == 2 ? 0.13f : 0.07f); dl->AddLine(pj(t, -1, -1), pj(t, -1, 1), g, 1); dl->AddLine(pj(-1, -1, t), pj(1, -1, t), g, 1); dl->AddLine(pj(t, -1, 1), pj(t, 1, 1), g, 1); dl->AddLine(pj(-1, t, 1), pj(1, t, 1), g, 1); dl->AddLine(pj(-1, -1, t), pj(-1, 1, t), g, 1); dl->AddLine(pj(-1, t, -1), pj(-1, t, 1), g, 1); }
                    const ImVec2 fl = pj(at3[0], -1, at3[2]); dl->AddLine(oc, fl, K(0.20f), 1); dl->AddCircle(fl, 5, K(0.30f), 20, 1);
                    const float bg[3] = {solid.x, solid.y, solid.z}, od = 104 * (1.0f - 0.14f * at3[2]);
                    if (const GLuint t = canvasBigOrb(pickK, od, std::max(1.0f, io.DisplayFramebufferScale.x), bg)) dl->AddImageRounded((ImTextureID)(intptr_t)t, ImVec2(oc.x - od / 2, oc.y - od / 2), ImVec2(oc.x + od / 2, oc.y + od / 2), ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, od / 2);
                    for (int a = 0; a < 3; a++) {      // the lines go over it
                        const bool mine = hot == 12 + a || (hot >= 6 && hot < 12 && (hot - 6) / 2 == a); dl->AddLine(onAx(a, -1), onAx(a, 1), fade(ac[a], 0.38f), 1.3f);
                        const float r0 = std::max(-1.0f, q.pos[a] - q.span[a]), r1 = std::min(1.0f, q.pos[a] + q.span[a]); if (r1 - r0 > 0.01f) { dl->AddLine(onAx(a, r0), onAx(a, r1), fade(ac[a], 0.25f), 9); dl->AddLine(onAx(a, r0), onAx(a, r1), fade(ac[a], 0.95f), 2.4f); dl->AddCircleFilled(onAx(a, at3[a]), 3, IM_COL32_WHITE, 16); }
                        dl->AddCircleFilled(onAx(a, q.pos[a]), mine && hot == 12 + a ? 7.0f : 5.5f, ac[a], 24); const float L = std::max(1.0f, len2(a)); const ImVec2 n(-e3[a].y / L * 6, e3[a].x / L * 6);
                        for (int e = 0; e < 2; e++) { const ImVec2 c = onAx(a, q.pos[a] + (e ? 1 : -1) * (q.span[a] + gapOf(a))); dl->AddLine(ImVec2(c.x - n.x, c.y - n.y), ImVec2(c.x + n.x, c.y + n.y), fade(ac[a], hot == 6 + a * 2 + e ? 1.0f : 0.75f), hot == 6 + a * 2 + e ? 3.5f : 2.2f); }
                        for (int e = 0; e < 2; e++) { const ImVec2 c = wp[a][e]; const bool hw = hot == a * 2 + e; dl->AddRectFilled(ImVec2(c.x - ww[a][e] / 2 - 7, c.y - 11), ImVec2(c.x + ww[a][e] / 2 + 7, c.y + 11), hw ? K(0.18f) : IM_COL32(12, 12, 14, 190), 11); text(ImVec2(c.x - ww[a][e] / 2, c.y - 8), hw ? K(1) : fade(ac[a], 0.95f), MagentaSrc::kStyles[q.sty[a][e]].name, 14.0f); }
                    }
                    if (over && !hold && hot >= 6) ImGui::SetTooltip("%s", hot < 12 ? "pull: how far it wanders by itself" : hot < 15 ? "move along this line" : hot == 15 ? "move the sound (scroll: nearer or further)" : "turn the view");
                    if (static const bool dbg = getenv("AVA_CANVAS_DRAG") != nullptr; dbg) { static int f = 0; if (++f % 8 == 0) fprintf(stderr, "[space] orb %.0f,%.0f hot %d grab %d pos %.2f %.2f %.2f span %.2f %.2f %.2f words %d-%d %d-%d %d-%d\n", oc.x, oc.y, hot, grab, q.pos[0], q.pos[1], q.pos[2], q.span[0], q.span[1], q.span[2], q.sty[0][0], q.sty[0][1], q.sty[1][0], q.sty[1][1], q.sty[2][0], q.sty[2][1]); }
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
                    if (ImGui::BeginPopup("##word")) {
                        ImDrawList* d2 = ImGui::GetWindowDrawList(); std::swap(dl, d2); const ImVec2 s0 = ImGui::GetCursorScreenPos(); text(s0, K(0.6f), we ? "This way it gets" : "The opposite is", 13.0f);
                        for (int n = 0; n < MagentaSrc::kStyleN; n++) { const ImVec2 c(s0.x + (n % 2) * 104, s0.y + 26 + (n / 2) * 27); ImGui::SetCursorScreenPos(c); ImGui::PushID(n); const bool go = ImGui::InvisibleButton("##w", ImVec2(98, 25)), hv = ImGui::IsItemHovered(), on = q.sty[wa][we] == n, no = q.sty[wa][1 - we] == n; ImGui::PopID();
                            if (on || (hv && !no)) dl->AddRectFilled(c, ImVec2(c.x + 98, c.y + 25), on ? fade(ac[wa], 0.9f) : K(0.12f), 12); text(ImVec2(c.x + 11, c.y + 5), on ? IM_COL32(8, 8, 10, 255) : K(no ? 0.25f : 0.88f), MagentaSrc::kStyles[n].name, 14.0f);
                            if (go && !no) { const bool natural = q.sty[wa][1 - we] == (q.sty[wa][we] ^ 1); q.sty[wa][we] = n; if (natural) q.sty[wa][1 - we] = n ^ 1; done = true; ImGui::CloseCurrentPopup(); } }      // its opposite comes along until you have chosen one yourself
                        std::swap(dl, d2); ImGui::EndPopup();
                    }
                    ImGui::PopStyleVar();
                }
                float y = p.y + h + 10;
                if (const int v = NatureSrc::find(q.text); v >= 0 && NatureSrc::voice(v).kind == NatureSrc::Beat) { static float t; const float bpm = gMagenta.nature.bpm.load(); t = (bpm - 40) / 100; char l[24]; snprintf(l, sizeof l, "%.0f beats a minute", bpm); text(ImVec2(p.x, y), K(0.7f), l, 13.0f); if (slider("##bpm", ImVec2(p.x + 8, y + 29), w - 16, &t)) gMagenta.nature.bpm.store(std::round(40 + 100 * t)); done |= ImGui::IsItemDeactivated(); y += 52; }
                ImGui::SetCursorScreenPos(ImVec2(p.x, y)); const bool out = ImGui::InvisibleButton("##takeout", ImVec2(w, 26)); text(ImVec2(p.x, y + 6), K(ImGui::IsItemHovered() ? 1.0f : 0.55f), "Take it out", 13.0f);
                if (out) { gMagenta.remove(pickK); done = true; ImGui::CloseCurrentPopup(); } if (done) gMagenta.save();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SetNextWindowPos(ImVec2((a.x + b.x) / 2, (a.y + b.y) / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f)); const ImVec2 ls(std::min(880.0f, cw - 40), std::min(600.0f, ch2 - 40)); ImGui::SetNextWindowSize(ls);
        if (ImGui::BeginPopup("##cvlib", ImGuiWindowFlags_NoScrollbar)) {
            static int grp = getenv("AVA_CANVAS_GROUP") ? atoi(getenv("AVA_CANVAS_GROUP")) : 0; const int G = (int)(sizeof kCanvasLib / sizeof kCanvasLib[0]); const bool nat = gMagenta.nature.on.load(); grp = std::min((nat ? 4 : G) - 1, std::max(0, grp));      // recorded sounds go with everything; AI sounds need an AI piece dl = ImGui::GetWindowDrawList();
            text(ImGui::GetCursorScreenPos(), K(1), "Add an instrument", 21.0f); ImGui::Dummy(ImVec2(1, 34));
            ImGui::BeginChild("##cvg", ImVec2(130, 0)); dl = ImGui::GetWindowDrawList();
            for (int i = 0; i < (nat ? 4 : G); i++) { ImGui::PushID(i); const ImVec2 p = ImGui::GetCursorScreenPos(); if (ImGui::InvisibleButton("##g", ImVec2(124, 38))) grp = i; const bool on = i == grp; if (on || ImGui::IsItemHovered()) artChoice(dl, p, ImVec2(p.x + 124, p.y + 38), on, true, 10); text(ImVec2(p.x + 16, p.y + 12), artInk(on), kCanvasLib[i].group, 14.0f); ImGui::PopID(); }
            ImGui::EndChild(); ImGui::SameLine(0, 18);
            ImGui::BeginChild("##cvs", ImVec2(0, 0)); { const float w = ImGui::GetContentRegionAvail().x, cwd = std::floor((w - 24) / 3); int i = 0;
                for (const char* t : kCanvasLib[grp].t) if (t) { if (i % 3) ImGui::SameLine(0, 12); ImGui::PushID(t); const ImVec2 p = ImGui::GetCursorScreenPos(); const bool go = ImGui::InvisibleButton("##s", ImVec2(cwd, 142)); const bool hv = ImGui::IsItemHovered(); { const int vo = NatureSrc::find(t), c = 5 + (vo >= 0 ? vo : canvasTexFor(t)); const float u = (c % 9) / 9.0f, vv = 1 - (c / 9) / 3.0f, cx2 = p.x + cwd / 2; dl->AddRectFilled(p, ImVec2(p.x + cwd, p.y + 92), IM_COL32(14, 14, 14, 255), 14); dl->AddImage((ImTextureID)(intptr_t)gOrbs.texture(), ImVec2(cx2 - 44, p.y + 2), ImVec2(cx2 + 44, p.y + 90), ImVec2(u, vv), ImVec2(u + 1 / 9.0f, vv - 1 / 3.0f)); } dl->AddRect(p, ImVec2(p.x + cwd, p.y + 92), K(hv ? 0.9f : 0.08f), 14, 0, 1.5f);
                    std::string n = t, sub; const size_t cm = n.find(','); if (cm != std::string::npos) { sub = n.substr(cm + 2); n.resize(cm); } n[0] = (char)std::toupper((unsigned char)n[0]); dl->PushClipRect(p, ImVec2(p.x + cwd, p.y + 142), true); text(ImVec2(p.x + 2, p.y + 99), K(1), n.c_str(), 14.0f); text(ImVec2(p.x + 2, p.y + 118), K(0.5f), sub.c_str(), 13.0f); dl->PopClipRect();
                    if (go && freeK >= 0) { composerSound(freeK, t, true); ImGui::CloseCurrentPopup(); }
                    ImGui::PopID(); i++; } }
            ImGui::EndChild(); ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2); dl = page;
