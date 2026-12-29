# AVA OS

Live vibroacoustic engine for the AVA octagon at [Audio Visual Artifacts](https://www.avartifacts.com), Greenpoint, Brooklyn.

AVA OS listens to whatever the computer is playing and turns it into five body-zone vibration channels in real time, HEAD, HEART, BELLY, ROOT and FEET, plus the stereo music feed, all on one multichannel audio interface. The octagon on screen is also a playable pad controller, a tuner, and a MIDI controller, with 200+ audio-reactive shader backgrounds for a projector.

**Download:** [avartifacts.com/ava-os](https://www.avartifacts.com/ava-os.html) · macOS (Apple silicon) and Windows builds on the [releases page](../../releases).

## What it does

- **System audio in.** macOS: a global process tap (macOS 14.4+). Windows: WASAPI loopback of the default output.
- **Engine.** The bed is tuned to the music's lowest pitch, doubled: a time-domain tracker (YIN on the bass band) measures the fundamental of the lowest note sounding, the rings play 2·f0 octave-folded into 40-80 Hz and the feet carry the fundamental itself. Pulses come from a sample-accurate low-end transient detector (kick / bass pluck), tempo from spectral-flux autocorrelation. On top: breath-following dynamics, brainwave entrainment pulses (delta to gamma), body sweeps and zone accents. `src/engine.cpp`, `src/analysis.cpp`.
- **Pads.** Click, drag or MIDI-strike any ring. Voices: PURE, WHALE, QUAKE, HEART, PURR, DROP. Press-and-hold swells.
- **Routing.** Music pair, optional surround pair, one or two output channels per zone, per-zone trim, solo one ring.
- **HEALTH.** Interface status, per-channel output meters, TEST ALL ZONES sweep, ISOLATE RING solo, PING any jack, transducer thermal guard.
- **TUNER.** Five zone orbs on a 20 to 200 Hz ruler, just-intonation presets, drones, MIDI out as the "AVA OS Octagon" virtual port (macOS).
- **Visuals.** Shader library in `shaders/` (ISF-style fragment shaders with `manifest.json`), audio-reactive, send-to-display for a second screen.

Default routing on a Behringer UMC1820:

| Zone | Output |
|---|---|
| Music / speakers | 1-2 |
| FEET (center pad) | 4 |
| BELLY | 5 |
| ROOT | 6 |
| HEART | 7 |
| HEAD | 9 + 10 |

## Build

Requirements: CMake 3.20+, a C++17 compiler. Dependencies (GLFW, Dear ImGui, nlohmann/json, miniaudio) are fetched by CMake.

macOS (Apple silicon, macOS 14.4 SDK or newer):

```
cmake -B build
cmake --build build -j8
open "build/AVA OS.app"
```

Windows, cross-compiled from macOS or Linux with mingw-w64:

```
cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake
cmake --build build-win -j8
```

Packaging: `package.sh` (macOS zip) and `package-win.sh` (Windows zip with `shaders/` next to the exe).

## Command-line checks

All run headless against the first interface with 7+ outputs.

```
"AVA OS" --selftest              # engine + system-audio tap
"AVA OS" --routetest UMC1820     # every zone reaches its channel, solo leaks nothing
"AVA OS" --padtest               # replicate an octagon click on each ring
"AVA OS" --ping 9 10 --secs 8    # raw 45 Hz burst on given outputs (find a jack by feel)
```

## Layout

```
src/main.cpp        UI (Dear ImGui), octagon, tuner, health, MIDI map, CLI tests
src/engine.*        vibroacoustic engine, pad synth, FX bus
src/analysis.*      lowest-pitch (YIN) / onset / tempo / key analysis
src/audio_mix.cpp   shared output mixer: routing, solo, thermal guard, ping, meters
src/audio_out.*     macOS CoreAudio output      src/audio_win.cpp  Windows miniaudio output
src/capture_tap.*   macOS system-audio tap      src/midi_in.mm, midi_out.mm  CoreMIDI
src/shaderhost.*    shader background renderer
shaders/            shader library + manifest.json
ipad/               iPad port (audio only)
```

## Notes for agents

Everything the app needs is in this repo. Settings live in `~/Library/Application Support/AVA OS` on macOS and next to the exe on Windows. There is no network access. The macOS build is ad-hoc signed; see the download page for the Gatekeeper steps.

## Magenta (Artifact > Create)

The tab is now called Create (Artifact opens on it). The notes below describe the engine; the faders
and scenes became the composer: instruments, a journey curve, the sound grid and the LIVE page.

Google's Magenta RealTime 2 runs inside the app as a music source: six sources (recordings it has
listened to, and text descriptions) are blended by faders, scenes glide between blends, and MIDI
keys or the octagon's pads give it a harmony to follow. Its stereo takes the place of the tapped
music, so the engine makes the five zones from it. Apple Silicon only; without the library or the
weights the tab says what is missing.

- Engine: `magenta/` is a C bridge over `magentart::core` (`libava_magenta.dylib`), opened at run
  time by `src/magenta_src.cpp`. Build it inside a clone of github.com/magenta/magenta-realtime:
  append `add_subdirectory(<repo>/magenta ava_magenta)` to its CMakeLists, then
  `cmake --build build --target ava_magenta` (needs Xcode's Metal Toolchain), and copy
  `libava_magenta.dylib` + `mlx.metallib` to `~/Library/Application Support/AVA OS/magenta/`.
- Weights: `pip install "magenta-rt[mlx]"`, `mrt models init`, `mrt models download mrt2_base`
  (into `~/Documents/Magenta/magenta-rt-v3`).
- Recordings: `tools/make_ava_presets.py "Name=/path/music_stem.wav"` writes `<id>.emb` (the style of the
  whole track) and `<id>.prefill.f32` (its strongest 24 s, for Continue) into the same folder.
- Sound space: `tools/make_sound_axes.py` writes `axes.f32` and `artic.f32` (the grid's three directions and
  the five ways of playing); `tools/make_text_styles.py <file of descriptions, one a line>` writes a
  ready-made `txt_<hash>.emb` for each menu description so nothing is encoded while a piece plays.
  Run both in the Magenta RealTime Python environment.
- MIDI defaults: CC 77-82 the six faders, 83 wander, 84 level, 13/14 hold to sources/notes,
  notes 24-31 the eight scenes, notes 48+ the harmony. Learn rebinds any of them.
- `AVA_MAGENTA_AUTOPLAY=1` loads and plays on launch and logs level and timing to stderr.

### Optional MRT3 with Cue (Apple Silicon)

**Native engine.** With `libava_a2a.dylib` beside `libava_magenta.dylib` in
`~/Library/Application Support/AVA OS/magenta`, MRT3 runs inside the app on the processor of
Google's own "MRT3 - Hello A2A" app instead of the Python worker below, and `AVA_MRT3=1` is
all a launch needs (`AVA_MRT3_BACKEND=python` keeps the worker). Build it in the Magenta
RealTime tree, which includes this repository's `magenta/` folder:
`cmake --build magenta-realtime/build --target ava_a2a`, then copy the library over.
LIVE gains three controls: PLAYS (auto, or any of drums, bass, other), STYLE (the
instruments, or what the mic hears) and OFFSET (how early its sound is let out, in ms).
Cue's typed commands then use the system Python. The rest of this section is the worker.

**Cue** (the field at the foot of the COMPOSITION card) works in MRT2 and MRT3 alike: it is
one bundled script, `cue_director.py`, run by `AVA_MRT3_PYTHON` or else `/usr/bin/python3`,
with nothing but the standard library. A Cue checkout (`AVA_CUE_HOME`) is optional. Enter or
the round arrow sends; the lines under the field say what it is doing and what the last cues did.

**Changing the model in the app.** The MRT2 / MRT3 tag on the soundwave (under PLAY) opens a
menu; picking the other model writes `model.txt` in the app's support folder and restarts
AVA OS. `AVA_MRT3` / `AVA_MRT3_PYTHON` on the launch line still win over that file.

The usual launch still uses MRT2. To try the local audio-to-audio backend, build as above.
Use a Python environment with MLX and `MagentaRTA2AMlxfn` (tested with Python 3.12 and
`magenta-rt[mlx]==3.0.0`). In that environment, from the repository root:

```sh
mrt models init
mrt models download mrt3_base
export AVA_MRT3_PYTHON="$(command -v python)"
"$AVA_MRT3_PYTHON" -B tools/prepare_mrt3_styles.py
# Optional for a local Cue checkout containing src/cue_harness:
# export AVA_CUE_HOME="/absolute/path/to/cue"
app="build/AVA OS.app/Contents/MacOS/AVA OS"
AVA_MODE=2 "$app"
```

After building and downloading the weights, you can also double-click
`tools/launch_mrt3.command`. It looks for Python in the repository's `.venv` or
`~/Jammer/.venv`, checks for a local Cue checkout at `~/cue`, and prepares missing styles.

The preparation step generates the built-in styles, grid axes and articulations under
`~/Library/Application Support/AVA OS/magenta/mrt3`. It reads the public catalog in
`src/main.cpp`. Keep styles, session files, model weights and recordings outside Git.
MRT3 has its own instrument session, arrangement and LIVE preferences. It uses the standard
`~/Documents/Magenta/magenta-rt-v3` model directory. It does not require the MRT2 dylib.

In **Artifact → Create**, press **PLAY**. **LIVE → FOLLOW** opts into sending the dry mic to
the local model and starts the mic if needed. FOLLOW starts off on every launch. With it off
the model receives silence. HEAR controls direct monitoring and FEEL controls the mic's
separate path into the zone engine. Use headphones to keep speaker audio out of the mic.
The note display is a tuner. MRT3 gets audio, including timing and chords. MIDI keys and
pads can gate TOUCH, but do not supply pitch instructions. Key steering, MIRROR, file
continuation and Spotify learning remain on the MRT2 path.

Type one direction in the Cue field and press Return. The local command rules run through
`cue_harness` when installed, with the same vocabulary available standalone. There is no
speech transcription or remote language model. The director sees catalog names and current
controls. Private parts use numbered aliases. Manual edits supersede pending requests.
Cue cannot change bed settings, output routing or the headphone CUE control.

| Try in Forest Morning | Result |
| --- | --- |
| Bring in the percussion | Raise the existing part from zero and enable drums. |
| Add a low cello | Put a built-in sound in the first free slot. |
| Set cello to 65% | Set relative style weight. |
| Let it come in waves | Change when the selected part contributes. |
| Make cello more intense | Move one step on the grid. |
| Pluck it | Change articulation. |
| Increase intensity | Bend the upcoming journey, affecting style and loudness. |
| Loop four bars | Grab generated stereo into a free LIVE loop. Eight bars also works. |
| Set loop one to half | Set recorded loop gain to 50%. |

Instrument weights combine with the journey description into **one generated stereo mix**.
A zero weight removes that prompt's influence. A sound can persist in the music. If all
weights reach zero the last blend is held. Loop levels control recorded audio directly.
The bed still responds to the resulting mix. A loop uses a two-second bar if tempo is unclear.

The bundled helper exchanges 40 ms blocks of 48 kHz stereo over a private socket. The mixer
uses bounded queues and waits for eight generated blocks before playback. This adds audible
latency. A gap triggers another prefill. Check Low Power Mode if generation falls behind.

To test without starting the tap, a mic or an output device, use the same shell as above:

```sh
"$AVA_MRT3_PYTHON" -B magenta/test_cue_director.py
"$AVA_MRT3_PYTHON" -B magenta/test_mrt3_worker.py
"$AVA_MRT3_PYTHON" -B magenta/mrt3_worker.py --selftest
"$app" --mrt3test
```

The comparison repeats a synthetic take, then varies the guide pitch and style weights
separately. The app test requires the prepared styles. It submits all eight actions during
14 seconds of paced callbacks and checks the audio, controls and loop gain. Pass
`--mrt3test --long` for a full minute. The test starts with FOLLOW off and enables the
synthetic input after 2.5 seconds. Neither test
evaluates the musical result by ear or the response of a physical bed.

## Create: supporting players, parts, and the score (2026-12-22)

- **LIVE > SUPPORT** (`src/jam_support.h`): hears the mic, takes out the part of it that is the model coming back
  through the room, and steps back while a person plays. Leads / supports, SIT OUT, and `...` for the amounts.
  Test: `c++ -std=c++17 -O2 -Isrc tests/jam_support_test.cpp -o t && ./t <passage.prefill.f32> <mic bleed 0..1> <player dB>`.
- **RANGE** in an instrument's panel: role, notes, a held note of its own, how much it plays, and its box on the grid
  (option-drag draws it). Needs `range.f32` and `role.f32`: run `tools/make_sound_axes.py`.
- **The score** under the bed: a lane per instrument (drag an end to say when it enters or leaves), what is NEXT,
  COMING (the next two minutes), RING (the piece as a circle round the bed), LOOP (the end bends to the start).
- **Visual**: previews are made in a hidden host of their own, never in the visual that is on.

## Artifact pages (2026-12-27)

Create, Tune and OmniSynth share one kit, `src/artifact_ui.inc`: solid white is the one main action, grey with an outline is what is
chosen, one slider, one card title, one blue for a body zone, and the body always head to feet. Use it for any new page here.
On Create, pick a journey (or use the arrow keys) and its length; Begin (or Return) starts it playing.

Tune is `src/resonance.inc`: drag a numbered dot to tune its ring (shift: finer), right-click a dot or a ring to hold it.

## Orbits (2026-12-27)

Artifact > ORBITS: planets go round the five rings and sound, and are felt on their ring, when they pass a gate or each other.
Sound engine `src/orbit_synth.h`, page `src/orbit_ui.inc`, tests `tests/orbit_synth_test.cpp` and `tests/orbit_mix_test.cpp`.
Own code; the idea comes from Orbitonic by voboku (no license given: never copy its code, name or art). Recordings go to
Music > AVA OS, the scene to `orbits.txt`. Your own sound files load on the Mac only; Windows uses sounds made in code.

## OmniSynth (2026-12-26)

Artifact > OMNISYNTH turns the octagon into an instrument: a ring is a part of the body and an octave (feet in the middle,
head at the rim), a side is a note of the scale. Every note is heard, and felt on its own ring as the same sound moved
down into the band that ring can move. `src/omni_synth.h` (sound), `src/omni_ui.inc` (page).

- Press and slide, or keys `1-8`, `Q-I`, `A-K`, `Z-,` for head, heart, belly, butt. A MIDI keyboard plays its real notes.
- **Lights**: one travels round each ring at its own pace, along a path taken from the original OmniSynth songs. Space, or the middle.
- Nine sounds, one for the whole body or a different one on each ring. Settings are kept in `omni.txt`.
- Ported from [omnisynth-dsp](https://github.com/omniaura/omnisynth-dsp) (Apache 2.0): see `third_party/omnisynth-dsp`.
- Tests: `tests/omni_synth_test.cpp`, `tests/omni_mix_test.cpp`. Screenshots: `AVA_MODE=3 AVA_OMNI_DEMO=1 AVA_SHOT=x.ppm`.
