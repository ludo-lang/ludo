# From a save to the screen

<!-- Written by tools/measure_times.py: run `make measure-page` instead of editing. -->

How long the keeper compiler takes at the three sizes of
[chapter 8 6](spec/08-conformance.md#6-the-reload-latency-measurement), which asks every
implementation to publish these numbers. The target for a save is 1 second.

**All three sizes meet the target of 1 second.**

| Size | Lines | Modules | `persist` | Save to screen | Cold start | Whole-project check |
|---|---:|---:|---:|---:|---:|---:|
| Single file | 201 | 0 | 1 | 176 ms (128 to 240) | 147 ms (132 to 313) | 2 ms (2 to 2) |
| Small game | 5,106 | 10 | 5 | 204 ms (127 to 255) | 153 ms (144 to 180) | 14 ms (13 to 25) |
| Substantial | 50,931 | 100 | 10 | 362 ms (269 to 412) | 334 ms (291 to 419) | 136 ms (128 to 178) |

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
| Single file | 100 ms | 2 ms | 26 ms |
| Small game | 100 ms | 13 ms | 14 ms |
| Substantial | 100 ms | 128 ms | 40 ms |

An estimate, from the fastest runs. The runner looks at the files every 100 ms and waits until
they stop changing, which takes 100 to 200 ms, and 100 ms in the fastest save. The check is
measured by itself, and the last column is what is left.

## The machine

- Processor: Intel(R) Xeon(R) Processor @ 2.30GHz, 4 cores
- Memory: 16 GiB
- System: Ubuntu 24.04.5 LTS, x86_64
- Graphics: no GPU: the processor draws
- Load before the first run: 0.5 (0 is a quiet machine)
- Measured: 2026-12-27, at commit 7560dc3

`make measure` prints the numbers without changing this page.
