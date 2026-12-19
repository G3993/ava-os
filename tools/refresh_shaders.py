#!/usr/bin/env python3
"""Bring the newer ShaderClaw3 shaders into the AVA OS library (shaders/).

Adds what the library does not have yet; never touches a shader it already
has, and never adds anything Lu deleted in the app
(~/Library/Application Support/AVA OS/deleted_shaders.txt, matched by id and
by file name so a renumbered shader cannot slip back in).

    python3 tools/refresh_shaders.py            # add
    python3 tools/refresh_shaders.py --dry      # only say what would be added
"""
import json, os, re, shutil, sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.expanduser("~/ShaderClaw3/shaders")
DST = os.path.join(HERE, "shaders")
DELETED = os.path.expanduser("~/Library/Application Support/AVA OS/deleted_shaders.txt")
dry = "--dry" in sys.argv

def iid(e):
    try: return int(e.get("id", 0))
    except (TypeError, ValueError): return 0   # same as the app's atoi

old = json.load(open(os.path.join(DST, "manifest.json")))
new = json.load(open(os.path.join(SRC, "manifest.json")))
deleted = set()
if os.path.exists(DELETED):
    deleted = {int(x) for x in open(DELETED).read().split() if x.lstrip("-").isdigit()}

have_files = {e.get("file") for e in old}
have_ids = {iid(e) for e in old}
deleted_files = {e.get("file") for e in old if iid(e) in deleted}

added, skipped = [], []
for e in new:
    f = e.get("file", "")
    if f in have_files: continue
    why = None
    if e.get("hidden"): why = "hidden"
    elif not f.endswith(".fs"): why = "not a .fs shader"
    elif not os.path.exists(os.path.join(SRC, f)): why = "file missing"
    elif iid(e) in deleted or f in deleted_files: why = "deleted by Lu"
    elif iid(e) == 0 or iid(e) in have_ids: why = "id clash"
    elif re.search(r'"TYPE"\s*:\s*"text"', open(os.path.join(SRC, f), errors="ignore").read(8192)): why = "text shader"
    if why: skipped.append((f, why)); continue
    added.append(e); have_files.add(f); have_ids.add(iid(e))

for e in added:
    if not dry: shutil.copy2(os.path.join(SRC, e["file"]), os.path.join(DST, e["file"]))
if added and not dry:
    with open(os.path.join(DST, "manifest.json"), "w") as fh:
        json.dump(old + added, fh, indent=1, ensure_ascii=False)
        fh.write("\n")
print(f"{'would add' if dry else 'added'} {len(added)} shaders; library now {len(old) + len(added)} entries")
from collections import Counter
for why, n in Counter(w for _, w in skipped).items(): print(f"  left out: {n} ({why})")
