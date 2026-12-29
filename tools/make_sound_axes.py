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
# how an instrument is played: each way as its difference from the average of them all
PLAYED = ["bowed, long sustained legato notes", "plucked, short staccato notes", "struck, percussive hard attacks",
          "slow swelling crescendos, fading in and out", "gliding pitch, portamento slides between notes"]


# an instrument's part. range.f32: two more directions (low register to high, a note now and then to busy);
# role.f32: the seven roles a part can take, each as its difference from the average of them all.
RANGE = [
    ("very low register, deep bass notes, sub bass", "very high register, high treble notes, airy and thin"),
    ("very sparse, a single note now and then, long silences, minimal", "busy, many fast notes, dense and constant"),
]
ROLES = ["one long sustained drone note that never changes", "slow sustained pad chords in the background",
         "a simple low bass line, root notes", "a clear lead melody in the foreground",
         "an abstract texture, noise and grain, no notes", "a steady repeating rhythmic pulse",
         "bell tones, struck once and left to ring out"]


def write_axes(mc, out):
    def embed(text):
        return np.asarray(mc.embed(text, True, True, 0), dtype=np.float32).reshape(-1)

    axes = np.stack([embed(b) - embed(a) for a, b in POLES])
    artic = np.stack([embed(p) for p in PLAYED])
    artic -= artic.mean(axis=0)
    rng = np.stack([embed(hi) - embed(lo) for lo, hi in RANGE])
    role = np.stack([embed(r) for r in ROLES])
    role -= role.mean(axis=0)
    for filename, values, count in (("axes.f32", axes, 3), ("artic.f32", artic, 5), ("range.f32", rng, 2), ("role.f32", role, 7)):
        if values.shape != (count, 768) or not np.isfinite(values).all():
            raise ValueError(f"Invalid MusicCoCa vectors for {filename}")
        values.tofile(os.path.join(out, filename))
        print(filename, "written, lengths", [float(np.linalg.norm(a)) for a in values])
    n = [a / np.linalg.norm(a) for a in axes]
    print("axis cosines", float(n[0] @ n[1]), float(n[0] @ n[2]), float(n[1] @ n[2]))
    r = [v / np.linalg.norm(v) for v in rng]
    print("range cosines: register/space", float(r[0] @ r[1]), "register vs axes", [round(float(r[0] @ a), 2) for a in n], "space vs axes", [round(float(r[1] @ a), 2) for a in n])


if __name__ == "__main__":
    write_axes(musiccoca.MusicCoCa(), OUT)
