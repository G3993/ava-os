# The words an axis of an instrument can run between (Create, the 3D graph). styles.f32: one 768-float style vector each,
# in the order of MagentaSrc::kStyles. An axis is the difference of the two words chosen for its ends. Run in ~/magenta-rt/.venv.
import os, numpy as np
STYLES = [
    "dark, muffled, low, shadowy", "bright, brilliant, shining, high", "still, sustained, slow, motionless drone", "moving, rhythmic, pulsing, fast",
    "close, intimate, dry, small room", "far away, distant, vast reverberant space", "warm, round, mellow, cozy", "icy, cold, glassy, crystalline",
    "soft, gentle, delicate, quiet", "rough, gritty, distorted, harsh", "deep, heavy, sub bass, weighty", "airy, light, breathy, weightless",
    "calm, peaceful, relaxing, meditative", "wild, chaotic, frantic, intense", "dreamy, hazy, ethereal, blurred", "raw, direct, unprocessed, plain",
    "sparse, minimal, few notes, long silences", "full, rich, dense, layered", "sad, melancholic, minor key", "joyful, happy, uplifting, major key",
    "acoustic, organic, wooden, natural", "electric, electronic, synthetic, synthesizer",
]
def write_styles(mc, out):
    v = np.stack([np.asarray(mc.embed(t, True, True, 0), dtype=np.float32).reshape(-1) for t in STYLES])
    if v.shape != (len(STYLES), 768) or not np.isfinite(v).all(): raise ValueError("bad style vectors")
    v.tofile(os.path.join(out, "styles.f32"))
    d = [float(np.linalg.norm(v[i + 1] - v[i])) for i in range(0, len(STYLES), 2)]
    print("styles.f32 written", v.shape, "pair distances", [round(x, 2) for x in d])
if __name__ == "__main__":
    from magenta_rt import musiccoca
    write_styles(musiccoca.MusicCoCa(), os.path.expanduser("~/Library/Application Support/AVA OS/magenta"))
