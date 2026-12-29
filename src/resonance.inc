// ARTIFACT > Tune, the picture in the middle (Lu's "Resonance" design): the bed as five stacked octagons, a string from each
// ring down through its place on the frequency line to its numbered dot. Drag a dot to tune its ring (shift: finer), right-click
// to hold it. The one being touched, or touched last, is lit blue. The circle bed keeps its own tuner.
static void drawResonance(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    ImGuiIO& io = ImGui::GetIO(); const float w = b.x - a.x, h = b.y - a.y, cx = std::floor((a.x + b.x) / 2), k8 = std::tan(dsp::kPi / 8); const double now = glfwGetTime();
    static const float kB[5] = {0.333f, 0.493f, 0.661f, 0.829f, 1.0f};      // each ring's outer edge, 1 (feet) to 5 (head)
    const float ap = std::min((h - 246) / 2, w * 0.36f), cy = a.y + 20 + ap, orbR = std::min(23.0f, std::max(16.0f, h * 0.034f)), oy = b.y - 26 - orbR, ry = oy - orbR - 56, rx0 = a.x + 18, rw = w - 36, ln = std::log(kTuneMax / kTuneMin);
    auto X = [&](float hz) { return rx0 + rw * std::log(hz / kTuneMin) / ln; };
    auto small = [&](ImVec2 p, ImU32 c, const char* t, float align) { ImFont* f = gFontSmall ? gFontSmall : ImGui::GetFont(); const float tw = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0, t).x; dl->AddText(f, f->FontSize, ImVec2(std::floor(p.x - tw * align), std::floor(p.y)), c, t); };
    auto oct = [&](float r, ImVec2* p, float dy = 0) { for (int k = 0; k < 8; k++) { const float t = -dsp::kPi / 2 + dsp::kPi / 8 + k * dsp::kPi / 4, q = r / std::cos(dsp::kPi / 8); p[k] = ImVec2(cx + q * std::cos(t), cy + q * std::sin(t) + dy); } };
    // where each dot rests: at its frequency, moved aside when a neighbour is too close (its string still crosses the line at the true place)
    float ox[NZONES]; int ord[NZONES]; for (int i = 0; i < NZONES; i++) { ord[i] = i; ox[i] = X(gTuneHz[i]); } std::sort(ord, ord + NZONES, [](int p, int q) { return gTuneHz[p] != gTuneHz[q] ? gTuneHz[p] < gTuneHz[q] : p < q; });
    const float gap = 2 * orbR + 10, lo = a.x + orbR, hi = b.x - orbR;
    for (int n = 0; n < 40; n++) { for (int i = 0; i + 1 < NZONES; i++) { float &p = ox[ord[i]], &q = ox[ord[i + 1]]; if (const float d = gap - (q - p); d > 0) { p -= d / 2; q += d / 2; } } for (float& v : ox) v = std::min(hi, std::max(lo, v)); }
    static float ex[NZONES] = {0}; for (int z = 0; z < NZONES; z++) ex[z] = ex[z] == 0 || std::fabs(ox[z] - ex[z]) > w ? ox[z] : ex[z] + (ox[z] - ex[z]) * (1 - std::exp(-std::min(0.05f, io.DeltaTime) * 22));

    // the hand
    static int sel = ROOT; int hov = -1, ring = -1; const bool free = !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) && !gShowHealth;
    if (free && gTuneDrag < 0) {
        float best = orbR + 6; for (int z = 0; z < NZONES; z++) { const float d = std::hypot(io.MousePos.x - ex[z], io.MousePos.y - oy); if (d < best) { best = d; hov = z; } }
        if (hov < 0) { const float dx = std::fabs(io.MousePos.x - cx), dy = std::fabs(io.MousePos.y - cy), e = std::max(std::max(dx, dy), (dx + dy) * 0.70710678f) / ap; for (int i = 4; i >= 0; i--) if (e <= kB[i]) ring = kTuneOrder[i]; }
    }
    const int under = hov >= 0 ? hov : ring;
    if (under >= 0) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseClicked(1)) { sel = under; setDrone(under, !gTuneDrone[under]); } if (ImGui::IsMouseClicked(0)) sel = under; }
    if (hov >= 0 && ImGui::IsMouseClicked(0)) {
        gTuneDrag = hov; gTuneDragHz0 = gTuneHz[hov]; gTuneDragX0 = io.MousePos.x; gTuneDragShift = io.KeyShift; if (gLearnArmed) gLearnSel = hov;
        if (!gTuneDrone[hov]) { gTuneAudition = true; armZoneVoice(hov, PAD_PURE); gEngine.params.padHz[hov].store(gTuneHz[hov]); gEngine.params.padVel[hov].store(0.9f); gEngine.params.padGate[hov].store(1); }      // heard while it is held
    }
    if (gTuneDrag >= 0) {
        if (ImGui::IsMouseDown(0)) {
            if (io.KeyShift != gTuneDragShift) { gTuneDragShift = io.KeyShift; gTuneDragHz0 = gTuneHz[gTuneDrag]; gTuneDragX0 = io.MousePos.x; }
            if (io.MousePos.x != gTuneDragX0) setZoneHz(gTuneDrag, std::min((float)kTuneMax, std::max((float)kTuneMin, gTuneDragHz0 * std::exp(ln * (io.MousePos.x - gTuneDragX0) / rw * (io.KeyShift ? 0.08f : 1.0f)))));
        } else { const int z = gTuneDrag; gTuneDrag = -1; if (gTuneAudition && !zoneHeldElsewhere(z)) gEngine.params.padGate[z].store(0); gTuneAudition = false; gTunerDirtyT = now; }
    }
    const int hot = gTuneDrag >= 0 ? gTuneDrag : under >= 0 ? under : gTuneRowHot >= 0 ? gTuneRowHot : sel; gTuneHotPrev = hot;
    static float lit[NZONES] = {0}; for (int z = 0; z < NZONES; z++) lit[z] += ((z == hot ? 1.0f : gTuneDrone[z] ? 0.8f : 0.0f) - lit[z]) * (1 - std::exp(-std::min(0.05f, io.DeltaTime) * 14));
    auto mixc = [](const float* p, const float* q, float t, float up, float al = 1) { auto m = [&](int i) { return (int)std::min(255.0f, p[i] + (q[i] - p[i]) * t + up); }; return IM_COL32(m(0), m(1), m(2), (int)(255 * al)); };

    // the title, and whether the bed is running
    { ImFont* F = ImGui::GetFont(); dl->AddText(a, W(0.95f), "AVA"); const float x = a.x + F->CalcTextSizeA(F->FontSize, FLT_MAX, 0, "AVA").x + 10; dl->AddText(ImVec2(x, a.y), W(0.45f), "/  Resonance"); const char* t = gPlaying ? "Live" : "Off"; const float tw = ImGui::CalcTextSize(t).x; dl->AddText(ImVec2(b.x - tw, a.y), W(gPlaying ? 0.75f : 0.45f), t); dl->AddCircleFilled(ImVec2(b.x - tw - 13, a.y + 9), 3.5f, gPlaying ? IM_COL32(130, 245, 205, 255) : W(0.3f), 16); }
    for (int k = 0; k < 8; k++) { if (k == 4) continue; const float t = -dsp::kPi / 2 + k * dsp::kPi / 4, r0 = ap * 1.04f, r1 = r0 + 9; dl->AddLine(ImVec2(cx + r0 * std::cos(t), cy + r0 * std::sin(t)), ImVec2(cx + r1 * std::cos(t), cy + r1 * std::sin(t)), W(0.75f), 1.3f); }

    // the bed: five plates, each lying on the one below it
    static const float gT[3] = {45, 48, 51}, gB[3] = {33, 35, 38}, cT[3] = {150, 152, 156}, cB[3] = {112, 114, 118}, bT[3] = {92, 138, 166}, bB[3] = {44, 66, 82}, cL[3] = {150, 205, 255}, cM[3] = {112, 166, 214};
    for (int i = 4; i >= 0; i--) {
        const int z = kTuneOrder[i]; const float r = ap * kB[i], up = 70 * std::min(1.0f, gEngine.meter[2 + z].load()), L = lit[z]; ImVec2 p[8];
        if (i < 4) for (int s = 5; s > 0; s--) { oct(r + s * 1.6f, p, s * 1.1f); dl->AddConvexPolyFilled(p, 8, IM_COL32(0, 0, 0, 20)); }
        oct(r, p); const int v0 = dl->VtxBuffer.Size; dl->AddConvexPolyFilled(p, 8, IM_COL32_WHITE);
        for (int v = v0; v < dl->VtxBuffer.Size; v++) { ImDrawVert& q = dl->VtxBuffer.Data[v]; const float t = std::min(1.0f, std::max(0.0f, (q.pos.y - (cy - r)) / (2 * r))); const ImU32 c0 = i ? mixc(gT, gB, t, up) : mixc(cT, cB, t, up), c1 = i ? mixc(bB, bB, 0, up) : mixc(cL, cM, t, up); const ImU32 al = q.col & IM_COL32_A_MASK; ImVec4 e = ImLerp(ImGui::ColorConvertU32ToFloat4(c0), ImGui::ColorConvertU32ToFloat4(c1), L); q.col = (ImGui::ColorConvertFloat4ToU32(e) & ~IM_COL32_A_MASK) | al; }
        if (i && L > 0.01f) {      // lit: the light comes in from its edges
            const float in = ap * kB[i - 1]; const int N = 14; const ImDrawListFlags was = dl->Flags; dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;      /* the bands meet edge to edge, no seams */ ImVec2 o1[8], o2[8]; const float band = (r - in) * 0.5f;
            for (int side = 0; side < 2; side++) for (int n = 0; n < N; n++) { const float u0 = (float)n / N, u1 = (float)(n + 1) / N; oct(side ? in + band * u0 : r - band * u0, o1); oct(side ? in + band * u1 : r - band * u1, o2); const float al = L * (side ? 0.20f : 0.55f) * (1 - u0) * (1 - u0); for (int k = 0; k < 8; k++) { const int m = (k + 1) % 8; dl->AddQuadFilled(o1[k], o1[m], o2[m], o2[k], mixc(bT, cL, 0.4f, 0, al)); } } dl->Flags = was;
        }
        oct(r, p); if (L > 0.01f) for (int g = 6; g > 0; g--) dl->AddPolyline(p, 8, artBlue(0.045f * L), ImDrawFlags_Closed, 2.0f + g * g * 0.75f);
        dl->AddPolyline(p, 8, W((i ? 0.26f : 0.42f) * (1 - L)), ImDrawFlags_Closed, 1.0f); if (L > 0.01f) dl->AddPolyline(p, 8, IM_COL32(185, 228, 255, (int)(255 * L)), ImDrawFlags_Closed, 1.8f);
    }

    // the line: what the bed is doing at each frequency, over a ruler
    small(ImVec2(a.x, ry - 44), W(0.85f), "Frequency", 0); small(ImVec2(b.x, ry - 44), W(0.5f), "Hz", 1);
    { ImVec2 pv; for (int n = 0; n <= 150; n++) { const float x = a.x + w * n / 150; float e = 0; for (int z = 0; z < NZONES; z++) { const float d = (x - X(gTuneHz[z])) / 34; e += (0.12f + 0.10f * lit[z] + 0.9f * std::min(1.0f, gEngine.meter[2 + z].load())) * std::exp(-d * d); } const ImVec2 q(x, ry - 12 - 22 * std::min(1.0f, e)); const float ed = std::min(1.0f, std::min(n, 150 - n) / 22.0f); if (n) dl->AddLine(pv, q, W(0.15f + 0.6f * ed), 1.4f); pv = q; } }
    dl->AddLine(ImVec2(rx0, ry), ImVec2(rx0 + rw, ry), W(0.5f), 1.0f);
    for (int t : {10, 12, 15, 17, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 80}) { const bool lab = t == 10 || t == 15 || t == 20 || t == 30 || t == 40 || t == 50 || t == 60 || t == 80; const float x = std::floor(X((float)t)) + 0.5f; dl->AddLine(ImVec2(x, ry), ImVec2(x, ry + (lab ? 12 : 6)), W(lab ? 0.8f : 0.4f), 1.0f); if (lab) { char s[8]; snprintf(s, sizeof s, "%d", t); small(ImVec2(x, ry + 16), W(0.72f), s, 0.5f); } }

    // the strings, the lit one last so it lies on top
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 5; i++) { const int z = kTuneOrder[i]; if ((z == hot) != (pass == 1)) continue;
        const float r = ap * kB[i], hx = X(gTuneHz[z]), half = r * k8 * 0.88f, L = lit[z]; const ImVec2 p(cx + std::min(half, std::max(-half, (hx - cx) * 0.36f)), cy + r), q(hx, ry), e(ex[z], oy - orbR); const float d1 = q.y - p.y, d2 = e.y - q.y, lean = (e.x - q.x) * 0.25f;
        for (int g = L > 0.05f ? 3 : 0; g >= 0; g--) { const ImU32 c = g ? artBlue(0.07f * L) : L > 0.05f ? IM_COL32(170, 220, 255, (int)(255 * (0.5f + 0.5f * L))) : W(0.50f + 0.3f * std::min(1.0f, gEngine.meter[2 + z].load())); const float th = g ? 2.0f + g * 2.4f : 1.2f + 0.7f * L; dl->PathLineTo(p); dl->PathBezierCubicCurveTo(ImVec2(p.x, p.y + d1 * 0.48f), ImVec2(q.x - lean, q.y - d1 * 0.36f), q); dl->PathBezierCubicCurveTo(ImVec2(q.x + lean, q.y + d2 * 0.36f), ImVec2(e.x, e.y - d2 * 0.4f), e); dl->PathStroke(c, 0, th); } }
    // the numbers on the plates
    for (int i = 0; i < 5; i++) { char s[4]; snprintf(s, sizeof s, "%d", i + 1); ImFont* f = ap > 150 && gFontBig ? gFontBig : ImGui::GetFont(); const float fs = f == gFontBig ? 26.0f : f->FontSize; const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, s); const float y = i ? cy - ap * (kB[i] + kB[i - 1]) / 2 : cy; dl->AddText(f, fs, ImVec2(std::floor(cx - ts.x / 2), std::floor(y - ts.y / 2)), !i && lit[FEET] > 0.5f ? IM_COL32(8, 10, 14, 255) : W(0.96f), s); }
    // the dots
    for (int i = 0; i < 5; i++) { const int z = kTuneOrder[i]; const ImVec2 o(ex[z], oy); const float L = lit[z], lvl = std::min(1.0f, gEngine.meter[2 + z].load());
        for (int g = 5; g > 0; g--) dl->AddCircleFilled(o, orbR + g * 2.2f, artBlue(0.05f * L), 40);
        const int v0 = dl->VtxBuffer.Size; dl->AddCircleFilled(o, orbR, IM_COL32_WHITE, 48); static const float dT[3] = {84, 87, 91}, dB[3] = {42, 44, 48}; for (int v = v0; v < dl->VtxBuffer.Size; v++) { ImDrawVert& q = dl->VtxBuffer.Data[v]; const float t = std::min(1.0f, std::max(0.0f, (q.pos.y - oy + orbR) / (2 * orbR))); const ImU32 al = q.col & IM_COL32_A_MASK; const ImVec4 e = ImLerp(ImGui::ColorConvertU32ToFloat4(mixc(dT, dB, t, 60 * lvl)), ImGui::ColorConvertU32ToFloat4(mixc(cL, cM, t * 0.35f, 8)), L); q.col = (ImGui::ColorConvertFloat4ToU32(e) & ~IM_COL32_A_MASK) | al; }
        if (gTuneDrone[z]) dl->AddCircle(o, orbR + 5, W(0.85f), 48, 1.5f);
        if (gLearnSel >= 0 && gLearnSel % NZONES == z) dl->AddCircle(o, orbR + 9, W(0.4f + 0.35f * std::sin((float)now * 6)), 48, 2);
        char s[16]; snprintf(s, sizeof s, "%d", i + 1); const ImVec2 ts = ImGui::CalcTextSize(s); dl->AddText(ImVec2(std::floor(o.x - ts.x / 2), std::floor(o.y - ts.y / 2)), L > 0.5f ? IM_COL32(8, 10, 14, 255) : W(0.96f), s);
        snprintf(s, sizeof s, "%.1f", gTuneHz[z]); small(ImVec2(o.x, oy + orbR + 10), W(0.62f + 0.35f * L), s, 0.5f); }
    if (hov >= 0) { int n = -1; for (int i = 0; i < NZONES; i++) if (i != hov && (n < 0 || std::fabs(gTuneHz[i] - gTuneHz[hov]) < std::fabs(gTuneHz[n] - gTuneHz[hov]))) n = i; ImGui::SetTooltip("%s, %.2f Hz\nbeats %.1f times a second against %s\ndrag to tune  \xC2\xB7  shift for finer  \xC2\xB7  right-click to hold", kArtZone[hov], gTuneHz[hov], std::fabs(gTuneHz[n] - gTuneHz[hov]), kArtZone[n]); }
}
