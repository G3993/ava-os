// How a piece moves, the way a live looper plays a set: one sound, a second on top, all together, strip it back to one,
// bring in something new, everybody back at once, one leads, and at the end they leave one by one. The middle goes round
// again with another soloist and another new sound, so no two rounds are the same. A pure function of time: seeking works.
#pragma once
#include <algorithm>
#include <cmath>
struct Looper {
    enum Kind { Alone, Second, Together, Space, New, Everyone, Lead, Leaving };
    static const char* name(int k) { static const char* n[8] = {"One sound", "A second joins", "Together", "Open space", "Something new", "Everyone", "One leads", "Letting go"}; return n[k & 7]; }
    struct At { int i, kind, round; float p, sec, left; };      // chapter, what it is, which round, how far through (0..1), its length, seconds left
    static int count(double len) { return std::max(7, (int)std::lround(len / 80.0) + 1); }
    static At at(double t, double len) {      // the first two are half as long: nobody waits long for the second sound
        const int n = count(len); const double u = len / (n - 1); t = std::min(std::max(0.0, t), len - 0.001); At a; double s;
        if (t < u) { a.i = t < u / 2 ? 0 : 1; s = a.i * u / 2; a.sec = (float)(u / 2); } else { a.i = std::min(n - 1, 1 + (int)(t / u)); s = (a.i - 1) * u; a.sec = (float)u; }
        a.p = (float)((t - s) / a.sec); a.left = (float)(s + a.sec - t); a.round = a.i < 2 ? 0 : (a.i - 2) / 5; a.kind = a.i < 2 ? a.i : a.i == n - 1 ? Leaving : Together + (a.i - 2) % 5; return a;
    }
    // the players: used lanes; bed = the ground everything lies on, the others are voices
    struct Band { bool used[6] = {false}, bed[6] = {false}; int voices[6], nv = 0; void add(int k, bool b) { used[k] = true; bed[k] = b; if (!b) voices[nv++] = k; } };
    static int soloist(const Band& b, int round) { return b.nv ? b.voices[(round + 1) % b.nv] : -1; }
    static int swapped(const Band& b, int round) { return b.nv ? b.voices[round % b.nv] : -1; }      // whose place the new sound takes
    static float weight(const Band& b, const At& a, int k) {
        const int solo = soloist(b, a.round), nu = swapped(b, a.round); int ord = 0; for (int i = 0; i < b.nv; i++) if (b.voices[i] == k) ord = i;
        switch (a.kind) {
            case Alone: return b.bed[k] || !b.nv ? 1.0f : 0.0f;
            case Second: return b.bed[k] ? 1.0f : ord == 0 ? 1.0f : 0.0f;
            case Together: return b.bed[k] ? 0.85f : 0.9f;
            case Space: return b.bed[k] ? 0.40f : k == solo ? 1.0f : 0.0f;
            case New: return b.bed[k] ? 0.6f : k == nu ? 1.0f : k == solo ? 0.35f : 0.0f;
            case Everyone: return 1.0f;
            case Lead: return b.bed[k] ? 0.7f : k == solo ? 1.0f : 0.25f;
            default: return b.bed[k] ? 1.0f : std::min(1.0f, std::max(0.0f, (0.25f + 0.6f * (b.nv - ord) / std::max(1, b.nv) - a.p) * 5));
        }
    }
    // the model fills any room it is given, so its breath is made here: down in the open space, all the way up when everybody is back
    static float lift(double t, double len) {
        static const float g[8] = {0.8f, 0.9f, 1, 0.45f, 0.65f, 1, 0.85f, 1}; const At a = at(t, len); if (a.i == 0) return g[0];
        const float in = a.p * a.sec, take = a.kind == Everyone ? 0.8f : std::min(7.0f, a.sec * 0.35f), w = g[a.kind]; if (in >= take) return w; const float w0 = g[at(t - in - 0.01, len).kind], u = in / take; return w0 + (w - w0) * u * u * (3 - 2 * u);
    }
    static float presence(const Band& b, double t, double len, int k) {
        const At a = at(t, len); const float w = weight(b, a, k); if (a.i == 0) return w;
        const float in = a.p * a.sec, take = a.kind == Everyone ? 0.8f : std::min(7.0f, a.sec * 0.35f); if (in >= take) return w;      // everybody back: at once
        const At was = at(t - in - 0.01, len); float u = in / take; u = u * u * (3 - 2 * u); const float w0 = weight(b, was, k); return w0 + (w - w0) * u;
    }
};
