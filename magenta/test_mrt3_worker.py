"""Protocol and control checks without weights, MLX, microphone or speakers."""
import io
import json
import unittest
from unittest.mock import patch

import numpy as np
import mrt3_worker as mrt


def frame(payload):
    return mrt.LENGTH.pack(len(payload)) + payload


class SplitStream:
    """Simulate short reads, including a split length prefix."""

    def __init__(self, requests):
        self.incoming = io.BytesIO(b"".join(map(frame, requests)))
        self.sent = bytearray()

    def recv(self, count):
        return self.incoming.read(min(count, 3 if count <= 4 else 500))

    def sendall(self, data):
        self.sent.extend(data)


class Engine:
    def __init__(self):
        self.encoded = []
        self.calls = []

    def embed_style(self, text, use_mapper):
        self.encoded.append(text)
        return np.eye(1, 768, {"a": 0, "b": 1}[text])[0]

    def tokenize_style(self, vector):
        return vector[:3]

    def generate(self, wave, *, style, role, state):
        self.calls.append((style, role, state))
        return wave, len(self.calls)


class Audio:
    def __init__(self, x, rate):
        self.samples, self.num_samples = x, len(x)


class PlayerStub(mrt.Player):
    def __init__(self):
        self.waveform = Audio
        self.engine = Engine()
        self.reset()


class TestWorker(unittest.TestCase):
    def setUp(self):
        self.player = PlayerStub()

    def run_requests(self, *requests):
        stream = SplitStream(requests)
        with patch.object(mrt, "Player", return_value=self.player), patch.object(mrt, "np", np, create=True):
            try:
                mrt.serve(stream)
            except EOFError:
                pass
        return stream.sent

    def test_audio_and_style(self):
        x = np.linspace(-1, 1, 3840, dtype="<f4").tobytes()
        cfg = {"drums": False, "slots": [
            {"weight": .75, "text": "a", "text2": "b", "mix": 1},
            {"weight": .25, "embedding": [0, 0, 1] + [0] * 765},
        ]}
        style = b"S" + json.dumps(cfg).encode()
        hold = b'S{"drums":true,"slots":[]}'
        sent = self.run_requests(style, b"A" + x, style, b"A" + x, hold, b"R", b"A" + x)
        self.assertEqual(sent, b"".join(map(frame, [b"READY", b"OK", x, b"OK", x, b"OK", b"OK", x])))
        engine = self.player.engine
        self.assertEqual(engine.encoded, ["a", "b"])
        self.assertEqual([c[2] for c in engine.calls], [None, 1, None])
        self.assertEqual([c[1] for c in engine.calls], ["bass+other"] * 2 + ["bass+drums+other"])
        for vector, _, _ in engine.calls:
            np.testing.assert_allclose(vector, np.array([0, 3, 1]) / np.sqrt(10))

    def test_rejects_bad_inputs(self):
        for request in (b"A", b"Sprivate", b'S{"drums":true,"slots":[{"weight":-1}]}',
                        b"A" + np.full(3840, np.nan, dtype="<f4").tobytes()):
            sent = self.run_requests(request)
            self.assertIn(b"ERROR", sent)
            self.assertNotIn(b"private", sent)
        self.assertEqual(self.player.engine.calls, [])


if __name__ == "__main__":
    unittest.main()
