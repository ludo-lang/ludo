# From a save to the screen

<!-- Written by tools/measure_times.py: run `make measure-page` instead of editing. -->

How long the keeper compiler takes at the three sizes of
[chapter 8 6](spec/08-conformance.md#6-the-reload-latency-measurement), which asks every
implementation to publish these numbers. The target for a save is 1 second.

**All three sizes meet the target of 1 second.**

| Size | Lines | Modules | `persist` | Save to screen | Cold start | Whole-project check |
|---|---:|---:|---:|---:|---:|---:|
| Single file | 201 | 0 | 1 | 176 ms (116 to 231) | 164 ms (153 to 216) | 2 ms (2 to 4) |
| Small game | 5,106 | 10 | 5 | 176 ms (143 to 239) | 165 ms (156 to 188) | 20 ms (14 to 33) |
| Substantial | 50,931 | 100 | 10 | 366 ms (293 to 421) | 343 ms (327 to 369) | 160 ms (132 to 185) |

Each number is the median of 10 runs, with the fastest and the slowest.

- **Save to screen**: from just before the source file is written until the runner says that the
  first frame of the new code is on the screen. The game keeps playing meanwhile. The edit is a
  colour in the entry file; every save compiles the whole program again, whichever file it is in.
- **Cold start**: from starting `ludo --compiled` until the second frame, so that the first is on
  the screen. The files are in the system's cache already.
- **Whole-project check**: all of `ludo check`.

The programs are made by `tools/generate_program.py`, **without the C library** that chapter 8
links into the two larger sizes: `extern fn` is not supported yet.

## Where a save's time goes

| Size | Noticing the save | Reading and checking | Compiling, swapping and drawing |
|---|---:|---:|---:|
| Single file | 100 ms | 2 ms | 14 ms |
| Small game | 100 ms | 14 ms | 29 ms |
| Substantial | 100 ms | 132 ms | 61 ms |

An estimate, from the fastest runs. The runner looks at the files every 100 ms and waits until
they stop changing, which takes 100 to 200 ms, and 100 ms in the fastest save. The check is
measured by itself, and the last column is what is left.

## The machine

- Processor: Intel(R) Xeon(R) Processor @ 2.30GHz, 4 cores
- Memory: 16 GiB
- System: Ubuntu 24.04.5 LTS, x86_64
- Graphics: no GPU: the processor draws
- Load before the first run: 1.8 (0 is a quiet machine)
- Measured: 2026-12-27, at commit 84a7a19

`make measure` prints the numbers without changing this page.
