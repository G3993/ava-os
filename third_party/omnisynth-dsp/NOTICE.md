# OmniSynth DSP

The OMNISYNTH page contains sounds (patches tone1 to tone8 and tone910) and note patterns (song1, song2) ported from
OmniSynth DSP by Omar Barazanji / OmniAura: https://github.com/omniaura/omnisynth-dsp

Licensed under the Apache License, Version 2.0 (LICENSE.md in this folder). That license covers the ported parts;
the rest of AVA OS stays under its own license.

Changes: rewritten from SuperCollider to C++ (`src/omni_synth.h`); levels evened out; one control per sound; a reverb;
a second, felt copy of each note in the 10-80 Hz band of its body zone; patterns turned into paths around the octagon.
tone9 is the same sound as tone7 and was left out.

No code from https://github.com/omniaura/omnisynth (AGPL-3.0) is used.
