"""Local Magenta RealTime 3 worker for Create. No device or file audio I/O.

FD 3 carries private length-prefixed requests and replies. Each A request sends
one dry 40 ms stereo block and receives one generated block. S changes the
instrument blend without resetting the musical context, R starts a new context.
"""
from functools import lru_cache
import json
import math
import os
from pathlib import Path
import socket
import struct
import sys
from time import perf_counter

RATE = 48000
FRAMES = 1920
AUDIO_BYTES = FRAMES * 2 * 4
LENGTH = struct.Struct("<I")
MAX_MESSAGE = 512 * 1024


def receive(sock, count):
    data = bytearray()
    while len(data) < count:
        part = sock.recv(count - len(data))
        if not part:
            raise EOFError
        data.extend(part)
    return data


def send(sock, payload):
    sock.sendall(LENGTH.pack(len(payload)) + payload)


def fraction(value):
    if type(value) not in (float, int) or not 0 <= value <= 1:
        raise ValueError("expected fraction")
    return value


def unit(vector):
    vec = np.asarray(vector, dtype=np.float32)
    length = np.linalg.norm(vec)
    if vec.shape != (768,) or not math.isfinite(length) or length < 1e-7:
        raise ValueError("invalid style vector")
    return vec / length


class Player:
    def __init__(self):
        # Delay imports until the control socket is available to report errors.
        global np
        import numpy as np
        from magenta_rt import MagentaRTA2AMlxfn, audio

        root = Path(os.environ.get("MAGENTA_HOME", Path.home() / "Documents/Magenta")) / "magenta-rt-v3"
        if not all((root / name).is_file() for name in (
            "models/mrt3_base/mrt3_base.mlxfn",
            "models/mrt3_base/mrt3_base_state.safetensors",
            "resources/spectrostream/spectrostream_encoder_step.mlxfn",
            "resources/musiccoca/text_encoder.tflite",
        )):
            raise FileNotFoundError
        self.waveform = audio.Waveform
        self.engine = MagentaRTA2AMlxfn(
            size="mrt3_base", temperature=1.0, top_k=30,
            cfg_scales={"musiccoca": 1.4, "audio": 0.6, "role": 3.6},
        )
        self.style({"slots": [{"text": "gentle instrumental music", "weight": 1}],
                    "drums": True})
        self.reset()
        for _ in range(6):
            self.step(bytes(AUDIO_BYTES))
        self.reset()

    def reset(self):
        self.state = None
        self.empty = 0

    @lru_cache(maxsize=128)
    def text_vector(self, text):
        if not isinstance(text, str) or not text.strip() or len(text) > 1024:
            raise ValueError("invalid instrument")
        return unit(self.engine.embed_style(text, use_mapper=True))

    def style(self, config):
        parts = config["slots"]
        drums = config["drums"]
        if type(drums) is not bool or not isinstance(parts, list) or len(parts) > 6:
            raise ValueError("invalid blend")
        blend = np.zeros(768, dtype=np.float32)
        total = 0
        for part in parts:
            weight = fraction(part["weight"])
            if not weight:
                continue
            if "embedding" in part:
                # AVA has already applied the sound grid and articulation.
                vec = unit(part["embedding"])
            else:
                vec = self.text_vector(part["text"])
                if part.get("text2"):
                    mix = fraction(part.get("mix", 0.5))
                    vec = unit((1 - mix) * vec + mix * self.text_vector(part["text2"]))
            blend += weight * vec
            total += weight
        # Match Create: all faders down holds the previous blend.
        if total >= 1e-4:
            self.tokens = self.engine.tokenize_style(unit(blend)).tolist()
        self.role = "bass+drums+other" if drums else "bass+other"

    def step(self, block):
        samples = np.frombuffer(block, dtype="<f4").reshape(FRAMES, 2)
        if not np.isfinite(samples).all():
            raise ValueError("nonfinite input")
        audio, self.state = self.engine.generate(
            self.waveform(np.clip(samples, -1, 1), RATE),
            state=self.state, style=self.tokens, role=self.role,
        )
        if not audio.num_samples:
            self.empty += 1
            return bytes(AUDIO_BYTES)
        output = np.asarray(audio.samples, dtype="<f4")
        if output.shape != (FRAMES, 2) or not np.isfinite(output).all():
            raise ValueError("invalid generated audio")
        return np.clip(output, -1, 1).tobytes()


def serve(sock):
    try:
        player = Player()
    except ImportError:
        send(sock, b"ERROR Install magenta-rt[mlx] in the selected Python environment")
        return 1
    except FileNotFoundError:
        send(sock, b"ERROR Missing MRT3 resources or mrt3_base weights")
        return 1
    except Exception:
        send(sock, b"ERROR MRT3 model initialization failed")
        return 1

    send(sock, b"READY")
    while True:
        size, = LENGTH.unpack(receive(sock, LENGTH.size))
        if not 0 < size <= MAX_MESSAGE:
            send(sock, b"ERROR Invalid request size")
            return 1
        message = receive(sock, size)
        try:
            if message == b"R":
                player.reset()
                reply = b"OK"
            elif message[:1] == b"S":
                player.style(json.loads(message[1:]))
                reply = b"OK"
            elif message[:1] == b"A" and size == AUDIO_BYTES + 1:
                reply = player.step(memoryview(message)[1:])
            else:
                send(sock, b"ERROR Unknown request or wrong audio block size")
                return 1
        except Exception:
            # Do not echo request contents or private style names.
            send(sock, b"ERROR MRT3 generation or style update failed")
            return 1
        send(sock, reply)


def selftest():
    """Repeat a take, change the guide, then change only the style weights."""
    import mlx.core as mx

    start = perf_counter()
    player = Player()
    def set_drums(weight):
        player.style({"slots": [{"text": "brushed drums", "weight": weight},
                                {"text": "upright bass", "weight": 1 - weight}], "drums": True})

    set_drums(0.4)
    setup = perf_counter() - start
    times, outputs, empty = [], [], []
    count = 75
    change_at = 15
    for take in ("first", "repeat", "pitch", "weight"):
        player.reset()
        set_drums(0.4)
        # The exported graph's sampler key is part of its initial state.
        mx.random.seed(42)
        np.random.seed(42)
        blocks = []
        for i in range(count):
            t = (np.arange(FRAMES) + FRAMES * i) / RATE
            if take == "weight" and i == change_at:
                set_drums(0.95)
            hz = 330 if take == "pitch" and i >= change_at else 220
            note = 0.15 * np.sin(2 * np.pi * hz * t) * np.exp(-4 * (t % 0.4))
            source = np.column_stack((note, note)).astype("<f4").tobytes()
            tick = perf_counter()
            output = player.step(source)
            times.append(1000 * (perf_counter() - tick))
            blocks.append(np.frombuffer(output, dtype="<f4"))
        outputs.append(np.stack(blocks))
        empty.append(player.empty)
    first, replay, changed, fader = outputs

    def rms(x):
        return float(np.sqrt(np.mean(x ** 2)))

    repeat = rms(first - replay)
    prefix = max(rms(first[:change_at] - x[:change_at]) for x in (changed, fader))
    weight_delta = rms(first[change_at:] - fader[change_at:])
    difference = rms(first[change_at:] - changed[change_at:])
    print(json.dumps({
        "setup_s": setup, "blocks_per_take": count, "empty_blocks": empty,
        "over_40ms": sum(t > 40 for t in times),
        "step_ms_p50_p95_max": np.percentile(times, [50, 95, 100]).tolist(),
        "rms": [rms(x) for x in outputs], "repeat_delta": repeat,
        "common_prefix_delta": prefix, "changed_input_delta": difference, "weight_delta": weight_delta,
    }))
    # Variable same-input output makes this test inconclusive. Do not
    # interpret it as evidence that the changed pitch caused a response.
    if (repeat or prefix or min(difference, weight_delta) < 1e-5
            or max(empty) > 2 or min(map(rms, outputs)) < 1e-5):
        raise SystemExit("MRT3 input comparison failed or inconclusive")


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        selftest()
    else:
        try:
            with socket.socket(fileno=3) as channel:
                raise SystemExit(serve(channel))
        except (EOFError, ConnectionError):
            pass
