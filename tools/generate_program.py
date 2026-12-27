#!/usr/bin/env python3
"""Write a ludo program of a given size and shape, to measure an implementation with.

  tools/generate_program.py --shape substantial build/generated
  tools/generate_program.py --lines 50000 build/generated          one file of that length

Chapter 8 6.2 defines three reference sizes by shape: lines, modules and `persist`
declarations. SHAPES is that table, without its linked C library. Any other size is made
from --lines, --modules and --persists.

The same arguments always write the same bytes. A program is whole: it checks clean, it
plays, and its frame reaches every function, so no implementation can skip part of it.
Import `write_program` to generate from another tool.
"""

import argparse
from collections import namedtuple
from pathlib import Path
import sys

Shape = namedtuple("Shape", "lines modules persists")

SHAPES = {
    "single": Shape(lines=200, modules=0, persists=1),
    "small": Shape(lines=5_000, modules=10, persists=5),
    "substantial": Shape(lines=50_000, modules=100, persists=10),
}

# A module calls into this many of the modules before it.
USES = 3
# A stage calls this many parts, so that no function grows with the program.
PARTS_IN_STAGE = 10

# What a module is made of, over and over: a few small declarations about one thing.
PART = """\
const SPEED_{n}: f32 = {speed}

pub type Mover{n} = struct
  x:     f32 = 0.0
  speed: f32 = SPEED_{n}
  hits:  u32 = 0
end

type Mode{n} = enum
  resting
  moving(f32)
end

fn advance_{n}(m: !Mover{n}, by: f32)
  m!.x += m.speed * by
  m!.hits += 1 if m.x > LIMIT
  m!.x = 0.0 if m.x > LIMIT
end

fn mode_{n}(m: Mover{n}) -> Mode{n}
  return Mode{n}.resting if m.hits > 3
  Mode{n}.moving(m.speed)
end

fn drift_{n}(mode: Mode{n}) -> f32
  match mode do
    resting then
      return 0.0
    end
    moving(speed) then
      return speed * 0.5
    end
  end
end

pub fn step_{n}(seed: f32) -> f32
  m: !Mover{n} = {{ x = seed }}
  for i in 0..<TURNS do
    advance_{n}(m!, i as f32)
  end
  {ahead} + drift_{n}(mode_{n}(m)) + m.x
end

"""
PART_LINES = PART.count("\n")


def module_name(index):
    return f"part_{index:03}"


def stages(parts):
    """The functions that call every part, and `run`, which calls those."""
    out = []
    count = 0
    for start in range(0, parts, PARTS_IN_STAGE):
        out.append(f"fn stage_{count}(seed: f32) -> f32\n  total: f32 = 0.0\n")
        out += [f"  total += step_{n}(seed)\n"
                for n in range(start, min(start + PARTS_IN_STAGE, parts))]
        out.append("  total\nend\n\n")
        count += 1
    out.append("pub fn run(seed: f32) -> f32\n  total: f32 = 0.0\n")
    out += [f"  total += stage_{n}(seed)\n" for n in range(count)]
    out.append("  total\nend\n")
    return "".join(out)


def body(lines, ahead_of):
    """About `lines` lines of declarations. ahead_of(n) is a term part n adds: a call or a value."""
    parts = max(1, round(lines / (PART_LINES + 1 + 5 / PARTS_IN_STAGE)))
    made = ["const LIMIT: f32 = 640.0\nconst TURNS: u32 = 3\n\n"]
    made += [PART.format(n=n, speed=f"{1 + n % 9}.5", ahead=ahead_of(n))
             for n in range(parts)]
    return "".join(made) + stages(parts)


def module(index, lines):
    earlier = range(max(0, index - USES), index)

    def ahead(n):
        # Part 0 calls nothing, so a chain of modules is one call deep and not 100.
        if n == 0 or not earlier:
            return "seed"
        return f"{module_name(earlier[n % len(earlier)])}.step_0(seed)"

    uses = "".join(f'use "./{module_name(i)}.ludo"\n' for i in earlier)
    return uses + ("\n" if uses else "") + body(lines, ahead)


def entry(shape):
    names = [module_name(i) for i in range(shape.modules)]
    owner = f"{names[0]}." if names else ""
    persists = ["persist tick: !u64 = 0\n"]
    persists += [f"persist mover_{i}: !{owner}Mover0 = {{ x = {i}.0 }}\n"
                 for i in range(1, shape.persists)]
    frame = ["frame(screen: !Target, scratch: !Scratch)\n", "  tick! += 1\n",
             "  x: f32 = (tick % 640) as f32\n"]
    frame += [f"  mover_{i}!.x += 1.0\n  x += mover_{i}.x\n" for i in range(1, shape.persists)]
    frame += [f"  x += {name}.run(1.0)\n" for name in names] or ["  x += run(1.0)\n"]
    frame += ["  screen!.fill_rect({\n",
              "    position = $.vec2(x % 640.0, 20.0), size = $.vec2(8.0, 8.0),\n",
              "    paint = $.rgb8(255, 255, 255),\n", "  })\n", "end\n"]
    tail = "\n" + "".join(persists) + "\n" + "".join(frame)
    if names:
        return "".join(f'use "./{name}.ludo"\n' for name in names) + tail
    return body(shape.lines - tail.count("\n"), lambda n: f"drift_{n - 1}(Mode{n - 1}.resting)"
                if n else "seed") + tail


def program(shape):
    """The files of a program, by name. main.ludo is the one to run."""
    files = {"main.ludo": entry(shape)}
    if shape.modules:
        lines = (shape.lines - files["main.ludo"].count("\n")) / shape.modules
        files.update({f"{module_name(i)}.ludo": module(i, lines) for i in range(shape.modules)})
    return files


def write_program(shape, directory):
    """Write the program into the directory, which is made if it is not there. Returns the entry
    file's path and how many lines there are."""
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    files = program(shape)
    for name, text in files.items():
        (directory / name).write_text(text, encoding="utf-8", newline="\n")
    return directory / "main.ludo", sum(text.count("\n") for text in files.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("directory", type=Path, help="where to write it; use an empty one")
    parser.add_argument("--shape", choices=SHAPES, help="a reference size of ch8 6.2")
    parser.add_argument("--lines", type=int)
    parser.add_argument("--modules", type=int, default=0, help="beside the entry file")
    parser.add_argument("--persists", type=int, default=1)
    args = parser.parse_args()
    if (args.shape is None) == (args.lines is None):
        parser.error("give --shape or --lines")
    if args.modules < 0 or args.persists < 1:
        parser.error("a program has 0 modules or more, and 1 `persist` or more")
    shape = SHAPES[args.shape] if args.shape else Shape(args.lines, args.modules, args.persists)
    path, lines = write_program(shape, args.directory)
    print(f"{path}: {lines} lines, {shape.modules} modules, {shape.persists} persist declarations")


if __name__ == "__main__":
    sys.exit(main())
