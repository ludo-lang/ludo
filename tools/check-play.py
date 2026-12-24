#!/usr/bin/env python3
"""Run programs through `ludo FILE.ludo`, as a player starts them (#175).

The host's own tests call it through its vtable; this is the CLI over it: the loop and
its rate, the exit status, what goes to stdout and what to stderr, and the files a run
leaves. `make platform-check` passes the binary it built. Needs an X server and a Vulkan
driver, as that target does.

WHAT THIS CANNOT CHECK

That the game is any good to play, or that a real GPU, sound card or pad works. The rate
is held from one side only: a shared machine can be slow, and never fast.
"""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
REFERENCE = ROOT / "docs/spec/reference/reference.ludo"
FRAME = "frame(screen: !Target, scratch: !Scratch)\n"

failures = 0


def check(holds, what, shown=""):
    global failures
    if not holds:
        failures += 1
        print(f"check-play: {what}\n{shown}", file=sys.stderr)


class Runner:
    def __init__(self, ludo, directory):
        self.ludo = str(Path(ludo).resolve())
        self.directory = Path(directory)
        self.data = self.directory / "data"
        # SDL's silent device: without a card, ALSA itself writes to stderr.
        self.environment = dict(os.environ, XDG_DATA_HOME=str(self.data), SDL_AUDIO_DRIVER="dummy")

    def run(self, path, *options, display=True):
        environment = dict(self.environment)
        if not display:
            environment.pop("DISPLAY", None)
        return subprocess.run([self.ludo, *options, str(path)], capture_output=True, text=True,
                              env=environment, timeout=120)

    def program(self, name, source):
        path = self.directory / f"{name}.ludo"
        path.write_text(source)
        return path

    def files(self, stem):
        """The one directory this program was given, or None."""
        found = list(self.data.glob(f"ludo/{stem}-*"))
        return found[0] if len(found) == 1 else None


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
    print(f"reference.ludo: {frames} frames in {took:.2f} s, startup included")
    check(result.returncode == 0 and result.stderr == "", "the reference program stopped",
          result.stderr)
    check(took >= (frames - 1) / 60, f"{frames} frames took only {took:.2f} s")
    check([line for line in result.stdout.splitlines() if line.startswith("elapsed")]
          == ["elapsed: 1.0 (7 chars, 0 live)", "elapsed: 2.0 (7 chars, 0 live)"],
          "it printed something else", result.stdout)
    files = r.files("reference")
    check(files is not None and (files / "save1.slot").is_file() and (files / "window").is_file(),
          "its save or its window was not kept")


def a_program_with_no_frame_needs_no_display(r):
    path = r.program("hello", '$.print("hello")\n')
    result = r.run(path, display=False)
    check((result.returncode, result.stdout, result.stderr) == (0, "hello\n", ""),
          "hello did not run", result.stderr)
    check(r.files("hello") is None, "a program that keeps nothing was given a directory")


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
    files = r.files("fault")
    check(files is not None and (files / "save.slot").read_text() == "kept",
          "the fault lost the save")


def a_missing_asset_says_where_it_looked(r):
    path = r.program("asset", 'extern image rock = "art/rock.png"\n' + FRAME + "end\n")
    result = r.run(path, "--frames", "60")
    got = messages(result)
    check(result.returncode == 1 and len(got) == 1
          and got[0]["fault"]["kind"] == "asset-resolution-failure"
          and got[0]["fault"]["path"] == str(r.directory / "art/rock.png")
          and got[0]["fault"]["frame"] == 0, "the missing asset", result.stderr)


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


def a_failed_save_is_a_warning_and_the_game_goes_on(r):
    path = r.program("full", "extern storage first\nextern storage save\n" + FRAME +
                     '  $.storage.write(save, "x") rescue return\n  $.print("turn")\nend\n')
    result = r.run(path, "--frames", "1")
    files = r.files("full")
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


def main():
    if len(sys.argv) != 2:
        print("usage: check-play.py LUDO", file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as directory:
        r = Runner(sys.argv[1], directory)
        the_reference_program_plays(r)
        a_program_with_no_frame_needs_no_display(r)
        a_fault_is_reported_and_keeps_the_save(r)
        a_missing_asset_says_where_it_looked(r)
        what_the_host_cannot_draw_stops_the_run(r)
        a_failed_save_is_a_warning_and_the_game_goes_on(r)
    if failures != 0:
        print(f"check-play: {failures} check(s) failed", file=sys.stderr)
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
