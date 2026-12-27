#!/usr/bin/env python3
"""Measure how the time `ludo check` takes grows with the program (#253).

  tools/check-scaling.py build/ludo

Checks generated programs of 5,000 and 50,000 lines (tools/generate_program.py), as one file
and as the ch8 6.2 shape in modules, and prints the times and their ratio, which is about 10
where the time grows with the length alone. Use a build without sanitizers. The exit
status is 1 where a program does not check clean, or a ratio is over LIMIT.
"""

from pathlib import Path
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True  # leave no __pycache__ in tools/
from generate_program import SHAPES, Shape, write_program

RUNS = 5
# Between what a noisy machine makes of 10, and the 100 of a time that grows with the square.
LIMIT = 25

PAIRS = {
    "one file": (Shape(5_000, 0, 1), Shape(50_000, 0, 1)),
    "modules": (SHAPES["small"], SHAPES["substantial"]),
}


def seconds(ludo, entry):
    """The fastest of a few checks: the others are the same work with interruptions."""
    fastest = None
    for _ in range(RUNS):
        start = time.perf_counter()
        result = subprocess.run([ludo, "check", str(entry)], capture_output=True, text=True)
        taken = time.perf_counter() - start
        if result.returncode != 0 or result.stdout or result.stderr:
            sys.exit(f"check-scaling: {entry} does not check clean\n"
                     f"{(result.stderr + result.stdout)[:1000]}")
        fastest = taken if fastest is None else min(fastest, taken)
    return fastest


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: check-scaling.py PATH-TO-LUDO")
    ludo = str(Path(sys.argv[1]).resolve())
    slow = False
    for name, shapes in PAIRS.items():
        times = []
        for shape in shapes:
            with tempfile.TemporaryDirectory() as directory:
                entry, lines = write_program(shape, directory)
                times.append(seconds(ludo, entry))
            print(f"{name}: {lines} lines, {shape.modules} modules: {times[-1]:.3f} s")
        ratio = times[1] / times[0]
        slow = slow or ratio > LIMIT
        print(f"{name}: {ratio:.1f} times as long")
    return 1 if slow else 0


if __name__ == "__main__":
    sys.exit(main())
