"""Run python tools/prepare_mrt3_styles.py in the MRT3 environment on the Mac."""

import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory

from magenta_rt import musiccoca

from make_sound_axes import OUT, write_axes
from make_text_styles import write_texts


def public_texts(source):
    # main.cpp uses one initializer per line. Skip each display name, keeping
    # the exact sound and mood descriptions AVA hashes when looking up a style.
    texts = []
    for name, width in (("kMagBank", 7), ("kMagMoods", 6)):
        block = re.search(rf"\b{name}\[\]\s*=\s*\{{(.*?)^\}};", source, re.M | re.S)
        if not block or not block[1].strip():
            raise ValueError(f"Missing {name} in src/main.cpp")
        for row in block[1].strip().splitlines():
            fields = re.findall(r'"(?:[^"\\]|\\.)*"', row)
            if len(fields) != width:
                raise ValueError(f"Unexpected {name} row in src/main.cpp")
            texts.extend(json.loads(field) for field in fields[1:])
    return list(dict.fromkeys(texts))


def main():
    source = Path(__file__).resolve().parents[1] / "src" / "main.cpp"
    texts = public_texts(source.read_text(encoding="utf-8"))
    target = Path(OUT) / "mrt3"
    target.mkdir(parents=True, exist_ok=True)
    print(f"Preparing Create axes and {len(texts)} text styles in {target}", flush=True)
    mc = musiccoca.MusicCoCa()
    # Publish complete files only after all embeddings have succeeded. Leave
    # session.txt, user styles and any other files in the directory alone.
    with TemporaryDirectory(dir=target) as temp:
        write_axes(mc, temp)
        write_texts(mc, texts, temp)
        for path in Path(temp).iterdir():
            path.replace(target / path.name)
    print("MRT3 styles ready")


if __name__ == "__main__":
    main()
