"""Run with python3 magenta/test_cue_director.py. No audio or model needed."""
import json
import subprocess
import sys
import unittest
from unittest.mock import patch

import cue_director as director


CELLO = "warm legato cello, low register"


class DirectorTests(unittest.TestCase):
    def setUp(self):
        names = ["fingerpicked acoustic guitar", "bansuri flute", "field recording of rain",
                 "hand percussion, congas and shakers"]
        parts = [dict(slot=i, name=name, percent=p, leaving=False, shapes=True)
                 for i, (name, p) in enumerate(zip(names, (60, 40, 25, 0)), 1)]
        self.s = dict(revision=1, parts=parts, selected=2, free=True, playing=True,
                      available=[CELLO, "low cello drone in C, bowed and sustained", "muted trumpet"],
                      loops=[1, 3], loop_levels=[100, 0, 30, 0], free_loop=True)

    def request(self, words):
        return director.respond(json.dumps({"words": words, "surface": self.s}))

    def expect(self, words, tool, **args):
        self.assertEqual(self.request(words), {"tool": tool, "arguments": args}, words)

    def refuse(self, *commands):
        for words in commands:
            reply = self.request(words)
            self.assertEqual(set(reply), {"tool", "reason"}, words)
            self.assertEqual(reply["tool"], "observe.pass")
            self.assertTrue(reply["reason"])

    def test_session(self):
        self.expect("Bring in the hand percussion!", "instrument.weight", slot=4, percent=30)
        self.expect("more flute", "instrument.weight", slot=2, percent=55)
        self.expect("Add a low cello", "instrument.add", sound=CELLO)
        self.s["parts"].append(dict(slot=5, name=CELLO, percent=50, leaving=False, shapes=True))
        self.s.update(selected=5, free=False, revision=2)
        self.refuse("add a trumpet", "add a low cello")
        self.expect("Let it come in waves", "instrument.when", slot=5, mode="waves")
        self.expect("make the cello more intense", "instrument.step", slot=5, toward="intense")
        self.expect("Pluck it", "instrument.articulation", slot=5, style="pluck")
        self.expect("lift the piece", "journey.bend", direction="up")
        self.expect("ease it down", "journey.bend", direction="down")
        self.expect("Loop that", "loop.grab", bars=4)
        self.expect("loop the last eight bars", "loop.grab", bars=8)
        self.expect("Take loop one down to a quarter", "loop.level", slot=1, percent=25)
        self.expect("less loop 3", "loop.level", slot=3, percent=15)
        self.expect("mute the flute", "instrument.weight", slot=2, percent=0)

    def test_adding_and_recalling(self):
        brushes = "brushed jazz drums"
        drums, bass, piano = "tight acoustic drum kit", "walking upright bass", "grand piano, romantic"
        self.s["available"].extend([brushes, "808 drum machine", "acid bassline", "felt piano, sparse",
                                    drums, bass, piano])
        for family, sound in (("drums", drums), ("bass", bass), ("piano", piano), ("cello", CELLO)):
            self.expect("add " + family, "instrument.add", sound=sound)
        words = "Bring the drums back with brushes."
        self.expect(words, "instrument.add", sound=brushes)
        self.s["free"] = False
        self.refuse(words)
        self.s["available"].remove(brushes)
        self.s["parts"].append(dict(slot=5, name=brushes, percent=0, leaving=False, shapes=False))
        self.expect(words, "instrument.weight", slot=5, percent=30)
        self.s["parts"][-1]["percent"] = 30
        self.refuse(words)
        self.s["parts"][-1].update(percent=0, leaving=True)
        self.refuse(words)

    def test_intensity(self):
        self.expect("increase intensity", "journey.bend", direction="up")
        self.expect("decrease the intensity", "journey.bend", direction="down")
        self.expect("make the music less intense", "journey.bend", direction="down")
        self.refuse("increase the intensity of the bed", "increase the intensity of the cello")
        cello = dict(slot=5, name=CELLO, percent=50, leaving=False, shapes=True)
        self.s["parts"].append(cello)
        for words in ("Increase the intensity of the cello", "raise cello intensity"):
            self.expect(words, "instrument.step", slot=5, toward="intense")
        for words in ("decrease intensity of the cello", "lower the cello's intensity",
                      "make the cello less intense"):
            self.expect(words, "instrument.step", slot=5, toward="soft")
        cello["shapes"] = False
        self.refuse("increase the intensity of the cello")

    def test_ineligible(self):
        self.refuse("", "don't mute the flute", "set the bed to 90", "headphones cue",
                    "raise the master", "set flute to 101%", "add a violin", "loop 16 bars",
                    "turn loop 2 down to 0", "mute the loop", "more flute and mute guitar")
        self.s["parts"][1]["shapes"] = False
        self.refuse("pluck it", "make flute more intense")
        self.s["parts"][1]["leaving"] = True
        self.refuse("more flute", "let it come in waves")
        self.s.update(selected=0, free_loop=False)
        self.refuse("pluck it", "loop that")
        self.s.update(playing=False, free_loop=True)
        self.refuse("loop that", "mute loop one")

    def test_closed_schema(self):
        tools = director.music_tools(self.s)
        for args in (dict(slot=True, percent=30), dict(slot=6, percent=30),
                     dict(slot=1, percent=20, bed=1), dict(slot=1, percent=-1)):
            with self.assertRaises(ValueError):
                director.validate(tools, "instrument.weight", args)

    def test_without_cue(self):
        with patch.object(director, "cue", None):
            for scenario in (self.test_session, self.test_ineligible, self.test_adding_and_recalling,
                             self.test_intensity):
                self.setUp()
                scenario()

    def test_line_protocol(self):
        line = json.dumps({"words": "loop that", "surface": self.s})
        out = subprocess.check_output([sys.executable, "-u", director.__file__],
                                      input="invalid\n" + line + "\n", text=True, timeout=15)
        first, second = map(json.loads, out.splitlines())
        self.assertEqual(first["tool"], "observe.pass")
        self.assertEqual(second, {"tool": "loop.grab", "arguments": {"bars": 4}})


if __name__ == "__main__":
    unittest.main()
