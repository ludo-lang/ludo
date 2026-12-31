#!/usr/bin/env python3
"""Package games for the web and look at the folders (#228): what `make play-web` writes, and
what it refuses. `make check` passes the driver it built.

The web runner here is two made-up files, so this needs no Emscripten and no browser.
`make web-check` is what plays a packaged game.
"""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PACKAGE = ROOT / "tools/package-web.py"
FRAME = "frame(screen: !Target, scratch: !Scratch)\nend\n"
PICTURE = (ROOT / "docs/spec/reference/art/rock.png").read_bytes()
# The page and the web runner: every game's folder has these.
RUNNER = {"index.html", "ludo.js", "ludo.wasm", "game.json"}

failures = 0


def check(holds, what, shown=""):
    global failures
    if not holds:
        failures += 1
        print(f"check-package: {what}\n{shown}", file=sys.stderr)


def files_in(folder):
    return {path.relative_to(folder).as_posix() for path in folder.rglob("*") if path.is_file()}


class Author:
    """A directory with sources in it, and the command that packages one of them."""

    def __init__(self, ludo, directory):
        self.ludo = str(Path(ludo).resolve())
        self.directory = Path(directory)
        self.runner = self.directory / "runner"
        self.out = self.directory / "site/game"
        self.write({"runner/ludo.js": "", "runner/ludo.wasm": ""})

    def write(self, files):
        for name, content in files.items():
            path = self.directory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content if isinstance(content, bytes) else content.encode())

    def package(self, entry, cwd=None):
        return subprocess.run([sys.executable, str(PACKAGE), self.ludo, str(self.runner),
                               str(entry), str(self.out)], capture_output=True, encoding="utf-8",
                              cwd=cwd or self.directory, timeout=120)

    def holds(self, result, entry, files, what, licences=frozenset()):
        """The folder has these files of the game and these licences, and nothing else. The
        browser is told of the files alone."""
        check(result.returncode == 0, f"{what}: refused", result.stderr)
        if result.returncode != 0:
            return
        listed = json.loads((self.out / "game.json").read_text(encoding="utf-8"))
        check(listed["entry"] == entry and set(listed["files"]) == files, f"{what}: game.json",
              listed)
        found = files_in(self.out)
        check(found == RUNNER | {f"game/{name}" for name in files | licences}, f"{what}: the folder",
              sorted(found))

    def refused(self, result, code, what):
        """One message with this code, and nothing where the folder would be."""
        got = [json.loads(line) for line in result.stderr.splitlines() if line.startswith("{")]
        check(result.returncode == 1 and [message["code"] for message in got] == [code],
              f"{what}: not refused with its message", result.stderr)
        beside = list(self.out.parent.iterdir()) if self.out.parent.exists() else []
        check(beside == [], f"{what}: something was left behind", beside)
        return got


def only_what_the_program_uses_is_there(a):
    a.write({
        "game/main.ludo": 'use "./parts/hud.ludo"\nuse "math-two"\n'
                          'extern image rock = "art/rock.png"\n' + FRAME,
        "game/parts/hud.ludo": 'extern image dot = "dot.png"\n',
        "game/parts/dot.png": PICTURE,
        "game/art/rock.png": PICTURE,
        "game/libs/math/math.ludo": 'library math_two\nuse "./more.ludo"\n',
        "game/libs/math/more.ludo": "fn two() -> i32\n  2\nend\n",
        # Not the program's, though the loader reads two of them looking for a claim.
        "game/notes.txt": "secret",
        "game/old.ludo": "broken (",
        "game/art/rock.psd": "secret",
        "game/parts/draft.ludo": "",
        "game/libs/unused/unused.ludo": "library unused\n",
        "game/libs/math/README.md": "",
    })
    a.holds(a.package("game/main.ludo"), "main.ludo",
            {"main.ludo", "parts/hud.ludo", "parts/dot.png", "art/rock.png",
             "libs/math/math.ludo", "libs/math/more.ludo"}, "a game with strays")


def licences_go_along(a):
    """Those of a folder that something is copied from, and of the folders above it in the game."""
    a.write({
        "game/main.ludo": 'use "math-two"\nextern image rock = "art/rocks/rock.png"\n'
                          'extern image page = "art/rocks/license.png"\n' + FRAME,
        "game/art/rocks/rock.png": PICTURE,
        "game/art/rocks/license.png": PICTURE,  # the program's own, so the browser needs it
        "game/art/rocks/LICENSE-MIT": "beside an image",
        "game/art/Licence.txt": "above it",
        "game/COPYING": "at the top",
        "game/libs/math/math.ludo": "library math_two\n",
        "game/libs/math/license": "a library's",
        "LICENSE": "outside the game",
        "game/art/unused/LICENSE": "of nothing that is copied",
        "game/libs/unused/unused.ludo": "library unused\n",
        "game/libs/unused/LICENSE": "of nothing that is copied",
        "game/art/rocks/LICENSES/MIT.txt": "in a folder with such a name",
        "game/art/rocks/no-license.txt": "",
    })
    a.holds(a.package("game/main.ludo"), "main.ludo",
            {"main.ludo", "art/rocks/rock.png", "art/rocks/license.png", "libs/math/math.ludo"},
            "a game with licences",
            {"art/rocks/LICENSE-MIT", "art/Licence.txt", "COPYING", "libs/math/license"})


def a_licence_keeps_its_place_in_a_game_that_reaches_out(a):
    """Such a game's top is above the folder that has all of its files."""
    a.write({
        "shelf/mygame/main.ludo": 'extern image rock = "../mygame/rock.png"\n' + FRAME,
        "shelf/mygame/rock.png": PICTURE,
        "shelf/mygame/LICENSE": "",
        "shelf/COPYING": "",
        "LICENSE": "outside",
    })
    a.holds(a.package("shelf/mygame/main.ludo"), "mygame/main.ludo",
            {"mygame/main.ludo", "mygame/rock.png"}, "a licence and a path back by name",
            {"mygame/LICENSE", "COPYING"})


def paths_lead_where_they_do_on_disk(a):
    """Up and out of the entry's folder, and into names a URL would spell otherwise. Built from
    inside that folder, as an author might."""
    a.write({
        "jeux/été #1/main.ludo": 'use "../partagé/pieces.ludo"\n' + FRAME,
        "jeux/partagé/pieces.ludo": 'extern image roc = "../images/Rök %41?.png"\n',
        "jeux/images/Rök %41?.png": PICTURE,
        "jeux/été #1/brouillon.ludo": "broken (",
        "secret.txt": "",
    })
    files = {"été #1/main.ludo", "partagé/pieces.ludo", "images/Rök %41?.png"}
    a.holds(a.package("main.ludo", cwd=a.directory / "jeux/été #1"), "été #1/main.ludo", files,
            "a game over several folders")


def a_path_may_leave_a_folder_and_come_back(a):
    """By the folder's name, so the package has that name, and none that no path says."""
    a.write({
        "private/shelf/mygame/main.ludo": 'use "../mygame/hud.ludo"\n' + FRAME,
        "private/shelf/mygame/hud.ludo": 'extern image rock = "../mygame/rock.png"\n',
        "private/shelf/mygame/rock.png": PICTURE,
        "private/shelf/mygame/far.ludo": 'extern image rock = "../../shelf/mygame/rock.png"\n'
                                         + FRAME,
    })
    a.holds(a.package("private/shelf/mygame/main.ludo"), "mygame/main.ludo",
            {"mygame/main.ludo", "mygame/hud.ludo", "mygame/rock.png"}, "a path back by name")
    a.holds(a.package("private/shelf/mygame/far.ludo"), "shelf/mygame/far.ludo",
            {"shelf/mygame/far.ludo", "shelf/mygame/rock.png"}, "a path back by two names")


def a_path_from_the_disk_s_root_is_refused(a):
    """The browser has no such place, though the file is there now. So is one that climbs past
    the root, which a disk forgives."""
    rock = a.directory / "art/rock.png"
    climb = "../" * 40 + str(rock).lstrip("/")
    a.write({"art/rock.png": PICTURE})
    for path in (str(rock), climb):
        a.write({"main.ludo": FRAME})
        a.holds(a.package("main.ludo"), "main.ludo", {"main.ludo"}, "a game before its image")
        a.write({"main.ludo": f'extern image rock = "{path}"\n' + FRAME})
        result = a.package("main.ludo")
        check(result.returncode == 1 and "main.ludo" in result.stderr
              and "write it relative" in result.stderr, f"{path} was not refused with a reason", result.stderr)
        check(list(a.out.parent.iterdir()) == [], f"{path}: something was left behind")


def a_program_with_diagnostics_is_refused(a):
    a.write({"main.ludo": 'use "./hud.ludo"\n' + FRAME, "hud.ludo": "const N: i32 = true\n"})
    got = a.refused(a.package("main.ludo"), "bootstrap:check-mismatch", "a wrong type")
    check("hud.ludo" in json.dumps(got), "the message does not name the file", got)


def a_tool_is_refused(a):
    """#360: a browser has no folder to give."""
    a.write({"editor.ludo": "extern folder project\n" + FRAME})
    result = a.package("editor.ludo")
    check(result.returncode != 0
          and "editor.ludo is a tool, and no tool runs in a browser" in result.stderr,
          "a tool was not refused by name", result.stderr)
    check(not a.out.exists(), "a tool left something behind")


def a_missing_image_is_refused(a):
    a.write({"main.ludo": 'use "./sub/hud.ludo"\n' + FRAME,
             "sub/hud.ludo": 'extern image rock = "art/rock.png"\n'})
    got = a.refused(a.package("main.ludo"), "bootstrap:fault-asset", "a missing image")
    check(got != [] and got[0]["entity"] == "rock" and got[0]["fault"]["path"] == "sub/art/rock.png"
          and got[0]["fault"]["kind"] == "asset-resolution-failure", "its message", got)


def what_this_build_cannot_run_is_refused(a):
    """The checker has nothing against it, and it would stop before its first frame."""
    a.write({"main.ludo": 'extern font f = "f.ttf"\n' + FRAME, "f.ttf": ""})
    result = a.package("main.ludo")
    check(result.returncode != 0 and "cannot run" in result.stderr and not a.out.exists(),
          "a font was not refused", result.stderr)


def a_refusal_takes_the_older_folder_away(a):
    """Or its author would publish the game as it was before."""
    a.write({"main.ludo": FRAME})
    a.holds(a.package("main.ludo"), "main.ludo", {"main.ludo"}, "a small game")
    a.write({"main.ludo": 'extern image rock = "rock.png"\n' + FRAME})
    a.refused(a.package("main.ludo"), "bootstrap:fault-asset", "a game that lost its image")


def a_folder_that_is_not_a_game_stays(a):
    a.write({"main.ludo": "broken (", "site/game/game.json": "mine"})
    result = a.package("main.ludo")
    check(result.returncode != 0 and files_in(a.out) == {"game.json"},
          "someone's own folder was replaced", result.stderr)


CASES = [
    only_what_the_program_uses_is_there,
    licences_go_along,
    a_licence_keeps_its_place_in_a_game_that_reaches_out,
    paths_lead_where_they_do_on_disk,
    a_path_may_leave_a_folder_and_come_back,
    a_path_from_the_disk_s_root_is_refused,
    a_program_with_diagnostics_is_refused,
    a_missing_image_is_refused,
    a_tool_is_refused,
    what_this_build_cannot_run_is_refused,
    a_refusal_takes_the_older_folder_away,
    a_folder_that_is_not_a_game_stays,
]


def main():
    if len(sys.argv) != 2:
        print("usage: check-package.py LUDO", file=sys.stderr)
        return 2
    for case in CASES:
        with tempfile.TemporaryDirectory() as directory:
            case(Author(sys.argv[1], directory))
    if failures != 0:
        return 1
    print(f"ok: {len(CASES)} packaging cases")
    return 0


if __name__ == "__main__":
    sys.exit(main())
