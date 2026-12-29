#include "jam_support.h"
#include <cstdio>
#include <vector>
#include <string>
// model = a real passage looped; mic = passage * bleed (delayed 45 ms) + noise + player notes
int main(int argc, char** argv) {
    std::vector<float> pass; { FILE* f = fopen(argv[1], "rb"); float b[4096]; size_t k; while ((k = fread(b, 4, 4096, f)) > 0) pass.insert(pass.end(), b, b + k); fclose(f); }
    const int NF = (int)pass.size() / 2, n = 512, sr = 48000;
    const float bleed = (float)atof(argv[2]);          // linear gain of the model in the mic (0 = headphones)
    const float lvlDb = (float)atof(argv[3]);          // player level over the bleed's long-term rms, dB
    // long-term rms of the model
    double sq = 0; for (int i = 0; i < NF; i++) { float x = 0.5f * (pass[2*i] + pass[2*i+1]); sq += x * x; } const float mrms = std::sqrt(sq / NF);
    const float pl = (bleed > 0 ? bleed * mrms : 0.003f) * std::pow(10.0f, lvlDb / 20.0f) * 1.414f;
    JamSupport s; s.amount.store(1.0f);
    std::vector<float> dl((size_t)sr, 0.0f); long long w = 0; const int D = 2160;
    const int total = 90 * sr; long long t = 0; unsigned rng = 1;
    int tp = 0, fp = 0, fn = 0, tn = 0; double ph = 0; float minDb = 0, fcSum = 0; int fcN = 0; float restDb = 0; int restN = 0;
    std::vector<float> L(n), R(n), mL(n), mR(n);
    for (; t < total; t += n) {
        const double sec = (double)t / sr;
        // the player: 12 s on (notes of 0.5 s at 440 Hz with 3 harmonics, or a held note in the third phrase), 10 s off, from 8 s
        const double c = std::fmod(sec - 8.0, 22.0); const bool playing = sec >= 8.0 && c < 12.0; const int phrase = (int)((sec - 8.0) / 22.0);
        for (int i = 0; i < n; i++) { const int q = (int)((t + i) % NF); L[i] = pass[2*q]; R[i] = pass[2*q+1]; }
        s.shape(L.data(), R.data(), n);                  // what leaves for the room
        for (int i = 0; i < n; i++) {
            dl[(size_t)((w + i) % sr)] = 0.5f * (L[i] + R[i]);
            const float back = bleed * dl[(size_t)((w + i - D + sr) % sr)];
            rng = rng * 1664525u + 1013904223u; const float noise = ((rng >> 8) / 8388608.0f - 1.0f) * 0.0006f;
            float p = 0;
            if (playing) { const double tt = sec + (double)i / sr; const double nt = std::fmod(tt, 0.5); const float env = phrase == 2 ? 1.0f : (float)std::exp(-nt * 3.0);
                ph += 6.2831853 * 440.0 / sr; p = pl * env * (float)(std::sin(ph) + 0.5 * std::sin(2 * ph) + 0.25 * std::sin(3 * ph)) / 1.2f; }
            mL[i] = mR[i] = back + noise + p;
        }
        w += n;
        s.hearMic(mL.data(), mR.data(), n);
        if (sec > 8.0) { const bool y = s.you.load() > 0.5f; const bool truth = playing;
            const bool edge = c < 0.6 || (c >= 12.0 && c < 14.0);      // the turn-around itself is not scored
            if (!edge) { if (truth && y) tp++; else if (truth) fn++; else if (y) fp++; else tn++; }
            if (truth && !edge) { minDb = std::min(minDb, s.gainDb.load()); if (s.centreHz.load() > 0) { fcSum += s.centreHz.load(); fcN++; } }
            if (!truth && c > 16.0) { restDb += s.gainDb.load(); restN++; } }
    }
    printf("%-14s bleed %.2f you %+3.0f dB | heard %3.0f%% of playing, false %3.0f%% of rests | learned room %.1f dB (true %.1f) | duck to %.1f dB, rests at %.1f dB | centre %.0f Hz | notes/s %.1f\n",
        std::string(argv[1]).substr(std::string(argv[1]).rfind('/') + 1, 12).c_str(), bleed, lvlDb, 100.0 * tp / std::max(1, tp + fn), 100.0 * fp / std::max(1, fp + tn), s.bleedDb.load(), bleed > 0 ? 20 * std::log10(bleed) : -120.0f, minDb, restDb / std::max(1, restN), fcN ? fcSum / fcN : 0, s.notes.load());
}
