#!/usr/bin/env python3
"""Piano, guitar, drums, metronome and synths for assets/nature, and bands.txt: what every sound is made of (nine
bands, 0..1), which is the shape its orb takes. make_nature2.py <download folder> <vcsl.json>"""
import sys, os, re, json, glob, urllib.request, urllib.parse, numpy as np
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_nature import dec, enc, note, N, O
D = sys.argv[1]; T = [x["path"] for x in json.load(open(sys.argv[2]))["tree"] if x["path"].endswith(".wav")]; R = "https://raw.githubusercontent.com/sgossner/VCSL/master/"
def get(u, f):
    if not os.path.exists(f): os.makedirs(os.path.dirname(f), exist_ok=True); open(f, "wb").write(urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "Mozilla/5.0"}), timeout=50).read())
    return f
def v(p, k): return get(R + urllib.parse.quote(p), f"{D}/{k}/{os.path.basename(p)}")
def piano(p): return note(("piano", v(p, "piano")))
M, I = "Membranophones/Struck Membranophones/", "Idiophones/Struck Idiophones/"
KIT = {"kit_36": M + "Bass Drum 1/BDrumNew_hit_v3_rr1_Sum", "kit_38": M + "Snare Drum, Modern 1/Snare2_HitNS_v2_rr1_Mid", "kit_42": I + "Hi-Hat Cymbal/HiHat_HitC_v1_rr1_Mid", "kit_45": M + "Tom 1/Mallet/TomH_HitM_v2_rr1_Mid",
  "frame_36": M + "Frame Drum/HDrumL_Hit_v2_rr1_Sum", "frame_38": M + "Frame Drum/HDrumL_HitMuted_v2_rr1_Sum", "frame_42": M + "Frame Drum/HDrumS_Hit_v2_rr1_Sum", "hands_36": M + "Conga/Conga_HitN_v2_rr1_Sum", "hands_38": M + "Conga/Quinto_HitN_v1_rr1_Sum", "hands_42": M + "Conga/Conga_HitFM_v1_rr1_Sum",
  "shaker_36": I + "Shaker, Small/Mid_ShakerDouble_Down_rr1", "shaker_38": I + "Shaker, Small/Mid_ShakerDouble_Up_rr1", "click_36": I + "Claves/Claves1_Hit_v2_rr1_Mid", "click_38": I + "Claves/Claves2_Hit_v1_rr1_Mid"}
def drum(kp):
    k, p = kp; x = dec(v(p + ".wav", "kit"), 1)[:, 0]; pk = np.abs(x).max(); s = max(0, int(np.argmax(np.abs(x) > pk * .05)) - 100); x = x[s:s + 48000 * 3] / pk * .7; n = min(len(x), 9600); x[-n:] *= np.linspace(1, 0, n) ** 2; enc(x[:, None], k + ".m4a", "112k")
def guitar(a):
    f, lo, hi = a; x = dec(get("https://theremin.music.uiowa.edu/" + urllib.parse.quote(f"sound files/MIS/Piano_Other/guitar/{f}"), f"{D}/guitar/{f}"), 1)[:, 0]; h = 960; e = 10 * np.log10((x[:len(x) // h * h].reshape(-1, h) ** 2).mean(1) + 1e-12); n = hi - lo + 1; d = np.array([e[k:k + 6].mean() - e[max(0, k - 6):k].mean() if k > 5 else 0 for k in range(len(e) - 6)]); d[e[:len(d)] < e.max() - 45] = 0; on = []; gap = int(len(e) / n * .45)
    for k in np.argsort(-d):
        if all(abs(k - q) > gap for q in on): on.append(int(k))
        if len(on) == n: break
    on.sort(); on = [max(0, k - 1) for k in on]
    out = []
    if len(on) != hi - lo + 1: return f, len(on), "of", hi - lo + 1
    for j, m in enumerate(range(lo, hi + 1)):
        if False: continue
        s = on[j] * h; y = x[s:min(len(x), s + 48000 * 6, (on[j + 1] * h - 1500) if j + 1 < len(on) else len(x))].copy(); X = np.abs(np.fft.rfft(y[2400:98400] * np.hanning(len(y[2400:98400])), 1 << 19)); fr = np.fft.rfftfreq(1 << 19, 1 / 48000); best = (0, 0)
        for o in (0, 12):
            f0 = 440 * 2 ** ((m + o - 69) / 12); w = (fr > f0 * .96) & (fr < f0 * 1.04); q = np.argmax(X[w]); best = max(best, (X[w][q], 12 * np.log2(fr[w][q] / f0)))
        if best[0] < .12 * X[(fr > 60) & (fr < 1500)].max() or abs(best[1]) > .65: continue      # not the note it should be
        y *= .7 / np.abs(y).max(); n = 14400; y[-n:] *= np.linspace(1, 0, n) ** 2; enc(y[:, None], f"guitar_{m + best[1]:.2f}.m4a", "112k"); out.append((m, round(best[1], 2)))
    return f, out
def synth():
    t = np.arange(48000 * 7) / 48000; rng = np.random.default_rng(3)
    for m in range(38, 82, 4):
        f = 440 * 2 ** ((m - 69) / 12); pad = np.zeros_like(t)
        for d in (-.11, -.05, .04, .10):
            fd = f * 2 ** (d / 12); p0 = rng.random() * 6.28
            for h in range(1, 14):
                if fd * h < 9000: pad += np.sin(6.2832 * fd * h * t + p0 * h) / h * np.exp(-(h - 1) * (.55 - .25 * np.sin(np.minimum(t / 5, 1) * np.pi)))
        pad *= np.minimum(1, t / 1.6) ** 1.5 * np.minimum(1, (7 - t) / 3.0) ** 1.5; enc((pad / np.abs(pad).max() * .6)[:, None], f"pad_{m}.00.m4a", "112k")
        pl = sum(np.sin(6.2832 * f * h * t) / h ** 1.3 * np.exp(-t * (1.1 + .9 * h)) for h in range(1, 12) if f * h < 9000) * np.minimum(1, t / .004); enc((pl / np.abs(pl).max() * .7)[:48000 * 4, None], f"pluck_{m}.00.m4a", "112k")
        fm = np.sin(6.2832 * f * t + 2.2 * np.exp(-t * 2.2) * np.sin(6.2832 * f * 3.5 * t)) * np.exp(-t * .9) * np.minimum(1, t / .006); enc((fm * .7 * np.minimum(1, (7 - t)))[:, None], f"crystal_{m}.00.m4a", "112k")
def bands():
    g = {}
    for f in sorted(glob.glob(O + "/*.m4a")): g.setdefault(re.split(r"[_.]", os.path.basename(f))[0], []).append(f)
    ed = [20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000]
    with open(O + "/bands.txt", "w") as o:
        for k, fs in g.items():
            P = 0
            for f in fs[:: max(1, len(fs) // 6)]: x = dec(f, 1, ("-t", "8"))[:, 0]; X = np.abs(np.fft.rfft(x, 1 << 19)) ** 2; P = P + X / X.sum()
            fr = np.fft.rfftfreq(1 << 19, 1 / 48000); b = np.array([10 * np.log10(P[(fr >= a) & (fr < c)].sum() + 1e-9) for a, c in zip(ed, ed[1:])]); b = np.clip((b - b.max() + 40) / 40, 0, 1); o.write(k + " " + " ".join(f"{q:.2f}" for q in b) + "\n")
if __name__ == "__main__":
    if "--guitar" in sys.argv:
        [os.remove(f) for f in glob.glob(O + "/guitar_*")]; G0 = [("Guitar.mf.sulE.E2B2.stereo.aif", 40, 47), ("Guitar.mf.sulA.C3B3.stereo.aif", 48, 59), ("Guitar.mf.sulG.G3B3.stereo.aif", 55, 59), ("Guitar.mf.sulB.C4B4.stereo.aif", 60, 71), ("Guitar.mf.sul_E.E4B4.stereo.aif", 64, 71)]; [print(guitar(g)) for g in G0]; bands(); sys.exit()
    P = [p for p in T if "Steinway B/Sus/" in p and re.search(r"_(C|D#|F#|A)[2-5]_vl2_rr1", p)]
    G = [("Guitar.mf.sulE.E2B2.stereo.aif", 40, 47), ("Guitar.mf.sulA.A2B2.stereo.aif", 45, 47), ("Guitar.mf.sulA.C3B3.stereo.aif", 48, 59), ("Guitar.mf.sulG.G3B3.stereo.aif", 55, 59), ("Guitar.mf.sulB.C4B4.stereo.aif", 60, 71), ("Guitar.mf.sul_E.E4B4.stereo.aif", 64, 71), ("Guitar.mf.sul_E.C5Bb5.stereo.aif", 72, 82)]
    def safe(f, a):
        try: return f(a)
        except Exception as e: return str(a)[:60], str(e)[:60]
    with ThreadPoolExecutor(8) as e:
        a = [e.submit(safe, guitar, g) for g in G]; b = list(e.map(lambda p: safe(piano, p), P)); c = [r for r in e.map(lambda p: safe(drum, p), KIT.items()) if r]; e.submit(synth).result(); print("piano", len(b), [x for x in b if len(x) == 2], "drum problems", c); [print(x.result()) for x in a]
    bands(); print(open(O + "/bands.txt").read()[:200])
