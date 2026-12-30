#!/usr/bin/env python3
"""Write the folder that plays one game in a browser (#227): `make play-web`'s last step.

    package-web.py LUDO RUNNER ENTRY OUT

LUDO is the CLI, RUNNER the folder `emcc` left ludo.js and ludo.wasm in, ENTRY the game's
entry file and OUT the folder to write. `LUDO files` says which files the game needs, and
refuses a program that would not play. Then OUT is not written, and a game packaged there
before is removed: it is not the one that was asked for. Nothing is compiled, so a second
game is a copy.

OUT then holds

    index.html, ludo.js, ludo.wasm    the page and the web runner, the same for every game
    game.json                         {"entry": PATH, "files": [PATH, ...]}
    game/PATH                         the game's files, and the licences of what is there (#345)

A PATH is from the deepest folder in which every file still finds the others as it does on
disk. That is the one that has them all, or one above it for each `..` that leaves that folder
and comes back by its name, so no folder above shows but by a name the program itself writes.
A program that no folder is enough for, because it names a file from the disk's root, is
refused too.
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
RUNNER_FILES = ("ludo.js", "ludo.wasm")
LICENCES = ("LICENSE", "LICENCE", "COPYING")  # how such a file's name starts, in any case


def is_package(folder):
    return all((folder / name).is_file() for name in ("index.html", "game.json", *RUNNER_FILES))


def files_of(ludo, entry, **options):
    """What the driver says the program is made of, as absolute paths; None if it refuses it."""
    listed = subprocess.run([ludo, "files", entry], stdout=subprocess.PIPE, **options)
    if listed.returncode != 0:
        return None
    return {os.path.abspath(os.fsdecode(name)) for name in listed.stdout.split(b"\0") if name}


def copy_game(ludo, entry, files, game):
    """Copies the files into the new folder game, and gives the folder on disk that it stands
    for. The driver judges each layout: the program is whole if it is made of these copies and
    no other file. None if there is no such layout, and the reason is printed."""
    top = os.path.commonpath([os.path.dirname(file) for file in files])
    for file in files:
        copy = game / os.path.relpath(file, top)
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(file, copy)
    while True:
        copies = {str(game / os.path.relpath(file, top)) for file in files}
        found = files_of(ludo, game / os.path.relpath(entry, top), stderr=subprocess.DEVNULL)
        if found == copies:
            return top
        if top == os.path.dirname(top):
            named = sorted((found or set()) - copies) or ["a file"]
            print(f"package-web: {entry} uses {', '.join(named)} by a path from the disk's root, "
                  "which a browser does not have; write it relative to the file it is in",
                  file=sys.stderr)
            return None
        inner = game.with_name("inner")
        game.rename(inner)
        game.mkdir()
        inner.rename(game / os.path.basename(top))
        top = os.path.dirname(top)


def copy_licences(top, game):
    """Copies the licences in the folders that game has, each from its place under top. What is
    there already is the program's own."""
    for folder in [game, *(path for path in game.rglob("*") if path.is_dir())]:
        for licence in (top / folder.relative_to(game)).iterdir():
            copy = folder / licence.name
            if (licence.name.upper().startswith(LICENCES) and licence.is_file()
                    and not copy.exists()):
                shutil.copyfile(licence, copy)


def package(ludo, runner, entry, out, files):
    """Whether there is a folder at OUT now: false for a program that would not play there."""
    out.parent.mkdir(parents=True, exist_ok=True)
    # Beside OUT, so that nothing half-written is ever at it.
    work = Path(tempfile.mkdtemp(prefix=f".{out.name}.", dir=out.parent)).resolve()
    try:
        game = work / "game"
        entry = os.path.abspath(entry)
        top = copy_game(ludo, entry, files, game)
        if top is None:
            return False
        shutil.copyfile(PAGE, work / "index.html")
        for name in RUNNER_FILES:
            shutil.copyfile(runner / name, work / name)
        names = sorted(path.relative_to(game).as_posix()
                       for path in game.rglob("*") if path.is_file())
        (work / "game.json").write_text(
            json.dumps({"entry": Path(entry).relative_to(top).as_posix(), "files": names},
                       ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
        # After game.json, which lists what the browser fetches before the program starts.
        copy_licences(Path(top), game)
        work.chmod(0o755)  # mkdtemp's is for its owner alone, and a web server is not
        if out.exists():
            shutil.rmtree(out)
        work.rename(out)
        return True
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    if len(sys.argv) != 5:
        print("usage: package-web.py LUDO RUNNER ENTRY OUT", file=sys.stderr)
        return 2
    ludo, runner, entry, out = sys.argv[1], Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
    if os.path.lexists(out) and not is_package(out):
        sys.exit(f"package-web: {out} exists and is not a packaged game; not replacing it")
    files = files_of(ludo, entry)
    if files is None or not package(ludo, runner, entry, out, files):
        if out.exists():
            shutil.rmtree(out)
        print(f"package-web: {entry} would not play, so there is no {out}", file=sys.stderr)
        return 1
    print(f"{out}: serve this folder")
    return 0


if __name__ == "__main__":
    sys.exit(main())
