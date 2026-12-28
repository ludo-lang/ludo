#!/usr/bin/env python3
"""Measure save-to-screen, cold start and check at the three sizes of ch8 6 (#254), and of mypong,
a whole game (#287).

  tools/measure_times.py build/play/ludo                  prints the numbers
  tools/measure_times.py build/play/ludo --write PAGE     and writes them as a page

`make measure` and `make measure-page` build that ludo and run this. It needs Linux on
x86-64, an X server and a Vulkan driver, as `make platform-check` does; without a display,
`xvfb-run -a make measure`. Use a build without sanitizers.

A slow number is no failure: the exit status is 1 only where a program does not check, start
or reload.
"""

import argparse
from collections import namedtuple
import datetime
import os
from pathlib import Path
import platform
import select
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True  # leave no __pycache__ in tools/
from generate_program import SHAPES, write_program

ROOT = Path(__file__).resolve().parent.parent
TARGET = 1.0  # seconds, ch8 6.4
RUNS = 10
GIVE_UP = 60  # seconds without an answer: it hangs, and is not slow
NAMES = {"single": "Single file", "small": "Small game", "substantial": "Substantial"}

# The runner looks at the files every 100 ms, and a save counts at the first look that finds
# nothing more changed (src/driver/watch.c). So it waits 100 to 200 ms, and 100 at best.
NOTICING = 0.100

COLOUR = "$.rgb8(255, 255, 255)"
END = "  })\nend\n"
SHOWN = "shown"
MYPONG = ROOT / "examples/mypong"
MYPONG_DRAWS = "  game.draw(state!, screen!)\n"
MYPONG_CYAN = "Colour = { r = 0x75, g = 0xce, b = 0xc8 }"
RELOADED = b"ms from save to screen"

# save, cold and check are each run's seconds.
Size = namedtuple("Size", "name lines modules persists save cold check")


# ---- Measuring ---------------------------------------------------------------------------


def fail(what, shown=""):
    sys.exit(f"measure_times: {what}\n{shown[:2000]}")


def time_check(ludo, entry):
    begun = time.perf_counter()
    result = subprocess.run([ludo, "check", str(entry)], capture_output=True, text=True,
                            timeout=GIVE_UP)
    taken = time.perf_counter() - begun
    if result.returncode != 0 or result.stdout or result.stderr:
        fail(f"{entry} does not check clean", result.stderr + result.stdout)
    return taken


def wait_for(stream, text, running):
    """Reads until the text is there, and returns when that was."""
    said = b""
    until = time.monotonic() + GIVE_UP
    while text not in said:
        ready, _, _ = select.select([stream], [], [], max(0, until - time.monotonic()))
        try:
            part = os.read(stream, 65536) if ready else b""
        except OSError:  # how Linux ends a terminal that nothing holds open
            part = b""
        if not part:
            fail(f"{running.args} never said {text.decode()!r}", said.decode(errors="replace"))
        said += part
    return time.perf_counter()


class Playing:
    """The program in its window, compiled. Its stderr is a terminal, because the runner tells
    of a reload to a terminal only."""

    def __init__(self, ludo, entry, environment):
        self.terminal, stderr = os.openpty()
        self.begun = time.perf_counter()
        self.running = subprocess.Popen([ludo, "--compiled", str(entry)], stderr=stderr,
                                        stdout=subprocess.PIPE, env=environment)
        os.close(stderr)

    def __enter__(self):
        """Once the first frame is on the screen."""
        try:
            shown = wait_for(self.running.stdout.fileno(), SHOWN.encode(), self.running)
        except SystemExit:
            self.__exit__()
            raise
        self.cold = shown - self.begun
        return self

    def __exit__(self, *_):
        self.running.kill()
        self.running.wait()
        self.running.stdout.close()
        os.close(self.terminal)

    def time_save(self, entry, text):
        begun = time.perf_counter()
        entry.write_text(text, encoding="utf-8", newline="\n")
        return wait_for(self.terminal, RELOADED, self.running) - begun


def replace_once(text, old, new):
    if text.count(old) != 1:
        fail(f"the program to measure no longer has {old!r} once")
    return text.replace(old, new)


def measure(ludo, entry, edited, edit):
    """The save, cold and check of the program at `entry`, which prints SHOWN in its second frame,
    so that the first has been shown. A save writes edit(run) to the file `edited`."""
    # SDL's silent device: a machine without a sound card would only add its complaints.
    with tempfile.TemporaryDirectory() as data:
        environment = dict(os.environ, SDL_AUDIO_DRIVER="dummy", XDG_DATA_HOME=data)
        cold = []
        for _ in range(RUNS):
            with Playing(ludo, entry, environment) as playing:
                cold.append(playing.cold)
        saves = []
        with Playing(ludo, entry, environment) as playing:
            for run in range(RUNS):
                # Saves fall anywhere between two of the runner's looks, as a person's do.
                time.sleep(0.25 + run / RUNS / 10)
                saves.append(playing.time_save(edited, edit(run)))
    return saves, cold


def measure_shape(ludo, shape, name):
    with tempfile.TemporaryDirectory() as directory:
        entry, lines = write_program(shape, Path(directory) / "program")
        checks = [time_check(ludo, entry) for _ in range(RUNS)]
        source = entry.read_text(encoding="utf-8")
        if not source.endswith(END):
            fail("generate_program.py writes another main.ludo than this knows")
        source = source[:-len("end\n")] + f'  $.print("{SHOWN}") if tick == 2\nend\n'
        entry.write_text(source, encoding="utf-8", newline="\n")
        saves, cold = measure(ludo, entry, entry, lambda run: replace_once(
            source, COLOUR, f"$.rgb8({run}, 200, 100)"))
    return Size(NAMES[name], lines, shape.modules, shape.persists, saves, cold, checks)


def measure_mypong(ludo):
    """The game as it stands, on its title screen. The edit is the colour of its logo."""
    with tempfile.TemporaryDirectory() as directory:
        entry = Path(directory) / "mypong/mypong.ludo"
        shutil.copytree(MYPONG, entry.parent)
        checks = [time_check(ludo, entry) for _ in range(RUNS)]
        listed = subprocess.run([ludo, "files", str(entry)], capture_output=True, check=True)
        files = [os.fsdecode(name) for name in listed.stdout.split(b"\0")
                 if name.endswith(b".ludo")]
        lines = sum(Path(name).read_text(encoding="utf-8").count("\n") for name in files)
        source = entry.read_text(encoding="utf-8")
        persists = sum(line.startswith("persist ") for line in source.splitlines())
        entry.write_text(replace_once(source, MYPONG_DRAWS, MYPONG_DRAWS
                                      + f'  $.print("{SHOWN}") if state.frames == 2\n'),
                         encoding="utf-8", newline="\n")
        palette = entry.parent / "looks/colours.ludo"
        colours = palette.read_text(encoding="utf-8")
        saves, cold = measure(ludo, entry, palette, lambda run: replace_once(
            colours, MYPONG_CYAN, MYPONG_CYAN.replace("0x75", f"0x{0x40 + run:02x}")))
    return Size("mypong", lines, len(files) - 1, persists, saves, cold, checks)


# ---- Telling -----------------------------------------------------------------------------


def ms(seconds):
    return f"{seconds * 1000:,.0f}"


def with_range(times):
    return f"{ms(median(times))} ms ({ms(min(times))} to {ms(max(times))})"


def summary(sizes):
    rows = [f"{'':12} {'save to screen':>15} {'cold start':>12} {'check':>9}"]
    rows += [f"{it.name:12} {ms(median(it.save)) + ' ms':>15} {ms(median(it.cold)) + ' ms':>12} "
             f"{ms(median(it.check)) + ' ms':>9}" for it in sizes]
    return "\n".join(rows)


def steps(it):
    """What the fastest save's time goes to. The fastest runs, because the save and the check
    are measured apart, and what else the machine did would show as a step."""
    check = min(it.check)
    return {"noticing the save": NOTICING, "reading and checking": check,
            "compiling, swapping and drawing": max(0.0, min(it.save) - NOTICING - check)}


def verdict(sizes):
    lines = []
    for it in sizes:
        over = median(it.save) - TARGET
        if over > 0:
            step, taken = max(steps(it).items(), key=lambda item: item[1])
            lines.append(f"**{it.name} misses the target by {ms(over)} ms.** The longest step is "
                         f"{step}, about {ms(taken)} ms.")
    return "\n\n".join(lines) or "**All three sizes meet the target of 1 second, and so does mypong.**"


def page(sizes, machine):
    rows = "\n".join(f"| {it.name} | {it.lines:,} | {it.modules} | {it.persists} "
                     f"| {with_range(it.save)} | {with_range(it.cold)} | {with_range(it.check)} |"
                     for it in sizes)
    parts = "\n".join(f"| {it.name} | " + " | ".join(f"{ms(taken)} ms"
                                                    for taken in steps(it).values()) + " |"
                      for it in sizes)
    about = "\n".join(f"- {what}: {value}" for what, value in machine.items())
    return f"""\
# From a save to the screen

<!-- Written by tools/measure_times.py: run `make measure-page` instead of editing. -->

How long the keeper compiler takes at the three sizes of
[chapter 8 6](spec/08-conformance.md#6-the-reload-latency-measurement), which asks every
implementation to publish these numbers. The target for a save is 1 second.

{verdict(sizes)}

| Size | Lines | Modules | `persist` | Save to screen | Cold start | Whole-project check |
|---|---:|---:|---:|---:|---:|---:|
{rows}

Each number is the median of {RUNS} runs, with the fastest and the slowest.

- **Save to screen**: from just before the source file is written until the runner says that the
  first frame of the new code is on the screen. The game keeps playing meanwhile. The edit is a
  colour, in the entry file or in mypong's palette; every save compiles the whole program again,
  whichever file it is in.
- **Cold start**: from starting `ludo --compiled` until the second frame, so that the first is on
  the screen. The files are in the system's cache already.
- **Whole-project check**: all of `ludo check`.

The three sizes are made by `tools/generate_program.py`, **without the C library** that chapter 8
links into the two larger ones: `extern fn` is not supported yet. The last row is a whole game,
[mypong](../examples/mypong/mypong.ludo), on its title screen, with its images and sounds.

## Where a save's time goes

| Size | Noticing the save | Reading and checking | Compiling, swapping and drawing |
|---|---:|---:|---:|
{parts}

An estimate, from the fastest runs. The runner looks at the files every 100 ms and waits until
they stop changing, which takes 100 to 200 ms, and 100 ms in the fastest save. The check is
measured by itself, and the last column is what is left.

## The machine

{about}

`make measure` prints the numbers without changing this page.
"""


def first_line_of(path, start):
    try:
        for line in Path(path).read_text(encoding="utf-8").splitlines():
            if line.startswith(start):
                return line[len(start):].strip(" \t:=\"")
    except OSError:
        pass
    return "unknown"


def git(*args):
    result = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    return result.stdout.strip() if result.returncode == 0 else "unknown"


def describe_machine(load):
    memory = first_line_of("/proc/meminfo", "MemTotal").split()[0]
    memory = f"{int(memory) / 2**20:.0f} GiB" if memory.isdigit() else memory
    commit = git("rev-parse", "--short", "HEAD")
    if git("status", "--porcelain", "--", "src"):
        commit += " with changes in src/"
    return {
        "Processor": f"{first_line_of('/proc/cpuinfo', 'model name')}, {os.cpu_count()} cores",
        "Memory": memory,
        "System": f"{first_line_of('/etc/os-release', 'PRETTY_NAME')}, {platform.machine()}",
        "Graphics": "a GPU" if any(Path("/dev/dri").glob("renderD*"))
                    else "no GPU: the processor draws",
        "Load before the first run": f"{load:.1f} (0 is a quiet machine)",
        "Measured": f"{datetime.date.today()}, at commit {commit}",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("ludo", type=Path, help="a ludo that plays: build/play/ludo")
    parser.add_argument("--write", type=Path, metavar="PAGE", help="the page to write")
    args = parser.parse_args()
    machine = describe_machine(os.getloadavg()[0])
    ludo = str(args.ludo.resolve())
    sizes = [measure_shape(ludo, shape, name) for name, shape in SHAPES.items()]
    sizes.append(measure_mypong(ludo))
    print(summary(sizes))
    print(verdict(sizes).replace("**", ""))
    if args.write:
        args.write.write_text(page(sizes, machine), encoding="utf-8", newline="\n")
        print(f"wrote {args.write}")


if __name__ == "__main__":
    main()
