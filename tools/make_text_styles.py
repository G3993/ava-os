import os, sys, numpy as np
from magenta_rt import musiccoca
OUT = os.path.expanduser("~/Library/Application Support/AVA OS/magenta")
def fnv(t):
    h = 1469598103934665603
    for b in t.encode("utf-8"): h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h
mc = musiccoca.MusicCoCa()
texts = [l for l in open(sys.argv[1]).read().split("\n") if l.strip()]
for t in texts:
    e = np.asarray(mc.embed(t, True, True, 0), dtype=np.float32).reshape(-1)
    assert e.size == 768, e.shape
    e.tofile(os.path.join(OUT, "txt_%016x.emb" % fnv(t)))
print(len(texts), "texts; last norm", float(np.linalg.norm(e)))
