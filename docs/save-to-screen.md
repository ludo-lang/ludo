# From a save to the screen

<!-- Written by tools/measure_times.py: run `make measure-page` instead of editing. -->

How long the keeper compiler takes at the three sizes of
[chapter 8 6](spec/08-conformance.md#6-the-reload-latency-measurement), which asks every
implementation to publish these numbers. The target for a save is 1 second.

**All three sizes meet the target of 1 second, and so does mypong.**

| Size | Lines | Modules | `persist` | Save to screen | Cold start | Whole-project check |
|---|---:|---:|---:|---:|---:|---:|
| Single file | 201 | 0 | 1 | 164 ms (118 to 230) | 175 ms (157 to 394) | 2 ms (2 to 4) |
| Small game | 5,106 | 10 | 5 | 197 ms (129 to 254) | 173 ms (160 to 186) | 16 ms (15 to 24) |
| Substantial | 50,931 | 100 | 10 | 364 ms (276 to 400) | 395 ms (345 to 446) | 168 ms (144 to 242) |
| mypong | 8,933 | 77 | 4 | 252 ms (219 to 299) | 233 ms (221 to 267) | 45 ms (44 to 73) |

Each number is the median of 10 runs, with the fastest and the slowest.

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
| Single file | 100 ms | 2 ms | 16 ms |
| Small game | 100 ms | 15 ms | 13 ms |
| Substantial | 100 ms | 144 ms | 32 ms |
| mypong | 100 ms | 44 ms | 75 ms |

An estimate, from the fastest runs. The runner looks at the files every 100 ms and waits until
they stop changing, which takes 100 to 200 ms, and 100 ms in the fastest save. The check is
measured by itself, and the last column is what is left.

## The machine

- Processor: Intel(R) Xeon(R) Processor @ 2.10GHz, 4 cores
- Memory: 16 GiB
- System: Ubuntu 24.04.5 LTS, x86_64
- Graphics: no GPU: the processor draws
- Load before the first run: 0.4 (0 is a quiet machine)
- Measured: 2026-12-28, at commit 4d2368b

`make measure` prints the numbers without changing this page.
