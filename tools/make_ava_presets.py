#!/usr/bin/env python3
"""Turn AVA stem sets into Magenta presets for AVA OS.

For each set it writes, into ~/Library/Application Support/AVA OS/magenta/:
  <id>.emb          768 float32: the style of the whole track (MusicCoCa,
                    averaged over every 10 s clip of the music stem)
  <id>.prefill.f32  48 kHz stereo float32, interleaved: the strongest ~24 s
                    passage, played into the model so it continues from the
                    real recording rather than starting cold

  python make_ava_presets.py "Whale Song=/path/Whale Song_ch1+2_hp.wav" ...
"""
import json
import os
import re
import sys

import numpy as np
import soundfile as sf

OUT = os.path.expanduser("~/Library/Application Support/AVA OS/magenta")
PREFILL_SEC = 24


def main():
    from magenta_rt import audio, musiccoca
    os.makedirs(OUT, exist_ok=True)
    mc = musiccoca.MusicCoCa()
    index_path = os.path.join(OUT, "presets.json")
    index = json.load(open(index_path)) if os.path.exists(index_path) else {}
    for arg in sys.argv[1:]:
        name, path = arg.split("=", 1)
        pid = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
        x, sr = sf.read(path, dtype="float32", always_2d=True)
        assert sr == 48000, f"{path}: expected 48 kHz, got {sr}"
        if x.shape[1] == 1:
            x = np.repeat(x, 2, axis=1)
        x = x[:, :2]
        emb = mc.embed(audio.Waveform(x, sr), True, False, 0)
        emb = np.asarray(emb, dtype=np.float32).reshape(-1)
        assert emb.shape == (768,), emb.shape
        emb.tofile(os.path.join(OUT, pid + ".emb"))
        # strongest passage: highest RMS window, searched in 1 s steps
        win = PREFILL_SEC * sr
        p = (x ** 2).sum(axis=1)
        c = np.concatenate([[0.0], np.cumsum(p, dtype=np.float64)])
        starts = np.arange(0, max(1, len(x) - win), sr)
        best = int(starts[np.argmax(c[starts + min(win, len(x))] - c[starts])]) if len(x) > win else 0
        seg = x[best:best + win]
        seg.astype(np.float32).tofile(os.path.join(OUT, pid + ".prefill.f32"))
        index[pid] = {"name": name, "source": path, "seconds": round(len(x) / sr, 1),
                      "prefill_from_sec": round(best / sr, 1), "prefill_sec": round(len(seg) / sr, 1)}
        print(f"{name}: {len(x)/sr:.0f}s -> {pid}.emb, prefill from {best/sr:.0f}s "
              f"(peak {np.abs(seg).max():.2f})", flush=True)
    json.dump(index, open(index_path, "w"), indent=2)


if __name__ == "__main__":
    main()
