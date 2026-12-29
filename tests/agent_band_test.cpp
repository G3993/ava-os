// c++ -std=c++17 -I src tests/agent_band_test.cpp -o /tmp/abt && /tmp/abt
#include "agent_band.h"
#include <cstring>
static int bad = 0;
#define CHECK(c, ...) do { const bool ok_ = (c); if (!ok_) bad++; printf("%s  ", ok_ ? "pass" : "FAIL"); printf(__VA_ARGS__); printf("\n"); } while (0)
static void seat(AgentBand& b) { const int r[5] = {0, 1, 2, 3, 6}; for (int i = 0; i < 5; i++) { b.p[i].here = true; b.p[i].role = r[i]; } b.on = true; }
int main() {
    const float dt = 1 / 60.0f; const float len = 900;
    {   // ten minutes alone
        AgentBand b; seat(b); double T = 0;
        auto curve = [&](float t) { return 0.5f - 0.5f * std::cos(6.2831853f * t / len); };
        b.energy = [&](float a) { return curve((float)T + a); };
        float led[6] = {0}, in[6] = {0}, lo = 0, hi = 0, silent = 0; int nlo = 0, nhi = 0, two = 0, turns = 0, same = 0, surprise = 0, prev = -2; bool nan = false; double seen = -1; AgentBand::Turn promised; bool have = false; float jump = 0;
        for (; T < len; T += dt) {
            float g0[6]; for (int i = 0; i < 6; i++) g0[i] = b.p[i].gain;
            b.tick(dt, true, 0);
            for (int i = 0; i < 5; i++) jump = std::max(jump, std::fabs(b.p[i].gain - g0[i]));
            int l = 0, v = 0; for (int i = 0; i < 5; i++) { l += b.p[i].part == 2; v += b.p[i].part > 0; if (b.p[i].part == 2) led[i] += dt; if (b.p[i].part) in[i] += dt; nan |= !std::isfinite(b.p[i].gain); }
            two += l > 1; const float e = curve((float)T);
            if (e < 0.2f) { lo += v; nlo++; } if (e > 0.8f) { hi += v; nhi++; }
            if (b.level < 0.1f) silent += dt;
            const auto& u = b.turns()[0];
            if (u.t0 != seen) { turns++; if (u.lead >= 0 && u.lead == prev) same++; prev = u.lead; if (have && (promised.t0 != u.t0 || memcmp(promised.part, u.part, sizeof u.part))) surprise++; seen = u.t0; }
            promised = b.turns()[1]; have = true;
        }
        printf("      seconds leading: drone %.0f pad %.0f bass %.0f melody %.0f bells %.0f; in: %.0f %.0f %.0f %.0f %.0f; silent %.0f s; %d turns\n", led[0], led[1], led[2], led[3], led[4], in[0], in[1], in[2], in[3], in[4], silent, turns);
        CHECK(!nan && !two, "never two leaders, numbers finite");
        CHECK(lo / nlo + 1.5f < hi / nhi, "more play at the top (%.1f) than the bottom (%.1f)", hi / nhi, lo / nlo);
        CHECK(same == 0, "nobody leads two turns running (%d)", same);
        CHECK(surprise == 0, "what the screen said was next is what came (%d surprises)", surprise);
        bool all = true, rest = true; for (int i = 0; i < 5; i++) { all &= led[i] > 5; rest &= in[i] < len * 0.97f; }
        CHECK(all, "everybody gets to lead"); CHECK(rest, "everybody rests");
        CHECK(silent > 2 && silent < 45, "there is some silence, not much (%.0f s)", silent);
        CHECK(jump < 0.03f, "no jump in a gain (most in a frame %.3f)", jump);
    }
    {   // a person: 8 s of playing, rest, then back in during the answer
        AgentBand b; seat(b); b.energy = [](float) { return 0.8f; };
        auto run = [&](float s, float y) { for (float t = 0; t < s; t += dt) b.tick(dt, true, y); };
        run(30, 0); run(0.2f, 1); CHECK(!b.personLeads(), "a cough does not stop the band"); run(1, 0);
        run(2.5f, 1); int l = 0, loud = 0; for (int i = 0; i < 5; i++) { l += b.p[i].part == 2; loud += b.p[i].gain > 0.55f; }
        CHECK(b.personLeads() && !l && !loud, "2.5 s in: the person leads, nobody is above support");
        float keep = 0; for (int i = 0; i < 5; i++) keep = std::max(keep, b.p[i].gain); CHECK(keep > 0.25f && b.level > 0.9f, "the ground is still there (%.2f)", keep);
        run(6, 1); run(2.5f, 0); const int a = b.answering; CHECK(a >= 0 && b.p[a].part == 2, "phrase over: player %d answers", a);
        run(1, 1); CHECK(b.answering < 0 && b.personLeads(), "the person comes back in: the answer stops");
        run(5, 1); run(2.0f, 0); CHECK(b.answering >= 0 && b.answering != a, "somebody else answers next (%d)", b.answering);
        run(14, 0); CHECK(b.answering < 0 && b.leader() >= 0, "then the plan goes on");
        b.give = 0; run(3, 1); CHECK(!b.personLeads(), "GIVE at zero: the band plays on");
    }
    {   // what you ask for, and who comes and goes
        AgentBand b; seat(b); b.energy = [](float) { return 0.1f; };
        for (int i = 0; i < 60; i++) b.tick(dt, true, 0);
        b.callLead(3); b.tick(dt, true, 0); CHECK(b.turns()[1].lead == 3 && b.turns()[1].asked, "called: the melody has the next turn");
        b.p[0].ask = AgentBand::SitOut; b.p[4].ask = AgentBand::StayIn; bool ok = true, stay = true; for (int i = 0; i < 9000; i++) { b.tick(dt, true, 0); ok &= b.p[0].part == 0; if (!b.turns()[0].breath && !b.p[4].part) stay = false; }
        CHECK(ok && b.p[0].gain < 0.01f, "sit out: silent"); CHECK(stay, "stay in: always there");
        b.p[3].here = false; b.tick(dt, true, 0); bool gone = true; for (size_t i = 1; i < b.turns().size(); i++) gone &= b.turns()[i].part[3] == 0; CHECK(gone, "a player who left is in no turn to come");
        for (int i = 0; i < 6; i++) b.p[i].here = false; for (int i = 0; i < 6000; i++) b.tick(dt, true, 0.9f * (i % 2)); CHECK(std::isfinite(b.level), "an empty band does not crash");
        b.on = false; for (int i = 0; i < 1200; i++) b.tick(dt, true, 0); CHECK(b.p[1].gain > 0.99f && b.level > 0.99f && std::fabs(b.p[1].dens) < 0.01f, "off: everything as it was without a band");
        AgentBand c; c.on = true; c.p[1].here = true; for (int i = 0; i < 30000; i++) c.tick(dt, true, 0); CHECK(c.p[1].gain > 0.9f, "a band of one simply plays (%.2f)", c.p[1].gain);
    }
    printf("%s\n", bad ? "FAILED" : "ALL PASS"); return bad ? 1 : 0;
}
