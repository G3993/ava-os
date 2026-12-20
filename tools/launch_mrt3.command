#!/bin/bash
# Start the optional MRT3 backend from a checkout or the Mac preview folder.
set -eu
cd "$(dirname "$0")"
if [ ! -d "AVA OS.app" ]; then cd ..; fi
root="$PWD"
app="$root/AVA OS.app/Contents/MacOS/AVA OS"
if [ ! -x "$app" ]; then app="$root/build/AVA OS.app/Contents/MacOS/AVA OS"; fi
if [ ! -x "$app" ]; then echo "Build AVA OS first. See README.md."; exit 1; fi

if [ -z "${AVA_MRT3_PYTHON:-}" ]; then
    for py in "$root/.venv/bin/python" "$HOME/magenta-rt/.venv/bin/python" "$HOME/Jammer/.venv/bin/python"; do
        if [ -x "$py" ]; then export AVA_MRT3_PYTHON="$py"; break; fi
    done
fi
# The native engine (libava_a2a.dylib) needs no Python to play; without it the Python worker does.
native="$HOME/Library/Application Support/AVA OS/magenta/libava_a2a.dylib"
if [ ! -f "$native" ] && [ ! -x "${AVA_MRT3_PYTHON:-}" ]; then
    echo "Set AVA_MRT3_PYTHON to the full path of the Python with magenta-rt[mlx]. See README.md."
    exit 1
fi
if [ -z "${AVA_CUE_HOME:-}" ] && [ -f "$HOME/cue/src/cue_harness/__init__.py" ]; then
    export AVA_CUE_HOME="$HOME/cue"
fi
assets="${MAGENTA_HOME:-$HOME/Documents/Magenta}/magenta-rt-v3"
if [ ! -f "$assets/models/mrt3_base/mrt3_base.mlxfn" ]; then
    echo "In the Magenta environment run mrt models init and mrt models download mrt3_base."
    exit 1
fi
styles="$HOME/Library/Application Support/AVA OS/magenta/mrt3"
if [ ! -s "$styles/axes.f32" ] || [ ! -s "$styles/artic.f32" ] ||
   [ "$(find "$styles" -maxdepth 1 -name 'txt_*.emb' -type f | wc -l)" -lt 76 ]; then
    if [ -x "${AVA_MRT3_PYTHON:-}" ]; then "$AVA_MRT3_PYTHON" -B "$root/tools/prepare_mrt3_styles.py"
    else echo "The sound grid needs prepared styles: set AVA_MRT3_PYTHON once and run this again."; fi
fi
export AVA_MRT3=1 AVA_MODE=2 AVA_ARTIFACT_TAB=3
exec "$app" "$@"
