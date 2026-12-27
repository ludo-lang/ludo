#!/usr/bin/env python3
"""Write the folder that plays one game in a browser (#227): `make play-web`'s last step.

    package-web.py LUDO ENGINE ENTRY OUT

LUDO is the CLI, ENGINE the folder `emcc` left ludo.js and ludo.wasm in, ENTRY the game's
entry file and OUT the folder to write. `LUDO files` says which files the game needs, and
refuses a program that would not play. Then OUT is not written, and a game packaged there
before is removed: it is not the one that was asked for. Nothing is compiled, so a second
game is a copy.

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
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / "src/web/index.html"
ENGINE_FILES = ("ludo.js", "ludo.wasm")


def is_package(folder):
    return all((folder / name).is_file() for name in ("index.html", "game.json", *ENGINE_FILES))


def package(engine, entry, out, files):
    entry = os.path.abspath(entry)
    files = sorted({entry, *(os.path.abspath(file) for file in files)})
    top = os.path.commonpath([os.path.dirname(file) for file in files])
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
    if len(sys.argv) != 5:
        print("usage: package-web.py LUDO ENGINE ENTRY OUT", file=sys.stderr)
        return 2
    ludo, engine, entry, out = sys.argv[1], Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
    if os.path.lexists(out) and not is_package(out):
        sys.exit(f"package-web: {out} exists and is not a packaged game; not replacing it")
    listed = subprocess.run([ludo, "files", entry], stdout=subprocess.PIPE)
    if listed.returncode != 0:
        if out.exists():
            shutil.rmtree(out)
        print(f"package-web: {entry} would not play, so there is no {out}", file=sys.stderr)
        return listed.returncode
    package(engine, entry, out, [os.fsdecode(name) for name in listed.stdout.split(b"\0") if name])
    print(f"{out}: serve this folder")
    return 0


if __name__ == "__main__":
    sys.exit(main())
