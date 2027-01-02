#!/usr/bin/env python3
"""Run programs through `ludo FILE.ludo`, as a player starts them (#175).

The host's own tests call it through its vtable; this is the CLI over it: the loop and
its rate, the exit status, what goes to stdout and what to stderr, and the files a run
leaves. It also compares a game's copy of a project library with the original, and the
copies of nekomata with each other.
`make platform-check` passes the binary it built. On Linux it needs an X server
and a Vulkan driver, as that target does. CI also runs it on Windows, over ludo.exe.

WHAT THIS CANNOT CHECK

That the game is any good to play, or that a real GPU, sound card or pad works. The rate
is held from one side only: a shared machine can be slow, and never fast.
"""

import ctypes
import json
import ntpath
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zlib

ROOT = Path(__file__).resolve().parent.parent
REFERENCE = ROOT / "docs/spec/reference/reference.ludo"
INVADERS = ROOT / "examples/invaders"
MYPONG = ROOT / "examples/mypong"
ROOFTOPS = ROOT / "examples/rooftops/rooftops.ludo"
RECTANGLE = ROOT / "examples/rectangle/rectangle.ludo"
LIBRARIES = ROOT / "libs"
WINDOWS = os.name == "nt"
GENERATOR = sys.platform == "linux" and platform.machine() == "x86_64"
ENGINES = ("--interpreted", "--compiled")[:1 + GENERATOR]
FRAME = "frame(screen: !Target, scratch: !Scratch)\n"

failures = 0


def check(holds, what, shown=""):
    global failures
    if not holds:
        failures += 1
        print(f"check-play: {what}\n{shown}", file=sys.stderr)


class Runner:
    """Runs programs that it keeps in a folder of its own, all on one engine if it is given one."""

    def __init__(self, ludo, directory, engine=None):
        self.ludo = str(Path(ludo).resolve())
        self.engine = [engine] if engine else []
        self.directory = Path(directory)
        self.directory.mkdir(exist_ok=True)
        # SDL's silent device: without a card, ALSA itself writes to stderr.
        self.environment = dict(os.environ, SDL_AUDIO_DRIVER="dummy")
        self.made = []
        if WINDOWS:  # the folder is the system's to name, and no variable moves it
            self.data = Path(os.environ["APPDATA"])
        else:
            self.data = self.directory / "data"
            self.environment["XDG_DATA_HOME"] = str(self.data)

    def run(self, path, *options, display=True):
        environment = dict(self.environment)
        if not display:
            environment.pop("DISPLAY", None)
        return subprocess.run([self.ludo, *self.engine, *options, str(path)], capture_output=True,
                              encoding="utf-8", env=environment, timeout=120)

    def tool(self, path, folder, *options, cwd=None, **more):
        """`ludo tool`, for a program that draws nothing."""
        return subprocess.run([self.ludo, "tool", *self.engine, *options, str(path), str(folder)],
                              capture_output=True, encoding="utf-8", env=self.environment,
                              cwd=cwd, timeout=120, **more)

    def program(self, name, source):
        path = self.directory / f"{name}.ludo"
        path.parent.mkdir(exist_ok=True)
        path.write_text(source, encoding="utf-8")
        self.made.append(path)
        return path

    def files(self, path):
        """The directory this program is given, or None if it was not."""
        code = 14695981039346656037
        for byte in path.as_posix().encode():
            code = (code ^ byte) * 1099511628211 % 2**64
        found = self.data / "ludo" / f"{path.stem}-{code:016x}"
        return found if found.is_dir() else None

    def clean_up(self):
        """What is not in our own directory: on Windows, what the programs kept."""
        for path in self.made:
            kept = self.files(path)
            if kept is not None:
                shutil.rmtree(kept)


def messages(result):
    """Every line of stderr is a ch7 message (ch7 11.1)."""
    try:
        return [json.loads(line) for line in result.stderr.splitlines()]
    except json.JSONDecodeError:
        check(False, "a line of stderr is no message", result.stderr)
        return []


def the_reference_program_plays(r):
    frames = 150
    begun = time.monotonic()
    result = r.run(REFERENCE, "--frames", str(frames))
    took = time.monotonic() - begun
    print(f"reference.ludo {r.engine[0]}: {frames} frames in {took:.2f} s, startup included")
    check(result.returncode == 0 and result.stderr == "", "reference.ludo stopped", result.stderr)
    check(took >= (frames - 1) / 60, f"{frames} frames took only {took:.2f} s")
    check([line for line in result.stdout.splitlines() if line.startswith("elapsed")]
          == ["elapsed: 1.0 (7 chars, 0 live)", "elapsed: 2.0 (7 chars, 0 live)"],
          "reference.ludo printed something else", result.stdout)
    files = r.files(REFERENCE)
    check(files is not None and (files / "save1.slot").is_file()
          and (files / "window").is_file(), "its save or its window was not kept")


def a_save_goes_from_one_engine_to_the_other(r):
    """#248: the same bytes in the same file, whichever wrote them."""
    if not GENERATOR:
        return
    path = r.program("crossing", "extern storage save\npersist turns: !u8 = 64\n"
                     "match $.storage.read(save) do\n  none then\n    $.print(\"absent\")\n  end\n"
                     "  some(was) then\n    turns! = was[0]\n    $.print(was)\n  end\nend\n"
                     + FRAME + "  turns! += 1\n  one: [1]u8 = { turns }\n"
                     "  $.storage.write(save, one) rescue return\nend\n")
    for engine, printed in zip(ENGINES * 2, ("absent\n", "A\n", "B\n", "C\n")):
        result = r.run(path, engine, "--frames", "1")
        check((result.returncode, result.stdout, result.stderr) == (0, printed, ""),
              "a save did not cross", result.stdout + result.stderr)


def files_in(folder):
    return {path.relative_to(folder).as_posix(): path.read_bytes()
            for path in folder.rglob("*") if path.is_file()}


def the_examples_libraries_are_the_projects(r):
    """A game keeps its own copy of a project library (ADR-0066), and nothing else would
    notice one of the two changing alone."""
    copies = [copy for copy in sorted((ROOT / "examples").glob("*/libs/*"))
              if copy.name != "nekomata"]
    check(copies != [], "no example uses a project library")
    for copy in copies:
        check(files_in(copy) == files_in(LIBRARIES / copy.name),
              f"{copy.relative_to(ROOT)} is not what libs/{copy.name} is: copy the folder again")


def the_copies_of_nekomata_are_one_version(r):
    """Its original is in another repository (ADR-0101), so the copies are held to each other,
    and each says which version it is."""
    copies = sorted((ROOT / "examples").glob("*/libs/nekomata"))
    check(len(copies) > 1, "fewer than two games use nekomata")
    said = {}
    for copy in copies:
        text = (copy / "nekomata.ludo").read_text(encoding="utf-8")
        version = re.search(r"^-- Version (\d+\.\d+\.\d+)\.$", text, re.MULTILINE)
        name = copy.relative_to(ROOT).as_posix()
        check(version is not None, f"{name}/nekomata.ludo does not say its version")
        said[name] = version[1] if version else None
    check(all(files_in(copy) == files_in(copies[0]) for copy in copies),
          "the copies of nekomata differ: take both from one version of "
          "github.com/nekomata-engine/nekomata-ludo", said)


def the_invaders_play(r):
    """The game itself, then a copy that skips the title, where nothing presses a button."""
    shutil.copytree(INVADERS, r.directory / "invaders")
    source = (INVADERS / "invaders.ludo").read_text(encoding="utf-8")
    title = "persist game: !Game = new_game(Phase.title)"
    check(source.count(title) == 1, "the invaders no longer start at a title")
    path = r.program("invaders/invaders", source.replace(title, title.replace("title", "playing")))
    for program, frames in ((INVADERS / "invaders.ludo", "60"), (path, "300")):
        result = r.run(program, "--frames", frames)
        check(result.returncode == 0 and result.stderr == "", f"{program} stopped", result.stderr)


def the_invaders_keep_their_best_score(r):
    """A game that starts with points, then the game as it is, which shows them again. The
    copies share a path, so they share a slot. Each engine shows what the other one kept."""
    shutil.copytree(INVADERS, r.directory / "best")
    source = (INVADERS / "invaders.ludo").read_text(encoding="utf-8")
    score = "score:       u32 = 0"
    check(source.count(score) == 1, "the invaders no longer start at 0 points")
    shown = 'told: ![16]u8 = { [_] = 0 }\n$.print(format(told!, "best {}", best))\n'
    for engine, points in zip(ENGINES, (70000, 80000)):
        how = f"the invaders {engine}"
        path = r.program("best/invaders", source.replace(score, f"score:       u32 = {points}"))
        result = r.run(path, engine, "--frames", "5")
        files = r.files(path)
        check(result.returncode == 0 and result.stderr == "" and files is not None
              and (files / "best_score.slot").read_bytes() == points.to_bytes(4, "little"),
              f"{how} did not save their best score", result.stderr)
        r.program("best/invaders", source.replace("\nframe(", "\n" + shown + "\nframe("))
        for reader in ENGINES:
            result = r.run(path, reader, "--frames", "5")
            check(result.returncode == 0 and result.stderr == ""
                  and result.stdout == f"best {points}\n",
                  f"{how} saved a best score that was forgotten {reader}",
                  result.stdout + result.stderr)


def mypong_plays_a_match(r):
    """#275: the game itself, then its own scripted players, who go through a whole Match, its end
    screen, one against the CPU (#276), the help (#284), the Playground (#285), the
    pause menu (#283) and Attract mode (#286)."""
    result = r.run(MYPONG / "mypong.ludo", "--frames", "120")
    check(result.returncode == 0 and result.stderr == "", "mypong stopped", result.stderr)
    result = r.run(MYPONG / "play_through.ludo", "--frames", "660")
    check(result.returncode == 0 and result.stderr == ""
          and result.stdout.endswith("PLAYED THROUGH\n"), "mypong was not played through",
          result.stdout + result.stderr)


def mypong_keeps_what_a_visit_left(r):
    """#276: the Highscore, the CPU level, what Adaptive has learnt, who has the mouse (#281), the
    volumes and the sound's switch (#283), from one visit to the next and from one engine to the other, where there are two. Damage costs the entry it is in."""
    path = r.directory / "visits/mypong.ludo"
    shutil.copytree(MYPONG, path.parent)
    source = path.read_text(encoding="utf-8")
    frame = "\nframe("
    check(source.count(frame) == 1, "mypong.ludo has no frame to put the last Serve before")
    last_serve = (ROOT / "tools/mypong-last-serve.ludo").read_text(encoding="utf-8")
    uses = 'use "./rules/cpu_levels.ludo"\nuse "./rules/session.ludo"\n'
    path.write_text(uses + source.replace(frame, "\n" + last_serve + frame), encoding="utf-8")

    one, other = ENGINES[0], ENGINES[-1]

    def visit(engine, says):
        result = r.run(path, engine, "--frames", "80")
        check((result.returncode, result.stdout, result.stderr) == (0, says + "\n", ""),
              f"mypong did not find what the last visit left {engine}: {says}",
              result.stdout + result.stderr)

    visit(one, "level 1, highscore 0, skill 1.0, tries 0, mouse 0, music 10, sound true")
    visit(other, "level 4, highscore 70, skill 1.25, tries 1, mouse 1, music 9, sound false")
    visit(one, "level 4, highscore 70, skill 1.5, tries 2, mouse 2, music 8, sound true")
    slot = r.files(path) / "saved_data.slot"
    slot.write_bytes(bytes([slot.read_bytes()[0] ^ 1]) + slot.read_bytes()[1:])
    visit(other, "level 4, highscore 0, skill 1.75, tries 3, mouse 0, music 7, sound false")
    slot.write_bytes(slot.read_bytes()[:18])  # the first two entries
    visit(one, "level 4, highscore 70, skill 1.0, tries 0, mouse 0, music 10, sound true")


def choose_on_the_title(screen, keys):
    """#281: each key goes straight to its row, once the title and the logo are there."""
    cyan, until = (0x75, 0xce, 0xc8), time.monotonic() + 20
    while screen.count(cyan) < 10000 and time.monotonic() < until:
        time.sleep(0.05)
    check(screen.count(cyan) >= 10000, "mypong does not open on its title")
    for key in keys:
        screen.press(ord(key))


def mypong_answers_two_players_keys(r):
    """#275: a real keyboard. Each Paddle leaves the middle row of the screen for its own key."""
    if not GENERATOR:
        return
    cyan, orange = (0x75, 0xce, 0xc8), (0xd0, 0x78, 0x3c)
    up_arrow = 0xFF52
    running = subprocess.Popen([r.ludo, str(MYPONG / "mypong.ludo")], stderr=subprocess.PIPE,
                               env=r.environment)

    def leaves(screen, colour, key):
        until = time.monotonic() + 20
        while colour in screen.row() and time.monotonic() < until:
            screen.press(key)
        return colour not in screen.row()

    try:
        with Screen() as screen:
            choose_on_the_title(screen, "2")
            check(None not in (screen.wait_for(cyan), screen.wait_for(orange)),
                  "mypong's Paddles do not arrive")
            check(leaves(screen, cyan, ord("w")), "W does not move cyan's Paddle")
            check(orange in screen.row(), "W moves orange's Paddle")
            check(leaves(screen, orange, up_arrow), "the up arrow does not move orange's Paddle")
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(said == "", "mypong said something", said)


def mypong_follows_the_mouse(r):
    """#278: a real pointer, for player 1 by the title's setting. It is locked, so it can go on far past the window's edge."""
    if not GENERATOR:
        return
    cyan = (0x75, 0xce, 0xc8)
    running = subprocess.Popen([r.ludo, str(MYPONG / "mypong.ludo")], stderr=subprocess.PIPE,
                               env=r.environment)

    def moves_until(screen, holds, down):
        until = time.monotonic() + 20
        while not holds(screen.row()) and time.monotonic() < until:
            screen.move(down)
        return holds(screen.row())

    try:
        with Screen() as screen:
            choose_on_the_title(screen, "02")
            check(screen.wait_for(cyan) is not None, "mypong's Paddle does not arrive")
            check(moves_until(screen, lambda row: cyan not in row, -40),
                  "the mouse does not move cyan's Paddle")
            for _ in range(30):  # to the canvas's edge and no further, whatever the hand does
                screen.move(-100)
            check(cyan not in screen.row(), "the Paddle comes back by itself")
            screen.move(360 * screen.scale())
            check(screen.wait_for(cyan, 2) is not None,
                  "half the canvas down from its edge is not the middle")
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(said == "", "mypong said something", said)


def rooftops_plays_itself(r):
    """#320: the picture goes by while no one touches a thing, and it says nothing."""
    result = r.run(ROOFTOPS, "--frames", "300")
    check((result.returncode, result.stdout, result.stderr) == (0, "", ""), "Rooftops stopped",
          result.stdout + result.stderr)
    if not GENERATOR:
        return
    indigo = (131, 118, 156)
    running = subprocess.Popen([r.ludo, *r.engine, str(ROOFTOPS)], stderr=subprocess.PIPE,
                               env=r.environment)
    try:
        with Screen() as screen:
            check(screen.wait_for(indigo) is not None, "Rooftops has no roofs far away")
            first, until = screen.row(), time.monotonic() + 20
            while screen.row() == first and time.monotonic() < until:
                time.sleep(0.05)
            check(screen.row() != first, "Rooftops stands still")
            for _ in range(5):
                check(screen.is_even(320), "Rooftops has pixels of more than one size (#346)")
                time.sleep(0.3)
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(said == "", "Rooftops said something", said)


def a_slot_of_a_mebibyte_reads_back(r):
    """ch6 8.18, in a program: what one run wrote, the next one reads."""
    path = r.program("mebibyte", "extern storage save\n"
                     "match $.storage.read(save) do\n  none then\n    $.print(\"absent\")\n  end\n"
                     "  some(was) then\n    sum: u64 = 0\n    for b in was do\n"
                     "      sum += b as u64\n    end\n    text: ![48]u8 = { [_] = 0 }\n"
                     "    $.print(format(text!, \"{} bytes, sum {}\", was.len, sum))\n  end\nend\n"
                     + FRAME + "  bytes: [1048576]u8 = { [_] = 7 }\n"
                     "  $.storage.write(save, bytes) rescue return\nend\n")
    for printed in ("absent\n", "1048576 bytes, sum 7340032\n"):
        result = r.run(path, "--frames", "1")
        check((result.returncode, result.stdout, result.stderr) == (0, printed, ""),
              "a mebibyte did not survive", result.stdout + result.stderr)


def a_program_with_no_frame_needs_no_display(r):
    path = r.program("hello", '$.print("hello")\n')
    result = r.run(path, display=False)
    check((result.returncode, result.stdout, result.stderr) == (0, "hello\n", ""),
          "hello did not run", result.stderr)
    check(r.files(path) is None, "a program that keeps nothing was given a directory")


def a_fault_is_reported_and_keeps_the_save(r):
    path = r.program("fault", "extern storage save\npersist turns: !usize = 0\n"
                     "fn pick(xs: []i32, i: usize) -> i32\n  xs[i]\nend\n" + FRAME +
                     '  turns! += 1\n  $.storage.write(save, "kept") rescue return\n'
                     "  three: [3]i32 = { 1, 2, 3 }\n  _ = pick(three, turns)\nend\n")
    result = r.run(path, "--frames", "60")
    got = messages(result)
    check(result.returncode == 1 and len(got) == 1, "no fault, or more than one", result.stderr)
    if len(got) == 1:
        fault = got[0]["fault"]
        check(got[0]["producer"] == "fault" and fault["kind"] == "out-of-bounds"
              and fault["values"] == {"index": 3, "length": 3} and fault["frame"] == 3
              and [call["callee"] for call in fault["calls"]] == ["pick"]
              and fault["persists"] == [{"name": "turns", "type": "usize"}],
              "the report is wrong", result.stderr)
    files = r.files(path)
    check(files is not None and (files / "save.slot").read_text() == "kept",
          "the fault lost the save")


def a_missing_asset_says_where_it_looked(r):
    path = r.program("asset", 'extern image rock = "art/rock.png"\n' + FRAME + "end\n")
    result = r.run(path, "--interpreted", "--frames", "60")
    got = messages(result)
    check(result.returncode == 1 and len(got) == 1
          and got[0]["fault"]["kind"] == "asset-resolution-failure"
          and got[0]["fault"]["path"] == (r.directory / "art/rock.png").as_posix()
          and got[0]["fault"]["frame"] == 0, "the missing asset", result.stderr)
    if GENERATOR:
        compiled = r.run(path, "--compiled", "--frames", "60")
        check((compiled.returncode, compiled.stdout, compiled.stderr)
              == (result.returncode, result.stdout, result.stderr),
              "the missing asset, compiled", compiled.stderr)


def what_the_host_cannot_draw_stops_the_run(r):
    multiply = ("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(9.0, 9.0),\n"
                "    paint = $.rgb8(1, 2, 3), blend = $.graphics.Blend.multiply })\n")
    count = "persist turns: !usize = 0\n"
    path = r.program("multiply", count + FRAME + '  turns! += 1\n  $.print("turn")\n' + multiply
                     + "end\n")
    smooth = r.program("smooth", "$.graphics.set_canvas($.graphics.Style.smooth)\n"
                       '$.print("top")\n' + FRAME + "end\n")
    for program, printed, named in ((path, "turn\n", "multiply"), (smooth, "", "smooth")):
        result = r.run(program, "--frames", "60")
        got = messages(result)
        check(result.returncode == 1 and result.stdout == printed and len(got) == 1
              and got[0]["producer"] == "run" and got[0]["severity"] == "error"
              and named in got[0]["message"], f"{named} was not refused",
              result.stdout + result.stderr)
    called = path.read_bytes().index(b"screen!.fill_rect")
    got = messages(r.run(path, "--frames", "60"))
    check(len(got) == 1 and got[0]["primary"]["offset"] == called,
          "what cannot be drawn is not said at its call", str(got))


def what_the_host_cannot_draw_pauses_the_window(r):
    """As a fault does: the picture before it stays, and a fix goes on with the state."""
    if not GENERATOR:
        return
    red, green, banner = (250, 10, 20), (10, 250, 20), (24, 24, 32)

    def bar(colour, blend):
        return ("persist x: !f32 = 0.0\n" + FRAME + "  x! += 2.0\n"
                "  screen!.fill_rect({ position = $.vec2(x, 0.0), size = $.vec2(100.0, 720.0),\n"
                f"    paint = $.rgb8{colour}, blend = $.graphics.Blend.{blend} }})\nend\n")

    path = r.program("cannot", bar(red, "alpha"))
    running = subprocess.Popen([r.ludo, str(path)], stderr=subprocess.PIPE,
                               env=r.environment)
    try:
        with Screen() as screen:
            check(screen.wait_for(red) is not None, "the bar does not show")
            path.write_text(bar(green, "multiply"), encoding="utf-8")
            until = time.monotonic() + 20
            while screen.count(banner) < 1000 and time.monotonic() < until:
                time.sleep(0.05)
            check(screen.count(banner) >= 1000, "what cannot be drawn shows no message")
            stopped = screen.wait_for(red, 1)
            check(stopped is not None and running.poll() is None, "the last picture is not kept")
            path.write_text(bar(green, "alpha"), encoding="utf-8")
            after = screen.wait_for(green)
            check(after is not None and stopped is not None and after > stopped,
                  f"the fix did not go on from there: from {stopped} to {after}")
            screen.close_windows()
            check(running.wait(timeout=60) == 0, "closing the mended game is a failure")
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(len(said.splitlines()) == 1 and "bootstrap:run-unsupported" in said,
          "it is not told once", said)


def a_failed_save_is_a_warning_and_the_game_goes_on(r):
    path = r.program("full", "extern storage first\nextern storage save\n" + FRAME +
                     '  $.storage.write(save, "x") rescue return\n  $.print("turn")\nend\n')
    result = r.run(path, "--frames", "1")
    files = r.files(path)
    check(result.returncode == 0 and files is not None, "it did not run", result.stderr)
    if files is None:
        return
    (files / "save.slot").unlink()
    (files / "save.slot.new").mkdir()  # what it writes first cannot be a file now
    result = r.run(path, "--frames", "5")
    got = messages(result)
    check(result.returncode == 0 and result.stdout == "turn\n" * 5 and len(got) == 1
          and got[0]["producer"] == "run" and got[0]["severity"] == "warning"
          and got[0]["entity"] == "save", "the failed save", result.stdout + result.stderr)


def a_folder_may_have_any_name(r):
    path = r.program("però/main", 'extern image rock = "missing.png"\n' + FRAME + "end\n")
    result = r.run(path, "--frames", "5")
    got = messages(result)
    check(len(got) == 1 and got[0]["fault"]["path"]
          == (r.directory / "però/missing.png").as_posix(), "the folder's name", result.stderr)
    check(r.files(path) is not None, "the folder's name is not in the path its files go by")


def printing_is_not_held_back(r):
    path = r.program("slow", '$.print("first")\n' + FRAME + "end\n")
    running = subprocess.Popen([r.ludo, *r.engine, "--frames", "120", str(path)],
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               env=r.environment)
    line = running.stdout.readline()
    check(line.strip() == b"first" and running.poll() is None, "$.print waited for the end")
    running.stdout.close()
    running.wait(timeout=120)


def the_rectangle_plays(r):
    """#241."""
    result = r.run(RECTANGLE, "--frames", "60")
    check(result.returncode == 0 and result.stderr == "", "the rectangle stopped", result.stderr)


def a_program_is_compiled_where_it_can_be(r):
    """#255. With no option, a program that only the interpreter can do is refused, and never
    interpreted unasked. Where there is no generator it plays, and --compiled is refused."""
    path = r.program("unsupported", "fn deeper[T](x: T, n: i32) -> i32\n  return n if n > 9\n"
                     "  y: ?T = x\n  deeper(y, n + 1)\nend\nn: i32 = 0\n_ = deeper(n, n)\n"
                     '$.print("played")\n')
    for options, compiles in (((), GENERATOR), (("--interpreted",), False),
                              (("--compiled",), True)):
        result = r.run(path, *options, display=False)
        said = result.stdout + result.stderr
        if not compiles:
            check((result.returncode, result.stdout, result.stderr) == (0, "played\n", ""),
                  f"it was not interpreted with {options}", said)
        elif not GENERATOR:
            check(result.returncode == 2 and result.stdout == ""
                  and "works on Linux on x86-64 only" in result.stderr,
                  "--compiled was not refused here", said)
        else:
            got = messages(result)
            check(result.returncode == 2 and result.stdout == "" and len(got) == 1
                  and got[0]["code"] == "bootstrap:compile-unsupported"
                  and "ever new types" in got[0]["message"]
                  and "`--interpreted`" in got[0]["message"]
                  and got[0]["primary"]["name"] == path.as_posix(),
                  f"an unsupported program was not refused with {options}", said)


def a_tool_lists_a_folder_and_reads_its_files(r):
    """#360: a real folder, with links out of it, through a library's function."""
    path = r.program("lister/main", 'use "reading"\nextern folder project\n'
                     "count := $.storage.list_files(project) rescue 0\n"
                     "for i in 0..<count do\n  $.print(project.listed_file(i))\nend\n"
                     + "".join(f'reading.show(project, "{name}")\n' for name in (
                         "a.txt", "art/deep/è.txt", ".hidden", "none", "art", "out.txt",
                         "outside/secret.txt", "../secret.txt", "art/../../secret.txt",
                         "/a.txt", "C:/a.txt", "art\\\\..\\\\a.txt")))
    library = path.parent / "libs/reading/reading.ludo"
    library.parent.mkdir(parents=True, exist_ok=True)
    library.write_text(
        "library reading\npub fn show(folder: $.storage.Folder, path: []u8)\n"
        "  bytes := folder.read_file(path) rescue err then\n"
        '    $.print("missing") if err == $.storage.FileError.missing\n'
        '    $.print("outside") if err == $.storage.FileError.outside\n'
        '    $.print("failed") if err == $.storage.FileError.failed\n'
        "    return\n  end\n  $.print(bytes)\nend\n", encoding="utf-8")
    top = r.directory / "worked on"
    folder = top / "però"
    (folder / "art/deep").mkdir(parents=True)
    (folder / ".git").mkdir()
    (top / "away").mkdir()
    for name, text in (("però/a.txt", "one"), ("però/art/deep/è.txt", "two"),
                       ("però/art-1", ""), ("però/.hidden", "three"), ("però/.git/x", ""),
                       ("secret.txt", "secret"), ("away/secret.txt", "secret")):
        (top / name).write_text(text, encoding="utf-8")
    os.symlink(top / "secret.txt", folder / "out.txt")
    if WINDOWS:  # a junction needs no rights, so it is the link a folder there may have
        subprocess.run(["cmd", "/c", "mklink", "/J", str(folder / "outside"), str(top / "away")],
                       check=True, capture_output=True)
    else:
        os.symlink("../away", folder / "outside")
    here = ("outside", "outside") if WINDOWS else ("missing", "missing")
    expected = ["a.txt", "art-1", "art/deep/è.txt", "one", "two", "three", "missing", "missing",
                *["outside"] * 5, *here]
    for shown, cwd in ((folder, None), ("però", top), (f"{folder}/", None)):
        result = r.tool(path, shown, cwd=cwd)
        check((result.returncode, result.stdout.splitlines(), result.stderr) == (0, expected, ""),
              f"a tool on {shown}", result.stdout + result.stderr)


def a_tool_writes_files_in_its_folder(r):
    """#361: on a real disk, with a write that cannot finish."""
    may_write_all = not WINDOWS and os.geteuid() == 0
    path = r.program("writer", "extern folder project\n"
                     "fn save(path: string, bytes: []u8)\n"
                     "  before := $.storage.file_version(project, path) rescue 0\n"
                     "  $.storage.write_file(project, path, bytes) rescue err then\n"
                     '    $.print("missing") if err == $.storage.FileError.missing\n'
                     '    $.print("outside") if err == $.storage.FileError.outside\n'
                     '    $.print("failed") if err == $.storage.FileError.failed\n'
                     "    return\n  end\n"
                     "  after := $.storage.file_version(project, path) rescue 0\n"
                     '  $.print("unchanged") if after == before\n'
                     '  $.print("saved")\nend\n'
                     "large: [5000]u8 = { [_] = 120 }\n"
                     'save("held.txt", large)\n'
                     + "".join(f'save("{name}", "new")\n' for name in (
                         "old.txt", "old.txt", "però/due/è.txt", "outside/new.txt", "../new.txt",
                         "/new.txt", "però", "old.txt/x", "")
                         + (() if may_write_all else ("kept.txt",))))
    top = r.directory / "written in"
    folder = top / "qui"
    folder.mkdir(parents=True)
    (top / "away").mkdir()
    (folder / "old.txt").write_text("a longer text", encoding="utf-8")
    (folder / "held.txt").write_text("whole", encoding="utf-8")
    (folder / "kept.txt").write_text("kept", encoding="utf-8")
    (folder / "kept.txt").chmod(0o444)
    expected = ["failed", "saved", "saved", "saved", "outside", "outside", "outside", "failed",
                "failed", "missing", *([] if may_write_all else ["failed"])]
    if WINDOWS:
        subprocess.run(["cmd", "/c", "mklink", "/J", str(folder / "outside"), str(top / "away")],
                       check=True, capture_output=True)
        with open(folder / "held.txt", encoding="utf-8"):  # which Windows then does not replace
            result = r.tool(path, folder)
    else:
        import resource
        os.symlink("../away", folder / "outside")
        result = r.tool(path, folder, restore_signals=False,  # so SIGXFSZ stays ignored
                        preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (1000, 1000)))
    # stderr is not looked at: a graphics driver may say there that the limit stopped it too.
    check((result.returncode, result.stdout.splitlines()) == (0, expected),
          "a tool that writes", result.stdout + result.stderr)
    held = {str(it.relative_to(top).as_posix()): it.read_text(encoding="utf-8")
            for it in top.rglob("*") if it.is_file()}
    check(held == {"qui/held.txt": "whole", "qui/kept.txt": "kept", "qui/old.txt": "new", "qui/però/due/è.txt": "new"},
          "the files that a tool wrote", str(held))


def a_tool_deletes_and_renames_files_in_its_folder(r):
    """#396: on a real disk. Another case of a name is the same file on some, and is not taken."""
    may_write_all = not WINDOWS and os.geteuid() == 0
    deleted = ["old.txt", "old.txt", "però", "outside/secret.txt", "../secret.txt", ""]
    refused = (["held.txt"] if WINDOWS else []) + ([] if may_write_all else ["kept.txt"])
    renamed = (("walk.txt", "taken.txt"), ("walk.txt", "walk.txt"), ("walk.txt", "però"),
               ("walk.txt", "taken.txt/x"), ("walk.txt", "outside/new.txt"),
               ("walk.txt", "../new.txt"), ("walk.txt", ""), ("none", "new.txt"),
               ("outside/secret.txt", "new.txt"), ("walk.txt", "Walk.txt"),
               ("Walk.txt", "però/due/è.txt"), ("hero.txt", "Hero.txt"))
    path = r.program("changer", "extern folder project\n"
                     "fn why(err: $.storage.FileError)\n"
                     '  $.print("missing") if err == $.storage.FileError.missing\n'
                     '  $.print("outside") if err == $.storage.FileError.outside\n'
                     '  $.print("failed") if err == $.storage.FileError.failed\nend\n'
                     "fn delete(path: string)\n"
                     "  $.storage.delete_file(project, path) rescue err then\n"
                     "    why(err)\n    return\n  end\n"
                     '  $.print("deleted")\nend\n'
                     "fn rename(path: string, to: string)\n"
                     "  $.storage.rename_file(project, path, to) rescue err then\n"
                     "    why(err)\n    return\n  end\n"
                     '  $.print("renamed")\nend\n'
                     + "".join(f'delete("{name}")\n' for name in deleted + refused)
                     + "".join(f'rename("{name}", "{to}")\n' for name, to in renamed)
                     + "count := $.storage.list_files(project) rescue 0\n"
                     "for i in 0..<count do\n  $.print(project.listed_file(i))\nend\n")
    top = r.directory / "changed in"
    folder = top / "qui"
    (folder / "però").mkdir(parents=True)
    (top / "away").mkdir()
    for name in ("secret.txt", "away/secret.txt", "qui/old.txt", "qui/held.txt", "qui/kept.txt",
                 "qui/walk.txt", "qui/taken.txt", "qui/hero.txt"):
        (top / name).write_text(name, encoding="utf-8")
    (folder / "kept.txt").chmod(0o444)
    if WINDOWS:
        subprocess.run(["cmd", "/c", "mklink", "/J", str(folder / "outside"), str(top / "away")],
                       check=True, capture_output=True)
    else:
        os.symlink("../away", folder / "outside")
    with open(folder / "held.txt", encoding="utf-8"):  # which Windows then does not delete
        result = r.tool(path, folder)
    expected = ["deleted", "missing", "missing", "outside", "outside", "missing",
                *["failed"] * len(refused),
                *["failed"] * 4, "outside", "outside", "missing", "missing", "outside", "renamed",
                "renamed", "renamed", "Hero.txt", "held.txt", "kept.txt", "però/due/è.txt", "taken.txt"]
    check((result.returncode, result.stdout.splitlines(), result.stderr) == (0, expected, ""),
          "a tool that deletes and renames", result.stdout + result.stderr)
    held = {name: (top / name).read_text(encoding="utf-8") for name in (
        "secret.txt", "away/secret.txt", "qui/held.txt", "qui/kept.txt", "qui/taken.txt",
        "qui/però/due/è.txt")}
    check(held == {name: name.replace("però/due/è", "walk") for name in held}
          and os.listdir(top / "away") == ["secret.txt"], "the files that a tool left", str(held))


def a_tool_is_started_on_a_folder(r):
    tool = r.program("tool", 'extern folder project\n$.print("ran")\n' + FRAME + "end\n")
    game = r.program("game", '$.print("ran")\n')
    for result, says in (
            (r.run(tool, display=False),
             f"ludo: {tool} is a tool, and works in a folder: ludo tool {tool} FOLDER\n"),
            (r.tool(game, r.directory),
             f"ludo: {game} declares no folder, so it is no tool: ludo {game}\n"),
            (r.tool(tool, r.directory / "none"),
             f"ludo: there is no folder: {r.directory / 'none'}\n"),
            (r.tool(tool, tool), f"ludo: there is no folder: {tool}\n")):
        check((result.returncode, result.stdout, result.stderr) == (2, "", says),
              "a tool was not refused with its reason", result.stdout + result.stderr)
    for engine in ENGINES:
        result = r.tool(tool, r.directory, engine, "--frames", "3")
        check((result.returncode, result.stdout, result.stderr) == (0, "ran\n", ""),
              f"a tool with {engine} and --frames", result.stdout + result.stderr)
    for words in (["tool"], ["tool", str(tool)], ["tool", "--frames", str(tool), "."],
                  ["--interpreted", "tool", str(tool), "."], ["tool", str(tool), ".", "."]):
        result = subprocess.run([r.ludo, *words], capture_output=True, encoding="utf-8",
                                timeout=120)
        check(result.returncode == 2 and result.stderr.startswith("usage: ludo "),
              f"ludo {words} is no usage error", result.stdout + result.stderr)


def a_run_has_one_engine(r):
    path = r.program("engines", '$.print("played")\n')
    for options in (("--compiled", "--interpreted"), ("--interpreted", "--compiled"),
                    ("--interpreted", "--interpreted")):
        result = r.run(path, *options, display=False)
        check(result.returncode == 2 and result.stdout == ""
              and result.stderr.startswith("usage: ludo [--compiled | --interpreted]"),
              f"{options} is no usage error", result.stdout + result.stderr)


def a_fault_reports_the_same_compiled(r):
    """#242. The exit status and the line on stderr, as a person or an agent gets them."""
    if not GENERATOR:
        return
    source = ("persist left: !i32 = 2\nfn share(n: i32) -> i32\n  12 / n\nend\n" + FRAME
              + "  left! -= 1\n  _ = share(left)\nend\n")
    top = "fn check(n: u8)\n  $.assert(n + 1 < 9, \"too many\")\nend\n$.print(\"up\")\ncheck(8)\n"
    says = ("fn check(n: i32)\n  room: ![40]u8 = { [_] = 0 }\n"
            '  $.assert(n > 9, format(room!, "expected {}, got {}", 9 as i32, n))\nend\n'
            + FRAME + "  check(7)\nend\n")
    for name, text, kind in (("divides", source, "divide-by-zero"), ("says", says, "assert"),
                             ("asserts", top + FRAME + "end\n", "assert")):
        path = r.program(name, text)
        interpreted = r.run(path, "--interpreted")
        compiled = r.run(path, "--compiled", "--frames", "60")  # without it, a fault waits (#250)
        got = messages(compiled)
        check(interpreted.returncode == 1 and len(got) == 1 and got[0]["fault"]["kind"] == kind,
              f"the program that {name} did not fault so", interpreted.stderr + compiled.stderr)
        check(name != "says" or got[0]["fault"]["text"] == "expected 9, got 7",
              "the built message is not in the report", compiled.stderr)
        check((compiled.returncode, compiled.stdout, compiled.stderr)
              == (interpreted.returncode, interpreted.stdout, interpreted.stderr),
              f"the program that {name} ends otherwise compiled",
              interpreted.stderr + compiled.stderr)
    path = r.program("recurses", "fn up(n: i32) -> i32\n  up(n + 1) + 1\nend\n" + FRAME
                     + "  _ = up(0)\nend\n")
    for engine in ("--interpreted", "--compiled"):  # #259: each has its own depth
        result = r.run(path, engine, "--frames", "60")
        got = messages(result)
        check(result.returncode == 1 and len(got) == 1
              and got[0]["fault"]["kind"] == "call-depth" and got[0]["fault"]["callee"] == "up"
              and len(got[0]["fault"]["calls"]) == 16,
              f"calls without an end, {engine}", result.stderr)


class XImage(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int) for name in ("width", "height", "xoffset", "format")] + [
        ("data", ctypes.POINTER(ctypes.c_ubyte))] + [
        (name, ctypes.c_int) for name in ("byte_order", "bitmap_unit", "bitmap_bit_order",
                                          "bitmap_pad", "depth", "bytes_per_line",
                                          "bits_per_pixel")]


class Screen:
    """What the X server shows."""

    def __init__(self):
        x = self.x = ctypes.CDLL("libX11.so.6")
        x.XOpenDisplay.restype = ctypes.c_void_p
        x.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x.XDefaultRootWindow.restype = ctypes.c_ulong
        x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        for size in (x.XDisplayWidth, x.XDisplayHeight):
            size.argtypes = [ctypes.c_void_p, ctypes.c_int]
        x.XGetImage.restype = ctypes.POINTER(XImage)
        x.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
                                ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
        x.XDestroyImage.argtypes = [ctypes.POINTER(XImage)]
        x.XCloseDisplay.argtypes = [ctypes.c_void_p]
        x.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        x.XInternAtom.restype = ctypes.c_ulong
        x.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_void_p] * 4
        x.XFree.argtypes = [ctypes.c_void_p]
        x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long,
                                 ctypes.c_void_p]
        x.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        self.test = ctypes.CDLL("libXtst.so.6")
        self.test.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int,
                                                ctypes.c_ulong]
        self.test.XTestFakeRelativeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                                           ctypes.c_int, ctypes.c_ulong]
        self.display = x.XOpenDisplay(None)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.x.XCloseDisplay(self.display)

    def pixels(self, top, height):
        """Those rows, as blue, green, red and a spare byte for each pixel."""
        every_plane, by_pixel = ctypes.c_ulong(-1).value, 2
        image = self.x.XGetImage(self.display, self.x.XDefaultRootWindow(self.display), 0, top,
                                 self.x.XDisplayWidth(self.display, 0), height, every_plane,
                                 by_pixel)
        data = ctypes.string_at(image.contents.data, image.contents.bytes_per_line * height)
        self.x.XDestroyImage(image)
        return data

    def scale(self):
        """Device pixels to a unit of the canvas, in a window as large as the screen."""
        width, height = (size(self.display, 0) for size in
                         (self.x.XDisplayWidth, self.x.XDisplayHeight))
        return min(width / 1280, height / 720)

    def row(self):
        """The one across its middle."""
        data = self.pixels(self.x.XDisplayHeight(self.display, 0) // 2, 1)
        return [(data[at + 2], data[at + 1], data[at]) for at in range(0, len(data), 4)]

    def count(self, colour):
        """How many pixels of the colour there are anywhere."""
        data = self.pixels(0, self.x.XDisplayHeight(self.display, 0))
        red, green, blue = colour
        planes = zip(data[2::4], data[1::4], data[::4])
        return sum(pixel == (red, green, blue) for pixel in planes)

    def is_even(self, pixels):
        """Whether all of the canvas is squares of one colour, so many to its width (#346)."""
        width, height = (size(self.display, 0) for size in
                         (self.x.XDisplayWidth, self.x.XDisplayHeight))
        across = int(1280 * self.scale())
        side, down = across // pixels, across * 9 // 16
        check(side * pixels == across, f"{across} device pixels are no whole number to each of {pixels}")
        left, data = (width - across) // 2, self.pixels((height - down) // 2, down)
        for plane in range(3):
            rows = [data[(y * width + left) * 4 + plane:(y * width + left + across) * 4:4]
                    for y in range(down)]
            for top in range(0, down, side):
                squares = b"".join(bytes([it]) * side for it in rows[top][::side])
                if rows[top:top + side] != [squares] * side:
                    return False
        return True

    def press(self, keysym):
        """A key, down for a few frames, as a keyboard sends it."""
        code = self.x.XKeysymToKeycode(self.display, keysym)
        for down in (1, 0):
            self.test.XTestFakeKeyEvent(self.display, code, down, 0)
            self.x.XSync(self.display, 0)
            time.sleep(0.1)

    def move(self, down):
        """The mouse, so many pixels down and none across, as a hand moves it."""
        self.test.XTestFakeRelativeMotionEvent(self.display, 0, round(down), 0)
        self.x.XSync(self.display, 0)
        time.sleep(0.03)

    def close_windows(self):
        """Asks every program's window to close, as its title bar's button does."""
        root = self.x.XDefaultRootWindow(self.display)
        protocols = self.x.XInternAtom(self.display, b"WM_PROTOCOLS", 0)
        close = self.x.XInternAtom(self.display, b"WM_DELETE_WINDOW", 0)
        windows, count = ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_uint()
        spare = ctypes.c_ulong()
        self.x.XQueryTree(self.display, root, ctypes.byref(spare), ctypes.byref(spare),
                          ctypes.byref(windows), ctypes.byref(count))
        for window in windows[:count.value]:
            message = (ctypes.c_long * 24)()  # an XEvent; its first field is a C int
            message[0], message[4], message[5], message[6], message[7] = (
                33, window, protocols, 32, close)  # ClientMessage, of 32-bit items
            self.x.XSendEvent(self.display, window, 0, 0, message)
        self.x.XFree(windows)
        self.x.XSync(self.display, 0)

    def wait_for(self, colour, seconds=20):
        """Where the first pixel of the colour is, once there is one; None if none came."""
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            row = self.row()
            if colour in row:
                return row.index(colour)
            time.sleep(0.01)
        return None


def a_save_changes_the_running_game(r):
    """#243: a real file, a real clock and a real window. A bar goes to the right, and an edit
    of the source gives it another colour and stops it where it is."""
    if not GENERATOR:
        return
    red, green, blue = (250, 10, 20), (10, 250, 20), (20, 10, 250)
    banner = (24, 24, 32)  # what the text is on (platform/overlay.c)

    def bar(colour, speed):
        return (f"const SPEED: f32 = {speed}\npersist x: !f32 = 0.0\n" + FRAME +
                "  x! += SPEED\n  screen!.fill_rect({ position = $.vec2(x, 0.0),\n"
                f"    size = $.vec2(100.0, 720.0), paint = $.rgb8{colour} }})\nend\n")

    path = r.program("saved", bar(red, "1.0"))
    seen, stderr = os.openpty()  # the time of a reload is said to a terminal only
    running = subprocess.Popen([r.ludo, str(path)], stderr=stderr,
                               env=r.environment)
    os.close(stderr)
    try:
        with Screen() as screen:
            check(screen.wait_for(red) is not None, "the bar is not on the screen")
            time.sleep(1)
            before = screen.wait_for(red)
            check(screen.count(banner) == 0, "there is a banner over a game that compiles")
            path.write_text("persist x: !f32 = \n", encoding="utf-8")
            time.sleep(0.5)
            after = screen.wait_for(red, 1)
            check(after is not None and after > before, "a mistake stopped the game")
            check(screen.count(banner) > 1000, "a mistake shows no banner (#244)")

            beside = path.with_suffix(".tmp")  # as an editor that replaces the file
            beside.write_text(bar(green, "0.0"), encoding="utf-8")
            beside.replace(path)
            stopped = screen.wait_for(green)
            check(stopped is not None and stopped >= after,
                  f"the edit did not show, or the bar went from {after} to {stopped}")
            time.sleep(0.2)
            check(screen.wait_for(green) == stopped, "the new constant did not stop the bar")
            check(screen.count(banner) == 0, "the banner stays after a save that compiles")
            path.write_text(bar(blue, "0.0"), encoding="utf-8")
            check(screen.wait_for(blue) == stopped, "the second edit did not show in its place")
        check(running.poll() is None, "the game ended")
        time.sleep(0.1)
    finally:
        running.terminate()
        running.wait(timeout=60)
    said = b""
    try:
        while part := os.read(seen, 65536):
            said += part
    except OSError:  # how Linux ends a terminal that nothing holds open
        pass
    os.close(seen)
    lines = said.decode().splitlines()
    times = re.findall(r"reloaded, ([0-9.]+) ms from save to screen", said.decode())
    print("save to screen:", ", ".join(f"{it} ms" for it in times))
    check(len(times) == 2 and len([line for line in lines if line.startswith("{")]) >= 1
          and all(0 < float(it) < 5000 for it in times), "what it said of the saves",
          said.decode())


def png(colour, size):
    """A square of one colour, as the bytes of a PNG file. A colour of four has an alpha."""
    def chunk(name, data):
        return (len(data).to_bytes(4, "big") + name + data
                + zlib.crc32(name + data).to_bytes(4, "big"))
    side = size.to_bytes(4, "big")
    kind = b"\x08\x06\0\0\0" if len(colour) == 4 else b"\x08\x02\0\0\0"
    rows = (b"\0" + bytes(colour) * size) * size
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", side + side + kind)
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def wait_until(holds, seconds=20):
    """Whether it came to hold."""
    until = time.monotonic() + seconds
    while not holds() and time.monotonic() < until:
        time.sleep(0.05)
    return holds()


def a_save_of_rooftops_reaches_its_picture_and_its_cat(r):
    """#346: the image that a game draws into was made before its first frame, and is still there.
    #365: one colour of the palette is the sky's and the cat's, and both have the new one. A PNG that
    is saved while the game runs is recoloured too, also a larger one."""
    if not GENERATOR:
        return
    indigo, dark_blue, green, cyan = (131, 118, 156), (29, 43, 83), (10, 250, 20), (10, 250, 250)
    shutil.copytree(ROOFTOPS.parent, r.directory / "rooftops")
    path = r.program("rooftops/rooftops", ROOFTOPS.read_text(encoding="utf-8"))
    palette, sprites = path.parent / "palette.ludo", path.parent / "art/sprites.png"
    running = subprocess.Popen([r.ludo, str(path)], stderr=subprocess.PIPE, env=r.environment)
    try:
        with Screen() as screen:
            check(screen.wait_for(indigo) is not None, "Rooftops has no roofs far away")
            check(screen.count(dark_blue) > 1000, "Rooftops has no sky")
            source, slot = palette.read_text(encoding="utf-8"), "colour = 0x1d2b53"
            check(source.count(slot) == 1, "Rooftops' dark blue is another one")
            saved = time.monotonic()
            palette.write_text(source.replace(slot, "colour = 0x0afa14"), encoding="utf-8")
            check(screen.wait_for(green) is not None, "the edit does not show")
            took = time.monotonic() - saved
            check(took < 1, f"a save took {took:.2f} seconds to reach the screen")
            check(screen.count(dark_blue) == 0, "the cat does not follow the palette")
            check(screen.is_even(320), "the picture is not what it was")

            cat = 16 * 16 * 0.9 * (4 * screen.scale()) ** 2  # what a tilt may leave of its square
            sprites.write_bytes(png(cyan, 48))
            check(wait_until(lambda: screen.count(cyan) > cat), "an edited PNG does not show")
            sprites.write_bytes(png(dark_blue, 64))
            check(wait_until(lambda: screen.count(cyan) == 0), "a second edit does not show")
            check(screen.count(dark_blue) == 0, "an edited PNG is not recoloured")
        check(running.poll() is None, "Rooftops ended")
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(said == "", "Rooftops said something", said)


def an_edited_image_shows_in_the_reference_program(r):
    """#252: the rock's own file, of other sizes, and one that is cut short."""
    if not GENERATOR:
        return
    green, blue, banner = (10, 250, 20), (20, 10, 250), (24, 24, 32)
    shutil.copytree(REFERENCE.parent, r.directory / "edited")
    path = r.program("edited/reference", REFERENCE.read_text(encoding="utf-8"))
    rock = path.parent / "art/rock.png"

    running = subprocess.Popen([r.ludo, str(path)], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, env=r.environment)
    try:
        with Screen() as screen:
            check(any(line.startswith(b"elapsed: 1.0") for line in running.stdout),
                  "it does not play")
            check(screen.count(green) == 0, "a rock is green before it was painted")
            rock.write_bytes(png(green, 3))
            check(wait_until(lambda: screen.count(green) > 100), "the green rock does not show")
            rock.write_bytes(png(blue, 200)[:-40])
            check(wait_until(lambda: screen.count(banner) > 1000), "a broken image shows no banner")
            check(screen.count(green) > 100 and screen.count(blue) == 0,
                  "a broken image does not keep the last good one")
            beside = rock.with_suffix(".tmp")
            beside.write_bytes(png(blue, 200))
            beside.replace(rock)
            check(wait_until(lambda: screen.count(blue) > 100), "the blue rock does not show")
            check(screen.count(green) == 0 and screen.count(banner) == 0,
                  "the green rock or the banner stays")
        check(running.poll() is None, "the reference program ended")
    finally:
        running.kill()
        printed, said = (it.decode() for it in running.communicate())
    check("elapsed: 1.0 " not in printed, "an edited image started the program again", printed)
    lines = said.splitlines()
    check(len(lines) == 1 and json.loads(lines[0])["producer"] == "run"
          and json.loads(lines[0])["entity"] == "rock", "what it said of the broken image", said)


def the_pixels_of_images_are_read(r):
    """#362: at top level and in a frame, the see-through ones too."""
    path = r.program("pixels", 'extern image glass = "glass.png"\nextern image leaf = "leaf.png"\n'
                     "fn count(image: $.graphics.Image, colour: u32) -> u64\n"
                     "  found: !u64 = 0\n  for p in image.read_pixels() do\n"
                     "    found! += 1 if p == colour\n  end\n  found\nend\n"
                     "at_first := count(glass, 0x00102030)\n" + FRAME
                     + "  corner := leaf.slice_image({ position = $.vec2(1.0, 2.0),\n"
                     "    size = $.vec2(5.0, 3.0) })\n  text: ![64]u8 = { [_] = 0 }\n"
                     '  $.print(format(text!, "{} {} {} {}", at_first, count(leaf, 0xff0afa14),\n'
                     "    count(corner, 0xff0afa14), count($.graphics.debug_image, 0xffff00ff)))\nend\n")
    path.with_name("glass.png").write_bytes(png((16, 32, 48, 0), 5))
    path.with_name("leaf.png").write_bytes(png((10, 250, 20), 7))
    result = r.run(path, "--frames", "1")
    check((result.stdout, result.stderr) == ("25 49 15 128\n", ""), "the pixels of images",
          result.stdout + result.stderr)
    target = r.program("unreadable", "picture := $.graphics.create_target_image($.vec2(8.0, 8.0))\n"
                       + FRAME + "  _ = picture.read_pixels()\nend\n")
    got = messages(r.run(target, "--frames", "1"))
    check(len(got) == 1 and got[0]["severity"] == "error" and "read_pixels" in got[0]["message"],
          "the pixels of a target image", str(got))


def a_pixel_image_is_written_and_read(r):
    """#363: at top level, in a frame, and at another size. A slice reads what is there now."""
    path = r.program("own", "persist own: !$.graphics.Image = "
                     "$.graphics.create_pixel_image($.vec2(4.0, 2.0))\n"
                     "persist part: !$.graphics.Image = own.slice_image({\n"
                     "  position = $.vec2(3.0, 1.0), size = $.vec2(1.0, 1.0) })\n"
                     "persist turn: !u32 = 0\n"
                     "fn paint(image: !$.graphics.Image, colour: u32)\n"
                     "  for p in image!.get_pixels() do\n    p! += colour\n  end\nend\n"
                     "paint(own!, 0xff000000)\n" + FRAME
                     + "  own!.resize_image($.vec2(3.0, 3.0)) if turn == 2\n"
                     "  paint(own!, 1)\n  turn! += 1\n"
                     "  screen!.fill_sprite({ image = own, position = $.vec2(0.0, 0.0),\n"
                     "    size = $.vec2(720.0, 720.0) })\n"
                     "  pixels := own.read_pixels()\n  text: ![64]u8 = { [_] = 0 }\n"
                     '  $.print(format(text!, "{} {} {}", pixels.len, pixels[0],\n'
                     "    part.read_pixels()[0]))\nend\n")
    result = r.run(path, "--frames", "3")
    full = 0xFF000000
    check((result.stdout, result.stderr)
          == (f"8 {full + 1} {full + 1}\n8 {full + 2} {full + 2}\n9 1 0\n", ""),
          "the pixels of a pixel image", result.stdout + result.stderr)


def a_picture_is_decoded_from_its_bytes(r):
    """#364: as the same file declared, at top level and in a frame, and what is damaged is refused."""
    glass, leaf = png((16, 32, 48, 0), 5), png((10, 250, 20), 7)
    damaged = leaf[:-20] + bytes([leaf[-20] ^ 1]) + leaf[-19:]

    def constant(name, data):
        return f"const {name}: [{len(data)}]u8 = {{ {', '.join(map(str, data))} }}\n"

    path = r.program("decoded", 'extern image glass = "glass.png"\nextern image leaf = "leaf.png"\n'
                     + constant("GLASS", glass) + constant("LEAF", leaf) + constant("DAMAGED", damaged)
                     + "persist own: !$.graphics.Image = "
                     "$.graphics.create_pixel_image($.vec2(1.0, 1.0))\n"
                     "fn compare(name: string, wanted: []u32, got: []u32)\n"
                     "  same: !u64 = 0\n  for i, p in got.pairs() do\n"
                     "    same! += 1 if p == wanted[i]\n  end\n  text: ![64]u8 = { [_] = 0 }\n"
                     '  $.print(format(text!, "{} {} {}", name, got.len, same))\nend\n'
                     "fn decode(image: !$.graphics.Image, bytes: []u8)\n"
                     "  image!.decode_image(bytes) rescue err then\n"
                     '    $.print("malformed") if err == $.graphics.DecodeError.malformed\n    return\n  end\nend\n'
                     'decode(own!, GLASS)\ncompare("top", glass.read_pixels(), own.read_pixels())\n'
                     + FRAME + '  decode(own!, "no picture")\n  decode(own!, DAMAGED)\n'
                     '  compare("kept", glass.read_pixels(), own.read_pixels())\n'
                     '  decode(own!, LEAF)\n  compare("frame", leaf.read_pixels(), own.read_pixels())\n'
                     "end\n")
    path.with_name("glass.png").write_bytes(glass)
    path.with_name("leaf.png").write_bytes(leaf)
    result = r.run(path, "--frames", "1")
    check((result.stdout, result.stderr)
          == ("top 25 25\nmalformed\nmalformed\nkept 25 25\nframe 49 49\n", ""),
          "pictures decoded from their bytes", result.stdout + result.stderr)


def a_pixel_image_goes_on_through_a_save(r):
    """#363: the picture that a program made once is there after an edit of its code."""
    if not GENERATOR:
        return
    green, blue = (10, 250, 20), (20, 10, 250)

    def painter(colour, x):
        return ("persist own: !$.graphics.Image = "
                "$.graphics.create_pixel_image($.vec2(2.0, 2.0))\n"
                "persist painted: !bool = false\n" + FRAME + "  if not painted then\n"
                f"    for p in own!.get_pixels() do\n      p! = {colour}\n    end\n"
                "    painted! = true\n  end\n"
                "  screen!.fill_rect({ position = $.vec2(0.0, 0.0),\n"
                f"    size = $.vec2({x}, 720.0), paint = $.rgb8{blue} }})\n"
                "  screen!.fill_sprite({ image = own, "
                f"position = $.vec2({x}, 360.0),\n    size = $.vec2(100.0, 720.0) }})\nend\n")

    path = r.program("painted", painter("0xff0afa14", "100.0"))
    running = subprocess.Popen([r.ludo, str(path)], env=r.environment)
    try:
        with Screen() as screen:
            first = screen.wait_for(green)
            check(first is not None, "a pixel image is not on the screen")
            path.write_text(painter("0xffff0000", "600.0"), encoding="utf-8")
            until = time.monotonic() + 10
            then = first
            while first is not None and then is not None and then <= first \
                    and time.monotonic() < until:
                time.sleep(0.05)
                then = screen.wait_for(green, 1)
            check(first is not None and then is not None and then > first,
                  "a pixel image is not there after a save", f"{first} {then}")
            check(running.poll() is None, "the game stopped")
    finally:
        running.kill()
        running.wait()


def an_edited_image_has_its_new_size(r):
    """#340: a program that goes on asks again, and has the size of the file as it is now.
    #362: so has it the version and the pixels."""
    if not GENERATOR:
        return
    path = r.program("size", 'extern image rock = "size.png"\npersist last: !f32 = 0.0\n' + FRAME
                     + "  size := rock.image_size()\n  return if size.x == last\n"
                     "  last! = size.x\n  pixels := rock.read_pixels()\n  text: ![64]u8 = { [_] = 0 }\n"
                     '  $.print(format(text!, "{} {}: {} of {}, {}", size.x, size.y,\n'
                     "    pixels.len, pixels[pixels.len - 1], rock.image_version()))\nend\n")
    picture = path.with_suffix(".png")
    picture.write_bytes(png((10, 250, 20), 3))
    running = subprocess.Popen([r.ludo, str(path)], stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL, env=r.environment)
    stop = threading.Timer(30, running.kill)
    stop.start()
    try:
        first = running.stdout.readline()
        picture.write_bytes(png((250, 10, 20), 200))
        second = running.stdout.readline()
        check((first, second) == (f"3.0 3.0: 9 of {0xFF0AFA14}, 1\n".encode(),
                                   f"200.0 200.0: 40000 of {0xFFFA0A14}, 2\n".encode()),
              "the size, the pixels and the version of an edited image",
              f"{first} {second}")
    finally:
        stop.cancel()
        running.kill()
        running.communicate()


def a_fault_pauses_the_window(r):
    """#250: the report over the last picture, a fix that goes on from there, F5, and closing."""
    if not GENERATOR:
        return
    red, green, banner, f5 = (250, 10, 20), (10, 250, 20), (24, 24, 32), 0xFFC2

    def wait_for_the_report(screen):
        until = time.monotonic() + 20
        while screen.count(banner) < 1000 and time.monotonic() < until:
            time.sleep(0.05)
        return screen.count(banner) >= 1000

    def bar(colour, speed, divisor):
        """It faults on the frame whose divisor is 0."""
        return ("persist x: !f32 = 0.0\npersist left: !i32 = 120\n" + FRAME +
                f"  x! += {speed}\n  left! -= 1\n  _ = 1 / ({divisor})\n"
                "  screen!.fill_rect({ position = $.vec2(x, 0.0),\n"
                f"    size = $.vec2(100.0, 720.0), paint = $.rgb8{colour} }})\nend\n")

    path = r.program("pauses", bar(red, "4.0", "left"))
    running = subprocess.Popen([r.ludo, str(path)], stderr=subprocess.PIPE,
                               env=r.environment)
    try:
        with Screen() as screen:
            check(wait_for_the_report(screen), "a fault shows no report")
            stopped = screen.wait_for(red, 1)
            time.sleep(0.5)
            check(stopped is not None and screen.wait_for(red, 1) == stopped,
                  "the last picture is not under the report, or it moves")
            screen.press(f5)
            check(screen.wait_for(red, 1) < stopped and screen.count(banner) == 0,
                  "F5 did not start the paused game again")
            check(wait_for_the_report(screen) and screen.wait_for(red, 1) == stopped,
                  "it did not come to the same fault again")
            path.write_text(bar(green, "0.0", "left * 0 + 1"), encoding="utf-8")
            after = screen.wait_for(green)  # the frame that faulted had moved it once more
            check(after is not None and abs(after - stopped - 4 * screen.scale()) <= 1,
                  f"the fix did not go on from the fault: from {stopped} to {after}")
            check(screen.count(banner) == 0, "the report stays after the fix")
            screen.press(f5)
            check(screen.wait_for(green, 1) == 0, "F5 did not start the playing game again")
            path.write_text(bar(red, "0.0", "left * 0"), encoding="utf-8")
            check(wait_for_the_report(screen), "the second fault shows no report")
            screen.close_windows()
            check(running.wait(timeout=60) == 1, "closing a paused game is no failure")
    finally:
        running.kill()
        said = running.communicate()[1].decode()
    check(len(said.splitlines()) == 3 and said.count('"divide-by-zero"') == 3,
          "each fault is not told once", said)

    path = r.program("top", "n: u8 = 255\n_ = n + 1\n" + FRAME + "end\n")
    running = subprocess.Popen([r.ludo, str(path)], stderr=subprocess.PIPE,
                               env=r.environment)
    try:
        with Screen() as screen:
            check(wait_for_the_report(screen), "a fault before the first frame shows no report")
            screen.close_windows()
            check(running.wait(timeout=60) == 1, "closing that window is no failure")
    finally:
        running.kill()
        running.communicate()


def windows_paths_are_one_file(r):
    """`\\`, `/` and a relative path name one program, with one place for its files."""
    folder = REFERENCE.parent
    drive = str(REFERENCE)
    for shown, cwd in ((drive, None), (drive.replace("\\", "/"), None),
                       (ntpath.join(".", REFERENCE.name), folder),
                       (ntpath.join("..", folder.name, REFERENCE.name), folder)):
        result = subprocess.run([r.ludo, "--frames", "2", shown], capture_output=True, cwd=cwd,
                                encoding="utf-8", env=r.environment, timeout=120)
        check(result.returncode == 0 and result.stderr == "", f"{shown} did not run",
              result.stderr)
    beside = r.program("other/again", "extern storage save\n" + FRAME + "end\n")
    for shown, cwd in ((str(beside), r.directory), ("other\\again.ludo", r.directory)):
        subprocess.run([r.ludo, "--frames", "2", shown], cwd=cwd, env=r.environment, timeout=120)
    check(len(list(r.data.glob("ludo/again-*"))) == 1, "one program has two places for its files")


def main():
    if len(sys.argv) != 2:
        print("usage: check-play.py LUDO", file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as directory:
        runners = [Runner(sys.argv[1], Path(directory) / engine.strip("-"), engine)
                   for engine in ENGINES]
        for r in runners:
            before = failures
            the_reference_program_plays(r)
            the_invaders_play(r)
            mypong_plays_a_match(r)
            rooftops_plays_itself(r)
            the_rectangle_plays(r)
            a_slot_of_a_mebibyte_reads_back(r)
            the_pixels_of_images_are_read(r)
            a_pixel_image_is_written_and_read(r)
            a_picture_is_decoded_from_its_bytes(r)
            a_program_with_no_frame_needs_no_display(r)
            a_fault_is_reported_and_keeps_the_save(r)
            what_the_host_cannot_draw_stops_the_run(r)
            a_failed_save_is_a_warning_and_the_game_goes_on(r)
            a_folder_may_have_any_name(r)
            printing_is_not_held_back(r)
            a_tool_lists_a_folder_and_reads_its_files(r)
            a_tool_writes_files_in_its_folder(r)
            a_tool_deletes_and_renames_files_in_its_folder(r)
            if failures != before:
                print(f"check-play: the failures above are {r.engine[0]}", file=sys.stderr)
        r = Runner(sys.argv[1], Path(directory) / "both")
        runners.append(r)
        the_examples_libraries_are_the_projects(r)
        the_copies_of_nekomata_are_one_version(r)
        the_invaders_keep_their_best_score(r)
        mypong_keeps_what_a_visit_left(r)
        mypong_answers_two_players_keys(r)
        mypong_follows_the_mouse(r)
        a_missing_asset_says_where_it_looked(r)
        a_save_goes_from_one_engine_to_the_other(r)
        a_program_is_compiled_where_it_can_be(r)
        a_run_has_one_engine(r)
        a_tool_is_started_on_a_folder(r)
        a_fault_reports_the_same_compiled(r)
        a_save_changes_the_running_game(r)
        a_save_of_rooftops_reaches_its_picture_and_its_cat(r)
        an_edited_image_shows_in_the_reference_program(r)
        an_edited_image_has_its_new_size(r)
        a_pixel_image_goes_on_through_a_save(r)
        a_fault_pauses_the_window(r)
        what_the_host_cannot_draw_pauses_the_window(r)
        if WINDOWS:
            windows_paths_are_one_file(r)
        for r in runners:
            r.clean_up()
    if failures != 0:
        print(f"check-play: {failures} check(s) failed", file=sys.stderr)
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
