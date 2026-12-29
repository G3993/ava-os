#!/usr/bin/env python3
"""Cook the Nature journey's sounds (assets/nature) from the downloaded originals: make_nature.py <folder>.
Loops: 90 s, rumble filtered out, one level. Notes: trimmed, tuned (the cents go into the file name), one level."""
import sys, os, re, glob, subprocess, numpy as np
from concurrent.futures import ThreadPoolExecutor
D = sys.argv[1]; O = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "nature")
def dec(f, ch, extra=(), af=None):
    c = ["ffmpeg", "-v", "error", *extra, "-i", f, "-ac", str(ch), "-ar", "48000"] + (["-af", af] if af else []) + ["-f", "f32le", "-"]
    return np.frombuffer(subprocess.run(c, capture_output=True, check=True).stdout, "f4").reshape(-1, ch).copy()
def enc(x, name, rate):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", str(x.shape[1]), "-i", "-", "-c:a", "aac", "-b:a", rate, os.path.join(O, name)], input=x.astype("f4").tobytes(), check=True)
def loop(a):
    k, src, at, hp = a
    x = dec(f"{D}/{src}.mp3", 2, ("-ss", str(at), "-t", "90"), f"highpass=f={hp}:poles=2,highpass=f={hp}:poles=2")
    x *= 10 ** (-24 / 20) / np.sqrt((x ** 2).mean()); x = np.tanh(x * 1.1) / 1.1; enc(x, k + ".m4a", "160k"); return k, len(x) // 48000, float(np.abs(x).max())
N = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
def note(a):
    k, f = a
    m = re.search(r"_([A-G]#?)(\d)_", f)
    midi = 12 * (int(m.group(2)) + 1) + N[m.group(1)]; x = dec(f, 1)[:, 0]; pk = np.abs(x).max(); s = max(0, int(np.argmax(np.abs(x) > pk * .02)) - 240); x = x[s:s + 48000 * 7]
    X = np.abs(np.fft.rfft(x[4800:4800 + 96000] * np.hanning(len(x[4800:4800 + 96000])), 1 << 19)); fr = np.fft.rfftfreq(1 << 19, 1 / 48000); best = (0, 0)
    for o in (-12, 0, 12):
        f0 = 440 * 2 ** ((midi + o - 69) / 12); w = (fr > f0 * 2 ** (-.7 / 12)) & (fr < f0 * 2 ** (.7 / 12)); i = np.argmax(X[w]); best = max(best, (X[w][i], 12 * np.log2(fr[w][i] / f0)))
    x = x / pk * .7; fo = min(len(x), 24000); x[-fo:] *= np.linspace(1, 0, fo) ** 2; enc(x[:, None], f"{k}_{midi + best[1]:.2f}.m4a", "112k"); return k, midi, round(best[1], 2)
if __name__ == "__main__":
    os.makedirs(O, exist_ok=True)
    L = [("ocean", "ocean", 240, 45), ("caves", "caves", 0, 40), ("birds", "birds", 270, 900), ("wind", "wind", 70, 90), ("rain", "rain", 280, 700), ("stream", "stream", 75, 150), ("night", "night", 40, 1200)]
    J = [("harp", f) for f in sorted(glob.glob(D + "/harp/*_v2_RR1.wav")) if re.search(r"_[A-G]#?[2-5]_", f)] + [("glass", f) for f in glob.glob(D + "/glass/*.wav")] + [("kalimba", f) for f in glob.glob(D + "/kalimba/*rr2.wav")] + [("chimes", f) for f in glob.glob(D + "/chimes/*[34]_r01*.wav")]
    seen = set(); J = [j for j in J if not ((j[0], re.search(r"_([A-G]#?\d)_", j[1]).group(1)) in seen or seen.add((j[0], re.search(r"_([A-G]#?\d)_", j[1]).group(1))))]
    with ThreadPoolExecutor(8) as e:
        for r in e.map(loop, L): print(r)
        print(list(e.map(note, J)))
