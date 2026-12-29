// Shared output mixer for every backend (CoreAudio on macOS, miniaudio on
// Windows): routing, solo, second sends, thermal guard, channel-finder ping
// and per-channel meters. Backends only pull the tapped stereo, run the
// engine, and hand the interleaved device buffer here.
#include "channel_feel.h"
#include "audio_out.h"
#include "omni_synth.h"
#include "orbit_synth.h"
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>

void mixOutputBlock(OutputUnit* self, Engine* eng, const float* L, const float* R,
                    float* const* vib, const float* const* vibR, float* dst, int n, int ch) {
    float vol = eng->params.masterVolume.load();
    bool monitor = eng->params.monitorVibOnStereo.load() != 0;
    const bool transducer = eng->params.transducerOnStereo.load() != 0;
    // AVA plays the music only when it has taken it over (muted tap); in
    // listen mode the music is already coming out of the speakers untouched
    // (an authored stem set brings its own music track: that always plays)
    const bool takeOver = (self->tapMutesSource && eng->params.takeOver.load() != 0)
                          || (self->player && self->player->active())
                          || (self->bed && self->bed->running())
                          || self->genLive.load(std::memory_order_relaxed);
    // transport: paused = the bed is still, the music keeps playing
    // momentum, over everything: when the music is building (its energy over the
    // last second or two stands above its longer run) the whole bed leans in a
    // little; when it is easing off, the bed backs away. Slow and small: at most
    // a few tenths either way.
    const float* kL = self->keyL_ ? self->keyL_ : L; const float* kR = self->keyR_ ? self->keyR_ : R;   // the music as the engine hears it, live input included
    float momGain = 1.0f;
    {
        double e = 0;
        for (int i = 0; i < n; i++) e += (double)kL[i] * kL[i] + (double)kR[i] * kR[i];
        const float eb = (float)(e / std::max(1, n)), dt = (float)n / 48000.0f;
        // silence is not "easing off", and a track starting is not "building": while
        // nothing plays the measure holds still and the lean eases back to neutral,
        // and for the first seconds of music the long run keeps pace with the short one
        const bool quiet = eb < 1e-7f;
        if (quiet) self->momQuiet_ += dt;
        else {
            if (self->momQuiet_ > 1.0f) { self->momWarm_ = 4.0f; self->momFast_ = self->momSlow_ = eb; }
            self->momQuiet_ = 0.0f;
            self->momWarm_ = std::max(0.0f, self->momWarm_ - dt);
            self->momFast_ += (eb - self->momFast_) * std::min(1.0f, dt / 1.5f);
            self->momSlow_ += (eb - self->momSlow_) * std::min(1.0f, dt / (self->momWarm_ > 0.0f ? 1.5f : 10.0f));
        }
        float m = quiet ? 0.0f : 0.5f * std::log2((self->momFast_ + 1e-7f) / (self->momSlow_ + 1e-7f));   // +1 = four times the energy
        m = std::max(-1.0f, std::min(1.0f, m));
        self->momM_ += (m - self->momM_) * std::min(1.0f, dt / 1.0f);
        self->momentumNow.store(self->momM_, std::memory_order_relaxed);
        momGain = 1.0f + 0.35f * std::min(1.0f, std::max(0.0f, eng->params.momentum.load())) * self->momM_;
    }
    const float vibG = eng->params.vibOn.load() ? momGain : 0.0f;
    const float clubAmt = std::min(1.0f, std::max(0.0f, eng->params.club.load()));
    const float clubSm = std::min(1.0f, std::max(0.0f, eng->params.clubSmooth.load()));
    const float clubAtk = 0.008f + 0.12f * clubSm, clubDec = 0.12f + 0.55f * clubSm;   // rise 8 -> 128 ms, fall 120 -> 670 ms
    const float clubSweep = 38.0f * (1.0f - clubSm) * (1.0f - clubSm);   // the kick-drum pitch drop: gone as Smooth comes up
    const float clubLead = 0.001f * std::min(250.0f, std::max(-1.0f, eng->params.clubLeadMs.load()));
    const float punchAmt = std::min(1.0f, std::max(0.0f, eng->params.punch.load()));
    const float* monL = self->monL_;
    const float* monR = self->monR_;
    const float* cueL = self->cueL_;
    const float* cueR = self->cueR_;
    const int cueC = self->cueChanL.load(std::memory_order_relaxed);

    // Routing: music pair + surround pair + per-zone channels, all on the
    // chosen device. On a plain stereo device (≤2ch) fall back to a vibration
    // monitor mix instead of doubling the music that's usually audible there.
    int musicL = eng->params.musicChanL.load();
    float musicG = eng->params.musicGain.load();
    int surrL = eng->params.surrChanL.load();
    const int monoMask = eng->params.monoMask.load();
    float surrG = eng->params.surrGain.load();
    float surrW = eng->params.surrWidth.load();
    int zc[NZONES], zc2[NZONES];
    float zt[NZONES];
    const float* vR[NZONES];
    for (int z = 0; z < NZONES; z++) vR[z] = vibR ? vibR[z] : nullptr;
    int solo = eng->params.soloZone.load();
    for (int z = 0; z < NZONES; z++) {
        zc[z] = eng->params.zoneChan[z].load();
        zc2[z] = eng->params.zoneChan2[z].load();
        zt[z] = (solo >= 0 && z != solo) ? 0.0f : eng->params.zoneTrim[z].load();
    }

    // block peak per device channel, decayed into chanPeak for the monitor
    auto captureMeters = [&]() {
        for (int c = 0; c < ch && c < OutputUnit::kMaxCh; c++) {
            float pk = 0;
            for (int i = 0; i < n; i++) {
                float a = std::fabs(dst[(size_t)i * ch + c]);
                if (a > pk) pk = a;
            }
            float prev = self->chanPeak[c].load(std::memory_order_relaxed) * 0.92f;
            self->chanPeak[c].store(pk > prev ? pk : prev, std::memory_order_relaxed);
        }
    };

    std::memset(dst, 0, (size_t)n * ch * sizeof(float));
    // AVA Circle: 8 transducers = inner layer (FEET+ROOT+BELLY) and outer layer
    // (HEART+HEAD), each on four quadrants; the orbit leans the level round them
    const bool circle = eng->params.bedType.load() == 1 && ch > 2;
    int cc[8]; float cg[8];
    // per device channel: the inner and the outer layer's send. Transducers that
    // share a channel (a pair on one amp channel) are one send, not a sum.
    // The bed has two halves as well as two layers: half A is the top and left
    // quarters, half B the right and bottom ones (the 4-channel map: Ch1 outer A,
    // Ch2 inner A, Ch3 inner B, Ch4 outer B). Sends: [inner A, outer A, inner B, outer B].
    float cSend[OutputUnit::kMaxCh][4] = {{0}};
    bool cUsed[OutputUnit::kMaxCh] = {false};
    const int circMode = eng->params.engineMode.load();
    float sideG[2] = {1.0f, 1.0f};
    if (circle) {
        float depth = eng->params.circOrbitDepth.load();
        self->circPhase_ += 6.2831853f * eng->params.circOrbitHz.load() * (float)n / 48000.0f;
        if (self->circPhase_ > 6.2831853f) self->circPhase_ -= 6.2831853f;
        for (int k = 0; k < 8; k++) {
            cc[k] = eng->params.circChan[k].load();
            float lean = 0.5f + 0.5f * std::cos(self->circPhase_ - 1.5707963f * (float)(k & 3));
            cg[k] = eng->params.circTrim[k].load() * (1.0f - depth * (1.0f - lean));
        }
        for (int k = 0; k < 8; k++)
            if (cc[k] >= 0 && cc[k] < ch && cc[k] < OutputUnit::kMaxCh) {
                const int q4 = k & 3, half = (q4 == 0 || q4 == 3) ? 0 : 1;      // top, left = A · right, bottom = B
                float& g = cSend[cc[k]][half * 2 + (k < 4 ? 0 : 1)];
                if (cg[k] > g) g = cg[k];
                cUsed[cc[k]] = true;
            }
        if (circMode == 4) {
            // SPATIAL: the halves follow the stereo image. Where the music leans,
            // that half of the bed carries more of it (equal power, slowly).
            double eL = 1e-9, eR = 1e-9;
            for (int i = 0; i < n; i++) { eL += (double)L[i] * L[i]; eR += (double)R[i] * R[i]; }
            float bal = (float)(eL / (eL + eR));                                    // 0.5 = centred
            if (eL + eR < 1e-6) bal = 0.5f;
            self->circBal_ += (bal - self->circBal_) * std::min(1.0f, (float)n / (0.25f * 48000.0f));
            float b = 0.5f + (self->circBal_ - 0.5f) * 1.6f; b = std::min(0.92f, std::max(0.08f, b));
            sideG[0] = std::sqrt(2.0f * b); sideG[1] = std::sqrt(2.0f * (1.0f - b));
        }
        for (int z = 0; z < NZONES; z++) { zc[z] = -1; zc2[z] = -1; }   // the octagon's rings are not wired on this bed
    }
    // a ring or mono speaker routed onto a stereo device's own channels (an
    // amp + transducer on the headphone jack) makes it a real bed output:
    // routing, trims, solo, TEST and PING apply as on an interface
    bool routedHere = false;
    for (int z = 0; z < NZONES; z++)
        routedHere |= (zc[z] >= 0 && zc[z] < ch) || (zc2[z] >= 0 && zc2[z] < ch);
    routedHere |= (monoMask & ((1 << std::min(ch, 31)) - 1)) != 0;
    if (ch <= 2 && !routedHere) {
        // Plain stereo device (laptop, headphones, a DJ's built-in output):
        // this is what every download runs on. When the tap has muted the
        // source apps we ARE the speakers, so the music passes through at
        // unity (already delayed by the sync look-ahead); the vibration bus
        // rides underneath as an audible monitor so the bed can be heard
        // pumping even without transducers.
        float mg = takeOver ? musicG : 0.0f;
        for (int i = 0; i < n; i++) {
            // audible bed on small speakers: the rings live at 10-80 Hz, which
            // a laptop cannot reproduce, so the monitor is gently saturated —
            // the harmonics (80-240 Hz) carry the same rhythm where you can hear it
            float m = 0.5f * (vib[HEART][i] + vib[BELLY][i] + vib[ROOT][i] + vib[FEET][i]);
            float v = monitor ? vibG * 0.8f * std::tanh(2.2f * m) : 0.0f;
            if (transducer) {   // an amp + transducer on this output: the whole bed, clean, with trims and solo
                v = 0.0f;
                for (int z = 0; z < NZONES; z++) v += zt[z] * vib[z][i];
                v *= vibG;
            }
            dst[i * ch] = vol * (mg * L[i] + v);
            if (ch > 1) dst[i * ch + 1] = vol * (mg * R[i] + v);
            // the mic as heard follows the master like everything else
            if (monL) {
                if (ch > 1) { dst[i * ch] += vol * monL[i]; dst[i * ch + 1] += vol * monR[i]; }
                else dst[i] += vol * 0.5f * (monL[i] + monR[i]);
            }
        }
        // same limiter as the multichannel path
        const float ceil = 0.98f, aRel = 1.0f / (0.15f * 48000.0f);
        for (int c = 0; c < ch; c++) {
            float g = self->limG_[c], minG = 1.0f;
            for (int i = 0; i < n; i++) {
                float& v = dst[(size_t)i * ch + c];
                float a = std::fabs(v), tg = a > ceil ? ceil / a : 1.0f;
                if (tg < g) g = tg; else g += (1.0f - g) * aRel;
                v *= g; if (g < minG) minG = g;
            }
            self->limG_[c] = g;
            self->chanLimRed[c].store(1.0f - minG, std::memory_order_relaxed);
        }
        captureMeters();
        return;
    }
    for (int i = 0; i < n; i++) {
        float* f = dst + (size_t)i * ch;
        if (monL && musicL >= 0 && musicL < ch) {
            f[musicL] += vol * monL[i];
            if (musicL + 1 < ch) f[musicL + 1] += vol * monR[i];
        }
        // listening: the Mac already plays on ch 1-2 itself; a music pair moved
        // anywhere else (speakers on another output) gets AVA's copy
        if ((takeOver || musicL > 0) && musicL >= 0 && musicL < ch) {
            f[musicL] += vol * musicG * L[i];
            if (musicL + 1 < ch) f[musicL + 1] += vol * musicG * R[i];
        }
        // the cue pair (headphones): the generated music before it reaches the room, at its own level
        if (cueL && cueC >= 0 && cueC < ch) {
            f[cueC] += cueL[i];
            if (cueC + 1 < ch) f[cueC + 1] += cueR[i];
        }
        if (monoMask) {   // single speakers (a TS cable in a headphone jack): music summed to mono
            float mono = vol * musicG * 0.5f * (L[i] + R[i]);
            for (int c = 0; c < ch && c < 32; c++) if (monoMask & (1 << c)) f[c] += mono;
        }
        if (surrL >= 0 && surrL < ch) {   // AVA-only pair: plays while listening too
            // mid/side width control: 0 = mono fill, 1 = full stereo image
            float mid = 0.5f * (L[i] + R[i]);
            float side = 0.5f * (L[i] - R[i]) * surrW;
            f[surrL] += vol * surrG * (mid + side);
            if (surrL + 1 < ch) f[surrL + 1] += vol * surrG * (mid - side);
        }
        if (circle) {
            float in = vibG * (zt[FEET] * vib[FEET][i] + zt[ROOT] * vib[ROOT][i] + zt[BELLY] * vib[BELLY][i]);
            float out = vibG * (zt[HEART] * vib[HEART][i] + zt[HEAD] * vib[HEAD][i]);
            // club: bump, bump, bump. The music's kick band (35-130 Hz) is watched for
            // hits: a sudden rise over its own last third of a second. Each hit fires
            // a short hard thump (a sine falling 80 -> 45 Hz, ~90 ms) on the whole bed,
            // the bass line rides under it, and the melodic movement steps back.
            float clubAdd = 0.0f, clubLayer = 1.0f;
            if (clubAmt > 0.001f) {
                const float cm = 0.5f * (kL[i] + kR[i]);
                self->clubHp_ += (cm - self->clubHp_) * 0.0046f;
                const float hp = cm - self->clubHp_;
                self->clubLp1_ += (hp - self->clubLp1_) * 0.0169f; self->clubLp2_ += (self->clubLp1_ - self->clubLp2_) * 0.0169f;
                const float b = self->clubLp2_, ab = std::fabs(b);
                self->clubFast_ += (ab - self->clubFast_) * (ab > self->clubFast_ ? 0.0104f : 0.00035f);   // 2 ms up, 60 ms down
                self->clubSlow_ += (self->clubFast_ - self->clubSlow_) * 0.00007f;                          // 300 ms
                self->clubMax_ = std::max(self->clubFast_, self->clubMax_ * 0.999996f);                      // the loudest lately (~5 s)
                // a pulse starts: the phase and level carry on from wherever they are, so it never clicks
                auto fire = [&](float vel, float atk) { self->thT_ = 0; self->thFrom_ = self->thEnv_; self->thVel_ = vel; self->thAtk_ = atk; };
                self->clubClk_++;
                const bool predict = clubLead >= 0.0f;
                const bool locked = predict && self->clubConf_ >= 3 && self->clubP_ > 0.0f;
                bool hit = false;
                if (self->clubRefr_ > 0) self->clubRefr_--;
                else if (self->clubFast_ > 0.006f && self->clubFast_ > 1.5f * self->clubSlow_ && self->clubFast_ > 0.3f * self->clubMax_) {   // a real hit, not the room's murmur
                    hit = true; self->clubRefr_ = 7200;                                                      // 150 ms: no double hits
                    self->clubHits.fetch_add(1, std::memory_order_relaxed);
                }
                if (hit) {
                    const float vel = std::min(1.0f, std::max(0.3f, 1.4f * self->clubFast_ / self->clubMax_));   // a soft hit is a soft pulse, a hard one hard
                    if (locked) {
                        // on the beat (within an eighth of it): confirm, and nudge the tempo. Anything else is off-beat bass: ignored.
                        const float err = (float)(self->clubClk_ - self->clubBeat_) - self->clubP_;
                        if (std::fabs(err) < 0.125f * self->clubP_) {
                            self->clubP_ += 0.15f * err; self->clubBeat_ = self->clubClk_; self->clubFired_ = false;
                            self->clubConf_ = std::min(8, self->clubConf_ + 1);
                            self->clubVel_ += 0.3f * (vel - self->clubVel_);
                        }
                    } else {
                        const float iv = (float)(self->clubClk_ - self->clubLastHit_);
                        bool onBeat = true;
                        if (self->clubConf_ >= 3 && self->clubP_ > 0.0f) {
                            // the tempo is known: a hit one or two beats after the last is on the beat.
                            // One in between (a bass note, a ghost kick) only gets a light touch, so
                            // nothing lands as a random hard knock.
                            const float r = iv / self->clubP_, k = std::round(r);
                            if (k >= 1.0f && k <= 2.0f && std::fabs(r - k) < 0.12f) {
                                self->clubP_ += 0.2f * (iv / k - self->clubP_); self->clubConf_ = std::min(8, self->clubConf_ + 1);
                                self->clubLastHit_ = self->clubClk_;
                            } else if (r > 2.3f) { self->clubConf_ = 0; self->clubLastHit_ = self->clubClk_; }   // the beat is gone: listen afresh
                            else onBeat = false;
                        } else {
                            if (iv > 0.3f * 48000.0f && iv < 0.75f * 48000.0f) {                                // 80 to 200 beats a minute
                                if (self->clubP_ > 0.0f && std::fabs(iv - self->clubP_) < 0.1f * self->clubP_) { self->clubP_ += 0.3f * (iv - self->clubP_); self->clubConf_++; }
                                else { self->clubP_ = iv; self->clubConf_ = 1; }
                            } else if (iv >= 0.75f * 48000.0f) self->clubConf_ = 0;
                            self->clubLastHit_ = self->clubClk_;
                        }
                        self->clubBeat_ = self->clubClk_; self->clubFired_ = false;
                        if (onBeat) self->clubVel_ += 0.6f * (vel - self->clubVel_);                          // strength moves smoothly from beat to beat
                        if (onBeat || 0.4f * vel > self->thEnv_)                                              // a light touch never cuts a pulse still ringing
                            fire(onBeat ? self->clubVel_ : 0.4f * vel, std::min(clubAtk, onBeat ? 0.035f : 0.06f));   // live: answer the hit at once, eased in
                    }
                }
                if (predict && self->clubConf_ >= 3 && self->clubP_ > 0.0f) {
                    const float next = (float)(self->clubClk_ - self->clubBeat_) - self->clubP_;               // < 0: the next beat is still ahead
                    const float lead = std::min(0.45f * self->clubP_, (clubAtk + clubLead) * 48000.0f);
                    if (!self->clubFired_ && next >= -lead) { fire(self->clubVel_, clubAtk); self->clubFired_ = true; }
                    if (next > 0.125f * self->clubP_) {                                                        // the beat passed with no kick: keep time, trust it a little less
                        self->clubBeat_ += (long long)self->clubP_; self->clubFired_ = false;
                        if (--self->clubConf_ < 2) { self->clubConf_ = 0; self->clubLastHit_ = self->clubClk_ - 48000; }
                    }
                }
                // the thump: soft or hard by the Smooth control (rise 8 -> 128 ms, fall
                // 120 -> 670 ms, starting note 80 -> 50 Hz settling at 42).
                float sweep = 0.0f;
                if (self->thT_ >= 0) {
                    const float t = self->thT_ / 48000.0f;
                    // ease in, ease out: an S-curve up from wherever the bed was, an S-curve back down to still
                    const float atk = self->thAtk_;
                    if (t < atk) self->thEnv_ = self->thFrom_ + (self->thVel_ - self->thFrom_) * 0.5f * (1.0f - std::cos(3.14159265f * t / atk));
                    else if (t < atk + clubDec) self->thEnv_ = self->thVel_ * 0.5f * (1.0f + std::cos(3.14159265f * (t - atk) / clubDec));
                    else self->thEnv_ = 0.0f;
                    sweep = clubSweep * std::exp(-t / 0.04f);
                    if (++self->thT_ > 96000 || t >= atk + clubDec) { self->thT_ = -1; self->thEnv_ = 0.0f; }
                }
                // live: under the pulses the bed also rides the bass itself. How far the
                // kick band stands above a quarter of its recent loudest sets the level,
                // so a bass note, a roll or a build is felt as it happens, and a gap in
                // the music is a gap on the bed. The room's murmur moves nothing.
                {
                    const float want = self->clubFast_ > 0.006f ? std::min(1.0f, std::max(0.0f, (self->clubFast_ / std::max(self->clubMax_, 1e-4f) - 0.25f) / 0.75f)) : 0.0f;
                    self->clubFol_ += (want - self->clubFol_) * (want > self->clubFol_ ? 0.0014f : 0.00017f);   // 15 ms up, 120 ms down
                }
                const float amp = std::max(self->thEnv_, 0.6f * self->clubFol_);
                self->thPh_ += 6.2831853f * (42.0f + sweep) / 48000.0f;
                if (self->thPh_ > 6.2831853f) self->thPh_ -= 6.2831853f;
                const float th = amp * std::sin(self->thPh_);
                // the melodic movement only speaks inside the pulses
                const float hitEnv = std::min(1.0f, amp);
                clubLayer = (1.0f - clubAmt) + clubAmt * 0.5f * hitEnv;
                clubAdd = clubAmt * 0.95f * th;
                in *= clubLayer; out *= clubLayer;
            }
            // punch: the bed follows the beat. Its level right now is weighed against
            // its own last couple of seconds: a hit stands above that and is pushed
            // up a little, the space between hits falls below it and drops away.
            float pg = 1.0f;
            if (punchAmt > 0.001f) {
                const float lev = std::fabs(in) + std::fabs(out);
                self->punFast_ += (lev - self->punFast_) * (lev > self->punFast_ ? 0.0069f : 0.00023f);   // 3 ms up, 90 ms down
                self->punSlow_ += (self->punFast_ - self->punSlow_) * 0.0000104f;                          // 2 s
                const float r = (self->punFast_ + 1e-5f) / (self->punSlow_ + 1e-5f);
                const float want = std::min(1.5f, std::max(0.12f, std::pow(r, 1.6f * punchAmt)));
                self->punG_ += (want - self->punG_) * 0.0042f;                                               // 5 ms
                pg = self->punG_;
                in *= pg; out *= pg;
            }
            float s4[4] = {in * sideG[0], out * sideG[0], in * sideG[1], out * sideG[1]};
            if (circMode == 3) {
                // STEREO: the song's left on half A, its right on half B, on both
                // layers (the engine puts left on HEAD + BELLY, right on HEART + ROOT,
                // and the centre on the side chosen)
                const int sc = eng->params.stereoCenter.load();
                float l = zt[HEAD] * vib[HEAD][i] + zt[BELLY] * vib[BELLY][i], r = zt[HEART] * vib[HEART][i] + zt[ROOT] * vib[ROOT][i];
                (sc == 0 ? l : r) += zt[FEET] * vib[FEET][i];
                l *= clubLayer; r *= clubLayer;
                s4[0] = vibG * pg * l; s4[1] = vibG * pg * 0.85f * l; s4[2] = vibG * pg * r; s4[3] = vibG * pg * 0.85f * r;
            }
            if (clubAdd != 0.0f) for (int k = 0; k < 4; k++) s4[k] += vibG * clubAdd;
            for (int c = 0; c < ch && c < OutputUnit::kMaxCh; c++)
                if (cUsed[c]) f[c] += vol * (cSend[c][0] * s4[0] + cSend[c][1] * s4[1] + cSend[c][2] * s4[2] + cSend[c][3] * s4[3]);
        }
        for (int z = 0; z < NZONES; z++) {
            if (zc[z] >= 0 && zc[z] < ch) f[zc[z]] += vol * vibG * zt[z] * vib[z][i];
            // second send: the same signal, or in STEREO mode the right side
            if (zc2[z] >= 0 && zc2[z] < ch) f[zc2[z]] += vol * vibG * zt[z] * (vR[z] ? vR[z][i] : vib[z][i]);
        }
    }
    self->clubNow.store(self->thEnv_, std::memory_order_relaxed);
    self->clubBpm.store(self->clubConf_ >= 3 && self->clubP_ > 0.0f ? 60.0f * 48000.0f / self->clubP_ : 0.0f, std::memory_order_relaxed);
    self->punchNow.store(self->punG_, std::memory_order_relaxed);
    // thermal guard on zone channels: integrate output power over ~45 s and,
    // past the RMS budget, ease the channel down (2 s slew) until it cools
    {
        float lim = eng->params.thermalLimit.load();
        bool zoneCh[OutputUnit::kMaxCh] = {false};
        for (int z = 0; z < NZONES; z++) {
            if (zc[z] >= 0 && zc[z] < OutputUnit::kMaxCh) zoneCh[zc[z]] = true;
            if (zc2[z] >= 0 && zc2[z] < OutputUnit::kMaxCh) zoneCh[zc2[z]] = true;
        }
        if (circle) for (int k = 0; k < 8; k++) if (cc[k] >= 0 && cc[k] < OutputUnit::kMaxCh) zoneCh[cc[k]] = true;
        const float aHeat = 1.0f / (45.0f * 48000.0f);
        const float aG = 1.0f / (2.0f * 48000.0f);
        const float budget = lim * lim;
        for (int c = 0; c < ch && c < OutputUnit::kMaxCh; c++) {
            if (!zoneCh[c]) { self->chanHeat[c].store(0, std::memory_order_relaxed); continue; }
            float ms = self->heatMs_[c], g = self->thermG_[c];
            for (int i = 0; i < n; i++) {
                float& v = dst[(size_t)i * ch + c];
                ms += (v * v - ms) * aHeat; // demand (pre-gain) power, so the cap is exact
                float tg = 1.0f;
                if (lim > 0.0f && ms > budget) tg = std::max(0.2f, std::sqrt(budget / ms));
                g += (tg - g) * aG;
                v *= g;
            }
            self->heatMs_[c] = ms;
            self->thermG_[c] = g;
            self->chanHeat[c].store(budget > 0 ? ms / budget : 0, std::memory_order_relaxed);
            self->chanThermGain[c].store(g, std::memory_order_relaxed);
        }
    }
    // channel-finder burst: 55 Hz sine with 30 ms fades on one raw channel
    {
        int pc = self->pingChan.load(std::memory_order_relaxed);
        int left = self->pingLeft_.load(std::memory_order_relaxed);
        if (pc >= 0 && pc < ch && left > 0) {
            const int total = 43200, fade = 1440;
            for (int i = 0; i < n && left > 0; i++, left--) {
                int done = total - left;
                float env = std::min(1.0f, std::min(done, left) / (float)fade);
                dst[(size_t)i * ch + pc] += 0.7f * env * std::sin(self->pingPhase_);
                self->pingPhase_ += 2.0f * 3.14159265f * 55.0f / 48000.0f;
                if (self->pingPhase_ > 6.2831853f) self->pingPhase_ -= 6.2831853f;
            }
            self->pingLeft_.store(left, std::memory_order_relaxed);
            if (left <= 0) self->pingChan.store(-1, std::memory_order_relaxed);
        } else if (pc >= 0 && left <= 0) {
            self->pingChan.store(-1, std::memory_order_relaxed);
        }
    }
    // remote tones: one steady sine per device channel, eased in and out
    for (int c = 0; c < ch && c < OutputUnit::kMaxCh; c++) {
        int left = self->toneLeft[c].load(std::memory_order_relaxed);
        float env = self->toneEnv_[c];
        if (left <= 0 && env < 1e-4f) { self->toneEnv_[c] = 0; continue; }
        const float w = 2.0f * 3.14159265f * self->toneHz[c].load(std::memory_order_relaxed) / 48000.0f;
        float ph = self->tonePh_[c];
        const int start = left;
        for (int i = 0; i < n; i++) {
            const float target = left > 0 ? std::min(1.0f, left / 1440.0f) : 0.0f;
            env += (target - env) * 0.004f;
            dst[(size_t)i * ch + c] += 0.6f * env * std::sin(ph);
            ph += w; if (ph > 6.2831853f) ph -= 6.2831853f;
            if (left > 0) left--;
        }
        self->tonePh_[c] = ph; self->toneEnv_[c] = env;
        // a new tone() call during this block wins over our countdown
        int expect = start;
        self->toneLeft[c].compare_exchange_strong(expect, left, std::memory_order_relaxed);
    }
    // peak limiter on every device channel: whatever stacked up above (hot
    // music send, six zone normaliser gain, pads on top of the chain, a
    // feedback loop through the interface) leaves here below full scale
    {
        const float ceil = 0.98f;
        const float aRel = 1.0f / (0.15f * 48000.0f);
        for (int c = 0; c < ch && c < OutputUnit::kMaxCh; c++) {
            float g = self->limG_[c], minG = 1.0f;
            for (int i = 0; i < n; i++) {
                float& v = dst[(size_t)i * ch + c];
                float a = std::fabs(v);
                float tg = a > ceil ? ceil / a : 1.0f;
                if (tg < g) g = tg; else g += (1.0f - g) * aRel;
                v *= g;
                if (g < minG) minG = g;
            }
            self->limG_[c] = g;
            self->chanLimRed[c].store(1.0f - minG, std::memory_order_relaxed);
        }
    }
    captureMeters();
}

// OmniSynth and Orbits join last: never through the look-ahead (a finger has to be answered at once), and not into what the
// engine listens to, or every note would be felt twice. vibR = the right side of a zone, where there is one.
static void addOmni(OutputUnit* self, Engine* eng, std::vector<float>& monL, std::vector<float>& monR, float* const* vib, const float** vibR, int n) {
    if (!self->omni && !self->orbits) return;
    static thread_local std::vector<float> z[NZONES], r[NZONES]; float* zp[NZONES];
    for (int k = 0; k < NZONES; k++) { z[k].assign(n, 0.0f); zp[k] = z[k].data(); }
    bool any = self->omni && self->omni->render(monL.data(), monR.data(), zp, n);
    if (self->orbits && self->orbits->render(monL.data(), monR.data(), zp, n)) any = true;
    if (!any) return;
    self->monL_ = monL.data(); self->monR_ = monR.data();
    static thread_local float open = 1; const float want = eng->params.fxChoke.load() ? 0.0f : 1.0f;      // CHOKE stills the whole bed, this included
    for (int i = 0; i < n; i++) { open += (want - open) * 0.002f; for (int k = 0; k < NZONES; k++) { zp[k][i] *= open; vib[k][i] += zp[k][i]; } }
    for (int k = 0; k < NZONES; k++) if (vibR[k]) { r[k].resize(n); for (int i = 0; i < n; i++) r[k][i] = vibR[k][i] + zp[k][i]; vibR[k] = r[k].data(); }
}

// ── the per-block render shared by the macOS (AUHAL) and Windows (WASAPI) backends ──
void renderOutputBlock(OutputUnit* self, Engine* eng, float* dst, int n, int ch, int tapTarget) {
    static thread_local std::vector<float> L, R, vib[NZONES];
    L.resize(n); R.resize(n);
    float* vibPtr[NZONES];
    for (int z = 0; z < NZONES; z++) { vib[z].resize(n); vibPtr[z] = vib[z].data(); }

    // Latency control: keep the tap→output queue tight. If more than
    // target+2 blocks are waiting (output started late, clock drift),
    // skip ahead to ~target so felt vibration stays in sync with heard sound.
    {
        StereoRing* ring = self->ring();
        int target = tapTarget; // mac ≈ block + 2.7 ms (as tight as the tap allows); Windows + 512
        int avail = ring->available();
        if (avail > target + 2 * n) ring->discard(avail - target);
    }
    self->ring()->pop(L.data(), R.data(), n);
    self->monL_ = self->monR_ = nullptr;
    self->cueL_ = self->cueR_ = nullptr;
    // live players: the interface's input and the other computer, after effects and level. feel = on the bed, mon = in the room too
    const float* feelL = nullptr; const float* feelR = nullptr;
    static thread_local std::vector<float> fL, fR, oL, oR, tapL, tapR;
    fL.assign(n, 0.0f); fR.assign(n, 0.0f); oL.assign(n, 0.0f); oR.assign(n, 0.0f);
    tapL.assign(L.begin(), L.begin() + n); tapR.assign(R.begin(), R.begin() + n);   // the captured music alone
    // what the speakers get: the tap alone (a heard input is added in the
    // mixer, undelayed, via monL_/monR_)
    static thread_local std::vector<float> mL, mR;
    mL.assign(L.begin(), L.begin() + n); mR.assign(R.begin(), R.begin() + n);
    if (StereoRing* ir = self->inRing) {
        // keep the live input tight too, then add it on top of the tap
        int avail = ir->available();
        if (avail > n + 128 + 2 * n) ir->discard(avail - (n + 128));
        static thread_local std::vector<float> iL, iR;
        iL.assign(n, 0.0f); iR.assign(n, 0.0f);
        if (avail >= n) ir->pop(iL.data(), iR.data(), n);
        if (self->jam) self->jam->pushMic(iL.data(), iR.data(), n);   // as it came: its pitch is read from this
        // effects run on silence too, so echo and reverb tails ring out
        self->micFx.process(iL.data(), iR.data(), n);
        // MIC level, ramped across the block so moving it never clicks
        const float mic1 = std::min(2.0f, std::max(0.0f, self->micLevel.load())), mic0 = self->micG_;
        for (int i = 0; i < n; i++) {
            float mic = mic0 + (mic1 - mic0) * (i + 1) / (float)n;
            iL[i] *= mic; iR[i] *= mic;
            L[i] += iL[i]; R[i] += iR[i];
        }
        self->micG_ = mic1;
        if (!self->jam || self->jam->micFeel.load(std::memory_order_relaxed)) { for (int i = 0; i < n; i++) { fL[i] += iL[i]; fR[i] += iR[i]; } feelL = fL.data(); feelR = fR.data(); }
        if (self->inToSpeakers.load()) { for (int i = 0; i < n; i++) { oL[i] += iL[i]; oR[i] += iR[i]; } self->monL_ = oL.data(); self->monR_ = oR.data(); }
    }
    if (JamNet* net = self->net) {
        static thread_local std::vector<float> nL, nR; nL.resize(n); nR.resize(n);
        if (net->read(nL.data(), nR.data(), n)) {
            for (int i = 0; i < n; i++) { L[i] += nL[i]; R[i] += nR[i]; fL[i] += nL[i]; fR[i] += nR[i]; } feelL = fL.data(); feelR = fR.data();
            if (net->hear.load(std::memory_order_relaxed)) { for (int i = 0; i < n; i++) { oL[i] += nL[i]; oR[i] += nR[i]; } self->monL_ = oL.data(); self->monR_ = oR.data(); }
        }
    }
    // authored content owns the bed: a live DAW feed first, else a stem set.
    // Its music replaces the tap; zones it brings replace the engine's; zones
    // it leaves out are filled by the live engine (hybrid sets).
    {
        const float* authored[NZONES] = {nullptr, nullptr, nullptr, nullptr, nullptr};
        bool have = false;
        static thread_local std::vector<float> bch[BedInput::kCh];
        static thread_local std::vector<float> stem[NZONES];
        if (BedInput* bi = self->bed; bi && bi->running()) {
            float* bp[BedInput::kCh];
            for (int c = 0; c < BedInput::kCh; c++) { bch[c].resize(n); bp[c] = bch[c].data(); }
            int avail = bi->ring.available();
            if (avail > n + 128 + 2 * n) bi->ring.discard(avail - (n + 128));
            bi->ring.pop(bp, n);
            for (int i = 0; i < n; i++) { mL[i] = bp[0][i]; mR[i] = bp[1][i]; }
            for (int z = 0; z < NZONES; z++) if (bi->zoneFromDaw[z].load()) authored[z] = bp[2 + z];
            have = true;
        } else if (self->player && self->player->active()) {
            float* stemPtr[NZONES];
            for (int z = 0; z < NZONES; z++) { stem[z].resize(n); stemPtr[z] = stem[z].data(); }
            if (self->player->render(mL.data(), mR.data(), stemPtr, n)) {
                for (int z = 0; z < NZONES; z++) if (self->player->has[1 + z]) authored[z] = stemPtr[z];
                have = true;
            }
        }
        // a generated source brings the music and no zones: the engine fills them all
        bool gen = false;
        if (!have && self->genRead && self->genRead(self->genCtx, mL.data(), mR.data(), n)) have = gen = true;
        self->genLive.store(gen, std::memory_order_relaxed);
        const float* chanOut[NZONES];
        // a song under it: what was captured stays, and the instruments play on top. When the song still reaches the room by
        // itself (its own app is not muted) only the bed gets it here, or it would be heard twice
        static thread_local std::vector<float> sL, sR; static thread_local float under = 0; const float want = gen && self->songUnder.load(std::memory_order_relaxed) ? 1.0f : 0.0f; const bool song = gen && (want > 0 || under > 0.001f), room = self->tapMutesSource;
        if (!gen) under = 1;      // it was playing on its own until now: no dip when the instruments come in
        else if (song) { sL.resize(n); sR.resize(n); for (int i = 0; i < n; i++) { under += (want - under) * 0.0002f; sL[i] = tapL[i] * under; sR[i] = tapR[i] * under; mL[i] *= 1 - 0.25f * under; mR[i] *= 1 - 0.25f * under; } }
        if (self->linkRing && self->linkOn.load(std::memory_order_acquire)) {
            static thread_local std::vector<float> aL, aR; aL.resize(n); aR.resize(n); const int av = self->linkRing->available(); if (av > tapTarget + 2 * n) self->linkRing->discard(av - tapTarget);
            self->linkRing->pop(aL.data(), aR.data(), n); const float g = self->linkVol.load(std::memory_order_relaxed); float pk = self->linkPeak.load(std::memory_order_relaxed) * (float)std::exp(-n / 48000.0 / 0.35);
            const bool in = self->linkInTap.load(std::memory_order_relaxed), need = !in || (gen && !song);
            for (int i = 0; i < n; i++) { aL[i] *= g; aR[i] *= g; pk = std::max(pk, std::max(std::fabs(aL[i]), std::fabs(aR[i]))); if (need) { fL[i] += aL[i]; fR[i] += aR[i]; if (!in) { L[i] += aL[i]; R[i] += aR[i]; } } }
            if (need) { feelL = fL.data(); feelR = fR.data(); }
            if (gen && !song && in && self->tapMutesSource) { for (int i = 0; i < n; i++) { oL[i] += aL[i]; oR[i] += aR[i]; } self->monL_ = oL.data(); self->monR_ = oR.data(); }      // its own copy is silenced while AVA has the music: heard from here instead
            self->linkPeak.store(pk, std::memory_order_relaxed);
        }
        // with one instrument on each channel the bed no longer listens to the mix: a live player gets a way in of their own
        if (feelL && gen && !song && self->chan) self->chan->guest(feelL, feelR, n);
        const bool fed = !song && gen && self->chan && self->chan->finish(chanOut, n, eng->lookaheadSamples()) && self->chan->on.load();
        eng->zoneFeed = fed ? chanOut : nullptr; eng->zoneFeedHz = fed ? self->chan->hz : nullptr;
        if (gen && self->jam) {
            // loops join the room, and the model leaves it while it is only being cued in headphones
            static thread_local std::vector<float> cL, cR;
            cL.resize(n); cR.resize(n);
            self->jam->process(mL.data(), mR.data(), n, cL.data(), cR.data());
            self->cueL_ = cL.data(); self->cueR_ = cR.data();
        }
        if (song && room) for (int i = 0; i < n; i++) { mL[i] += sL[i]; mR[i] += sR[i]; }
        if (have) {
            if (song && !room) { static thread_local std::vector<float> eL, eR; eL.resize(n); eR.resize(n); const bool f = feelL != nullptr; for (int i = 0; i < n; i++) { eL[i] = mL[i] + sL[i] + (f ? feelL[i] : 0); eR[i] = mR[i] + sR[i] + (f ? feelR[i] : 0); } eng->process(eL.data(), eR.data(), vibPtr, n); } else
            // the generated music replaces the tap, which the live input was added to: so that a voice
            // or an instrument is still felt on the bed while the model plays, it joins the music here
            // (the engine's input only: what is heard of it goes straight to the speakers, undelayed)
            if (gen && feelL) {
                static thread_local std::vector<float> eL, eR;
                eL.resize(n); eR.resize(n);
                for (int i = 0; i < n; i++) { eL[i] = mL[i] + feelL[i]; eR[i] = mR[i] + feelR[i]; }
                eng->process(eL.data(), eR.data(), vibPtr, n);
            } else
            eng->process(mL.data(), mR.data(), vibPtr, n);   // analysis + visuals, and the engine zones
            eng->zoneFeed = nullptr; eng->zoneFeedHz = nullptr;      // chanOut lives in this block only
            bool anyLive = false;
            for (int z = 0; z < NZONES; z++) if (!authored[z]) anyLive = true;
            const int look = eng->lookaheadSamples();
            const bool align = anyLive && look > 0;
            // the engine's zones run look-ahead late against the music it was
            // given; with engine zones in play, hold the music and the authored
            // zones back by the same amount so everything lands together
            if (align) eng->delayMusic(mL.data(), mR.data(), mL.data(), mR.data(), n);
            static thread_local std::vector<float> ab[NZONES];
            float* outZ[NZONES];
            const float* vibR[NZONES];
            for (int z = 0; z < NZONES; z++) {
                if (authored[z]) {
                    ab[z].resize(n);
                    if (align) for (int i = 0; i < n; i++) { self->bedDelay_[z].push(authored[z][i]); ab[z][i] = self->bedDelay_[z].tap(look); }
                    else std::memcpy(ab[z].data(), authored[z], (size_t)n * sizeof(float));
                    outZ[z] = ab[z].data(); vibR[z] = nullptr;
                } else {
                    outZ[z] = vibPtr[z]; vibR[z] = eng->rightOut(z);
                }
            }
            if (gen) {                      // the body mix of the generated music, eased so a mute never clicks
                static thread_local std::vector<float> rb[NZONES];
                for (int z = 0; z < NZONES; z++) {
                    const float tg = self->genZone[z].load();
                    float g = self->genZoneNow_[z];
                    if (tg == 1.0f && std::fabs(g - 1.0f) < 1e-4f) { self->genZoneNow_[z] = 1.0f; continue; }
                    const float* r = vibR[z];
                    if (r) rb[z].resize(n);
                    for (int i = 0; i < n; i++) {
                        g += (tg - g) * 0.0007f;                 // about 30 ms
                        outZ[z][i] *= g;
                        if (r) rb[z][i] = r[i] * g;
                    }
                    if (r) vibR[z] = rb[z].data();
                    self->genZoneNow_[z] = g;
                }
            }
            // the set as it stands here: music and zones in step, before trims, echo and master
            if (self->rec && gen) self->rec->push(mL.data(), mR.data(), outZ, n);
            self->micFx.bodyEcho(outZ, vibR, n);
            self->keyL_ = self->keyR_ = nullptr;
            addOmni(self, eng, oL, oR, outZ, vibR, n);
            mixOutputBlock(self, eng, mL.data(), mR.data(), outZ, vibR, dst, n, ch);
            return;
        }
    }
    eng->process(L.data(), R.data(), vibPtr, n);
    // speakers get the music held back by the sync look-ahead, in step with the felt output
    eng->delayMusic(mL.data(), mR.data(), mL.data(), mR.data(), n);
    const float* vibR[NZONES];
    for (int z = 0; z < NZONES; z++) vibR[z] = eng->rightOut(z);
    self->micFx.bodyEcho(vibPtr, vibR, n);
    self->keyL_ = L.data(); self->keyR_ = R.data();
    addOmni(self, eng, oL, oR, vibPtr, vibR, n);
    mixOutputBlock(self, eng, mL.data(), mR.data(), vibPtr, vibR, dst, n, ch);
}
