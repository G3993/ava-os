// AVA OS — the band: every instrument in Create is a player with a mind of its own.
//
// Without this, all the instruments sound all the time and only the blend
// changes. A band does not work like that: somebody leads, the others sit under
// them, some lay out, and everyone stops when a person starts to play. So:
//   each player BIDS for the next stretch of music (is there room for me, how long
//   have I rested, does my kind of part suit this moment of the journey), the bids
//   make a TURN (who leads, who supports, who rests), and turns are written a few
//   ahead, so the screen can say who is coming before they come.
//   A person at the mic outranks everyone: the lead steps back under them at once,
//   and when their phrase ends one player answers, briefly, then the plan resumes.
//
// It decides only three things, and the app hands them on: how present each
// instrument is in the blend (gain), how busy it plays (dens), and the level of
// the whole band (level: a breath, when everybody rests). No audio is touched here
// and nothing here blocks: tick() is called once a frame on the UI thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

class AgentBand {
public:
    static constexpr int kMax = 6;
    enum Part { Rest = 0, Under = 1, Lead = 2 };
    enum Ask { Free = 0, StayIn = 1, SitOut = 2 };      // what you told this player
    // the same numbers as MagentaSrc::Slot::role
    enum Role { AsItComes = -1, Drone = 0, Pad = 1, Bass = 2, Melody = 3, Texture = 4, Pulse = 5, Bells = 6 };

    struct Player {
        bool here = false;          // there is an instrument on this chair
        int role = AsItComes;
        int ask = Free;
        // what it is doing
        int part = Under;
        float gain = 1.0f, dens = 0.0f;     // handed to the model (gain 0 .. 1, dens added to the instrument's own)
        float rested = 0, played = 0, sinceLed = 60;     // seconds
        const char* why = "";       // in its own words, for the screen
    };
    struct Turn {                   // one stretch of music
        double t0 = 0; float dur = 0;
        int lead = -1;              // -1 nobody
        int part[kMax] = {0};
        bool breath = false;        // everybody rests
        bool asked = false;         // you asked for it
    };

    // ── what you set ──
    bool on = false;
    float turnSec = 20.0f;          // how long a turn is, about (8 .. 60)
    float give = 0.7f;              // how much the band gives way to a person (0 .. 1)
    bool answers = true;            // one player answers when your phrase ends
    bool breaths = true;            // the band may stop for a moment

    // ── what it needs to know, every frame ──
    std::function<float(float)> energy;             // the journey 0 .. 1, this many seconds from now
    std::function<bool(int, float)> inPiece;        // is player i written into the piece, this many seconds from now

    Player p[kMax];
    float level = 1.0f;             // the whole band (0 .. 1)
    float you = 0.0f;               // the person at the mic, as heard (0 .. 1)
    int answering = -1;             // who is answering you right now
    double now = 0;

    const std::vector<Turn>& turns() const { return plan_; }       // [0] is playing, the rest is coming
    bool personLeads() const { return on && person_; }
    int leader() const { return !on || person_ ? -1 : answering >= 0 ? answering : plan_.empty() ? -1 : plan_[0].lead; }
    void reset() { plan_.clear(); person_ = false; answering = -1; ansT_ = 0; phrase_ = 0; quiet_ = 0; level = 1; lastAns_ = -1; sinceBreath_ = 0;
        for (auto& q : p) { q.rested = 0; q.played = 0; q.sinceLed = 60; q.part = Under; q.gain = 1; q.dens = 0; q.why = ""; } }
    // "you take the next one"
    void callLead(int i) { if (i >= 0 && i < kMax && p[i].here) { called_ = i; if (plan_.size() > 1) plan_.resize(1); } }
    int called() const { return called_; }
    // somebody was added, removed, or told something: what was planned after this turn is written again
    void replan() { if (plan_.size() > 1) plan_.resize(1); }

    void tick(float dt, bool playing, float personLevel) {
        dt = std::min(std::max(dt, 0.0f), 0.25f);
        you = personLevel;
        unsigned sig = 1; for (int i = 0; i < kMax; i++) sig = sig * 31u + (p[i].here ? 1u + (unsigned)(p[i].role + 2) * 4u + (unsigned)p[i].ask : 0u);
        if (sig != sig_) { sig_ = sig; replan(); }
        if (!on) { release(dt); plan_.clear(); person_ = false; answering = -1; return; }
        if (!playing) return;                                       // paused: everyone holds where they are
        now += dt;
        listen(dt);
        while (!plan_.empty() && now >= plan_[0].t0 + plan_[0].dur) { if (plan_[0].breath) sinceBreath_ = 0; plan_.erase(plan_.begin()); }
        write();
        play(dt);
    }

private:
    struct Mind { float lead, floor, peak, stamina, rest; };        // likes to lead · keeps the ground · likes it intense (-1 .. 1) · seconds before it tires · seconds before it wants back in
    static Mind mind(int role) {
        switch (role) {
            case Drone:   return {0.25f, 1.0f, -0.4f, 150, 8};
            case Pad:     return {0.45f, 0.6f, -0.1f, 80, 14};
            case Bass:    return {0.35f, 0.8f, 0.3f, 90, 14};
            case Melody:  return {1.0f, 0.0f, 0.2f, 34, 22};
            case Texture: return {0.40f, 0.2f, 0.0f, 50, 20};
            case Pulse:   return {0.55f, 0.1f, 0.9f, 60, 24};
            case Bells:   return {0.70f, 0.0f, -0.3f, 24, 30};
            default:      return {0.60f, 0.3f, 0.0f, 50, 18};
        }
    }
    float rnd() { seed_ = seed_ * 1664525u + 1013904223u; return (float)(seed_ >> 8) / 16777216.0f; }

    void listen(float dt) {
        const bool was = person_;
        // it takes a moment of playing to take the lead, so a cough does not stop the band
        if (you > 0.5f) { quiet_ = 0; heard_ += dt; } else { quiet_ += dt; if (quiet_ > 0.4f) heard_ = 0; }
        if (!person_ && heard_ > 0.35f && give > 0.02f) { person_ = true; phrase_ = 0; answering = -1; }
        if (person_) { phrase_ += dt; if (quiet_ > 1.2f) person_ = false; }
        if (was && !person_ && answers && phrase_ > 3.0f) {         // your phrase is over: one of us says something back
            int best = -1; float bs = 0;
            for (int i = 0; i < kMax; i++) {
                if (!p[i].here || p[i].ask == SitOut || !written(i, 0)) continue;
                const float s = mind(p[i].role).lead * (i == lastAns_ ? 0.45f : 1.0f) + 0.1f * rnd();
                if (s > bs) { bs = s; best = i; }
            }
            if (best >= 0) { answering = lastAns_ = best; ansT_ = std::min(12.0f, std::max(5.0f, phrase_ * 0.7f)); }
        }
        if (answering >= 0) { ansT_ -= dt; if (ansT_ <= 0 || !p[answering].here || p[answering].ask == SitOut) answering = -1; }
    }
    bool written(int i, float ahead) const { return !inPiece || inPiece(i, ahead); }
    float energyAt(float ahead) const { return energy ? std::min(1.0f, std::max(0.0f, energy(ahead))) : 0.5f; }

    // write turns until about four are ahead. What each player will have rested or
    // played by then is carried along, so the plan is one the band can really play.
    void write() {
        if (plan_.size() >= kAhead) return;
        float rested[kMax], played[kMax], led[kMax];
        for (int i = 0; i < kMax; i++) { rested[i] = p[i].rested; played[i] = p[i].played; led[i] = p[i].sinceLed; }
        double t = now; float br = sinceBreath_; int lastLead = -1; bool lastBreath = false;
        auto pass = [&](const Turn& u) {
            const float d = (float)(u.t0 + u.dur - std::max(now, u.t0));
            for (int i = 0; i < kMax; i++) {
                if (u.part[i] == Rest) { rested[i] += d; played[i] = 0; } else { played[i] += d; rested[i] = 0; }
                if (u.lead == i) led[i] = 0; else led[i] += d;
            }
            br = u.breath ? 0 : br + d; t = u.t0 + u.dur; lastLead = u.lead; lastBreath = u.breath;
        };
        for (const Turn& u : plan_) pass(u);
        while (plan_.size() < kAhead) {
            Turn u; u.t0 = t;
            const float ahead = (float)(t - now), base = std::min(60.0f, std::max(8.0f, turnSec));
            const float e = energyAt(ahead + base * 0.5f);
            u.dur = base * (1.25f - 0.5f * e) * (0.85f + 0.3f * rnd());           // a high point moves faster than a low one
            int n = 0; bool can[kMax]; for (int i = 0; i < kMax; i++) { can[i] = p[i].here && p[i].ask != SitOut && written(i, ahead + 1.0f); n += can[i]; }
            // a breath: now and then, before the music climbs or after it has come down
            const float slope = energyAt(ahead + 12) - energyAt(ahead - std::min(ahead, 12.0f));
            if (breaths && n && !lastBreath && !plan_.empty() && called_ < 0 && br > 75 && std::fabs(slope) > 0.06f) { u.breath = true; u.dur = 4.5f; plan_.push_back(u); pass(u); continue; }
            // how many play: the journey's height
            const int voices = n <= 1 ? n : std::min(n, std::max(1, (int)std::lround(1.2f + e * (n - 0.9f))));
            // bids
            float sup[kMax], ld[kMax];
            for (int i = 0; i < kMax; i++) {
                sup[i] = ld[i] = -99; if (!can[i]) continue;
                const Mind m = mind(p[i].role);
                const float fresh = std::min(1.5f, rested[i] / m.rest), tired = std::min(1.5f, played[i] / m.stamina), suits = m.peak * (2 * e - 1);
                sup[i] = m.floor + 0.8f * fresh - 0.9f * tired + 0.5f * suits + 0.25f * rnd() + (p[i].ask == StayIn ? 50.0f : 0.0f);
                ld[i] = m.lead + 0.5f * std::min(2.0f, led[i] / 60.0f) - 0.5f * tired + 0.4f * suits + 0.3f * rnd() - (i == lastLead ? 1.2f : 0.0f);
            }
            if (called_ >= 0) { if (can[called_]) { ld[called_] = 99; u.asked = true; } called_ = -1; }
            if (n) {
                u.lead = (int)(std::max_element(ld, ld + kMax) - ld);
                if (e < 0.12f && !u.asked) u.lead = -1;                             // the very bottom: nobody leads
                int left = voices;
                if (u.lead >= 0) { u.part[u.lead] = Lead; sup[u.lead] = -99; left--; }
                for (;;) {
                    const int b = (int)(std::max_element(sup, sup + kMax) - sup);
                    if (sup[b] < -50 || (left <= 0 && sup[b] < 40)) break;         // somebody told to stay in is over the count
                    u.part[b] = Under; sup[b] = -99; left--;
                }
            }
            plan_.push_back(u); pass(u);
        }
    }

    void play(float dt) {
        const Turn u = plan_.empty() ? Turn() : plan_[0];
        const float g = std::min(1.0f, std::max(0.0f, give));
        // while a person plays, the ground stays (the one who keeps it best) and the rest thin out
        int ground = -1; float gb = -1;
        for (int i = 0; i < kMax; i++) if (p[i].here && p[i].ask != SitOut && written(i, 0)) { const float f = mind(p[i].role).floor + (u.part[i] ? 0.3f : 0); if (f > gb) { gb = f; ground = i; } }
        bool any = false;
        for (int i = 0; i < kMax; i++) {
            Player& q = p[i];
            if (!q.here) { q.gain = 1; q.dens = 0; q.part = Rest; q.rested = 60; q.played = 0; q.why = ""; continue; }
            int part = u.part[i]; float tg, td; const char* why;
            if (part == Lead) { tg = 1.0f; td = 0.15f; why = u.asked ? "leading: you asked" : "leading"; }
            else if (part == Under && u.lead < 0) { tg = 0.42f; td = 0; why = "playing quietly together"; }      // nobody to make room for: asked to play little as well, the music stops
            else if (part == Under) { tg = 0.42f; td = -0.30f; why = "under the lead"; }
            else { tg = 0; td = -0.5f; why = u.breath ? "taking a breath" : "resting"; }
            if (person_) {
                if (part == Lead) part = Under;
                const float h = i == ground ? 0.42f : 0.12f;                    // where it goes when it gives way fully
                if (tg > h || i == ground) tg += (h - tg) * g;
                td = std::min(td, -0.35f - 0.35f * g);
                if (i == ground) part = Under;
                why = i == ground ? "holding the ground for you" : part == Rest ? "resting, listening to you" : "making room for you";
            } else if (answering == i) { part = Lead; tg = 1.0f; td = 0.0f; why = "answering you"; }
            else if (answering >= 0) { if (part == Lead) part = Under; tg = std::min(tg, 0.35f); if (part) why = "under the answer"; }
            if (q.ask == SitOut) { part = Rest; tg = 0; why = "sitting out: you asked"; }
            else if (q.ask == StayIn && part == Rest && !u.breath) { part = Under; tg = std::max(tg, 0.42f); why = "staying in: you asked"; }
            if (part == Rest && !u.breath) q.rested += dt; else if (part != Rest) q.rested = 0;
            if (part == Rest) q.played = 0; else q.played += dt;
            q.sinceLed = part == Lead ? 0 : q.sinceLed + dt;
            q.part = part; q.why = why;
            // giving way is quick; coming in and going out is how a player does it, over a few seconds
            const float tau = person_ && tg < q.gain ? 0.5f : tg > q.gain ? (answering == i ? 0.7f : 1.8f) : 2.2f;
            q.gain += (tg - q.gain) * (1.0f - std::exp(-dt / tau));
            q.dens += (td - q.dens) * (1.0f - std::exp(-dt / 1.5f));
            if (part != Rest) any = true;
        }
        // the blend is always shared out to a whole, so when all rest it is the band's level that goes
        sinceBreath_ += dt;
        const float lv = any ? 1.0f : 0.0f;
        level += (lv - level) * (1.0f - std::exp(-dt / (lv < level ? 0.9f : 1.2f)));
    }
    void release(float dt) {
        const float k = 1.0f - std::exp(-dt / 1.5f);
        for (auto& q : p) { q.gain += (1 - q.gain) * k; q.dens += (0 - q.dens) * k; q.part = Under; q.why = ""; }
        level += (1 - level) * k;
    }

    static constexpr size_t kAhead = 5;
    std::vector<Turn> plan_;
    bool person_ = false;
    float heard_ = 0, quiet_ = 9, phrase_ = 0, ansT_ = 0, sinceBreath_ = 0;
    int lastAns_ = -1, called_ = -1;
    unsigned seed_ = 20261222u, sig_ = 0;
};
