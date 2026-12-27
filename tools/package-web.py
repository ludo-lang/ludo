#!/usr/bin/env python3
"""Write the folder that plays one game in a browser (#227): `make play-web`'s last step.

    package-web.py ENGINE ENTRY OUT < FILES

ENGINE is the folder `emcc` left ludo.js and ludo.wasm in, ENTRY the game's entry file and
OUT the folder to write. FILES names every file the game needs, each ended by a NUL. This
script does not choose them, and needs nothing but Python: a second game is a copy.

OUT then holds

    index.html, ludo.js, ludo.wasm    the page and the engine, the same for every game
    game.json                         {"entry": PATH, "files": [PATH, ...]}
    game/PATH                         the game's files

A PATH is from the deepest folder that has them all, so that one file still finds another
as it does on disk, `..` included, and nothing above that folder shows in the names.
"""

import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / "src/web/index.html"
ENGINE_FILES = ("ludo.js", "ludo.wasm")


def package(engine, entry, out, files):
    entry = os.path.abspath(entry)
    files = sorted({entry, *(os.path.abspath(file) for file in files)})
    top = os.path.commonpath([os.path.dirname(file) for file in files])
    if out.exists() and not (out / "game.json").is_file():
        sys.exit(f"package-web: {out} exists and is not a packaged game; not replacing it")
    out.parent.mkdir(parents=True, exist_ok=True)
    # Beside OUT, so that nothing half-written is ever at it.
    work = Path(tempfile.mkdtemp(prefix=f".{out.name}.", dir=out.parent))
    try:
        shutil.copyfile(PAGE, work / "index.html")
        for name in ENGINE_FILES:
            shutil.copyfile(engine / name, work / name)
        names = {file: Path(os.path.relpath(file, top)).as_posix() for file in files}
        for file, name in names.items():
            (work / "game" / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(file, work / "game" / name)
        (work / "game.json").write_text(
            json.dumps({"entry": names[entry], "files": list(names.values())},
                       ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
        work.chmod(0o755)  # mkdtemp's is for its owner alone, and a web server is not
        if out.exists():
            shutil.rmtree(out)
        work.rename(out)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    if len(sys.argv) != 4:
        print("usage: package-web.py ENGINE ENTRY OUT < FILES", file=sys.stderr)
        return 2
    files = [os.fsdecode(name) for name in sys.stdin.buffer.read().split(b"\0") if name]
    package(Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3]), files)
    print(f"{sys.argv[3]}: serve this folder")
    return 0


if __name__ == "__main__":
    sys.exit(main())
