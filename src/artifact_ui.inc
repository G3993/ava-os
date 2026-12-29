// What every page under ARTIFACT is made of (Create, Tune, OmniSynth), so they stay one family:
//   solid white = the one main action (Begin, play, Add) · grey with an outline = what is chosen · a bare outline = what can be
//   one slider, one card title with its note on the right, one blue for what belongs to a body zone, and the body always head to feet
static const char* kArtZone[NZONES] = {"Head", "Heart", "Belly", "Butt", "Feet"};
static ImU32 artInk(bool on, bool hover = false) { return IM_COL32(208, 214, 224, on || hover ? 250 : 205); }      // the words on a choice
static void artChoice(ImDrawList* dl, ImVec2 a, ImVec2 b, bool on, bool hover, float r) {
    dl->AddRectFilled(a, b, on ? W(0.30f) : W(hover ? 0.06f : 0.0f), r);
    dl->AddRect(a, b, on ? IM_COL32(91, 93, 100, 255) : IM_COL32(62, 62, 68, 255), r, 0, 1.0f);
}
static void artHead(const char* t, const char* right = nullptr) {
    const ImVec2 p = ImGui::GetCursorScreenPos(); const float w = ImGui::GetContentRegionAvail().x; ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, W(0.92f), t); if (right) { if (gFontSmall) ImGui::PushFont(gFontSmall); const ImVec2 s = ImGui::CalcTextSize(right); dl->AddText(ImVec2(p.x + w - s.x, p.y + 2), W(0.42f), right); if (gFontSmall) ImGui::PopFont(); }
    ImGui::Dummy(ImVec2(w, 26));
}
// label on the left, value on the right, one thin line under both. v is 0..1
static bool artSlide(const char* label, const char* val, float* v, ImU32 tint = 0) {
    const ImVec2 p = ImGui::GetCursorScreenPos(); const float w = ImGui::GetContentRegionAvail().x; ImDrawList* dl = ImGui::GetWindowDrawList(); bool ch = false;
    char id[48]; snprintf(id, sizeof id, "##art%s", label); ImGui::InvisibleButton(id, ImVec2(w, 34)); const bool act = ImGui::IsItemActive(), hov = ImGui::IsItemHovered() || act;
    if (act) { const float n = std::min(1.0f, std::max(0.0f, (ImGui::GetIO().MousePos.x - p.x) / w)); if (n != *v) { *v = n; ch = true; } }
    if (gFontSmall) ImGui::PushFont(gFontSmall); dl->AddText(p, W(hov ? 0.9f : 0.62f), label); const float vw = ImGui::CalcTextSize(val).x; dl->AddText(ImVec2(p.x + w - vw, p.y), W(hov ? 0.8f : 0.38f), val); if (gFontSmall) ImGui::PopFont();
    const float y = p.y + 22, x = p.x + w * std::min(1.0f, std::max(0.0f, *v)); dl->AddRectFilled(ImVec2(p.x, y - 1), ImVec2(p.x + w, y + 1), W(0.10f), 1); dl->AddRectFilled(ImVec2(p.x, y - 1), ImVec2(x, y + 1), tint ? tint : W(0.75f), 1); dl->AddCircleFilled(ImVec2(std::min(p.x + w - 5, std::max(p.x + 5, x)), y), hov ? 6.0f : 4.5f, W(0.97f));
    return ch;
}
static bool artPill(const char* id, const char* t, ImVec2 a, ImVec2 sz, bool on, ImU32 dot = 0) {
    ImGui::SetCursorScreenPos(a); const bool hit = ImGui::InvisibleButton(id, sz), h = ImGui::IsItemHovered(); ImDrawList* dl = ImGui::GetWindowDrawList();
    artChoice(dl, a, ImVec2(a.x + sz.x, a.y + sz.y), on, h, 10);
    if (gFontSmall) ImGui::PushFont(gFontSmall); const ImVec2 s = ImGui::CalcTextSize(t); dl->AddText(ImVec2(std::floor(a.x + (sz.x - s.x) / 2), std::floor(a.y + (sz.y - s.y) / 2)), IM_COL32(208, 214, 224, on || h ? 250 : 205), t); if (gFontSmall) ImGui::PopFont();
    if (dot) dl->AddCircleFilled(ImVec2(a.x + sz.x - 9, a.y + 9), 2.5f, dot);
    return hit;
}
static ImU32 artBlue(float a = 1) { return IM_COL32(150, 205, 255, (int)(a * 255)); }      // what belongs to a body zone is this blue, as its fader is on the Audio page
