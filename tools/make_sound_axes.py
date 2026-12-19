# The three axes of Create's sound space, as directions in the model's style space.
# Each axis is the difference between two opposite descriptions (a dipole), so an
# instrument's style can be moved along it without stopping being that instrument:
#   style = instrument + 0.6 * (x * X + y * Y + z * Z) + 0.55 * how it is played
# Writes axes.f32 (3 x 768 float32) beside the presets. Run in ~/magenta-rt/.venv.
import os, numpy as np
from magenta_rt import musiccoca
OUT = os.path.expanduser("~/Library/Application Support/AVA OS/magenta")
POLES = [
    ("soft, gentle, quiet, sparse, dark", "intense, loud, powerful, dense, bright"),       # x: intensity
    ("still, sustained, slow, calm drone", "rhythmic, pulsing, fast, energetic"),          # y: motion
    ("acoustic, organic, close, dry, intimate", "electronic, synthetic, vast reverberant space"),  # z: material and space
]
mc = musiccoca.MusicCoCa()
E = lambda t: np.asarray(mc.embed(t, True, True, 0), dtype=np.float32).reshape(-1)
axes = np.stack([E(b) - E(a) for a, b in POLES]).astype(np.float32)
assert axes.shape == (3, 768), axes.shape
axes.tofile(os.path.join(OUT, "axes.f32"))
print("axes.f32 written; lengths", [float(np.linalg.norm(a)) for a in axes])
n = [a / np.linalg.norm(a) for a in axes]
print("axis cosines", float(n[0] @ n[1]), float(n[0] @ n[2]), float(n[1] @ n[2]))
# how an instrument is played: each way as its difference from the average of them all
PLAYED = ["bowed, long sustained legato notes", "plucked, short staccato notes", "struck, percussive hard attacks",
          "slow swelling crescendos, fading in and out", "gliding pitch, portamento slides between notes"]
A = np.stack([E(p) for p in PLAYED])
A = (A - A.mean(axis=0)).astype(np.float32)
A.tofile(os.path.join(OUT, "artic.f32"))
print("artic.f32 written; lengths", [float(np.linalg.norm(a)) for a in A])
