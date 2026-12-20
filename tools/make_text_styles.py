import os, sys, numpy as np
from magenta_rt import musiccoca
OUT = os.path.expanduser("~/Library/Application Support/AVA OS/magenta")
def fnv(t):
    h = 1469598103934665603
    for b in t.encode("utf-8"): h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def write_texts(mc, texts, out):
    for t in texts:
        e = np.asarray(mc.embed(t, True, True, 0), dtype=np.float32).reshape(-1)
        if e.size != 768 or not np.isfinite(e).all():
            raise ValueError("Invalid MusicCoCa text embedding")
        e.tofile(os.path.join(out, "txt_%016x.emb" % fnv(t)))
    if texts:
        print(len(texts), "texts, last norm", float(np.linalg.norm(e)))


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as source:
        texts = [line for line in source.read().splitlines() if line.strip()]
    write_texts(musiccoca.MusicCoCa(), texts, OUT)
