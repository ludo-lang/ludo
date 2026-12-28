# Recorded Matches

What the Omarchy version of mypong did at every step of a Match. The port plays the same inputs
again, and `make check` compares every step (`src/driver/tests/test_recordings.c`).

- From [adamico/mypong-nekomata](https://github.com/adamico/mypong-nekomata), `tests/recordings/`,
  at commit `7f1bd1d`. Copied byte for byte: never edit one.
- Made there by `tools/record_matches.js` from `omarchy-mypong-game`, at the commit that each
  file's first line names.
- MIT, © 2026 kc00l: see `LICENSE` in this folder. The rest of ludo has its own licence.

After the first line, a comment, the second holds what the Match was recorded with. Each further
line is a step's number and what changed in it:

    1062 ball.x=-13.2 ball.vx=7.5 rally.length=1 !return kind=plain wound=0 x=-13.2 paddle=1

`in1` and `in2` are the players' inputs, cyan's and orange's. Each `!` begins an event, with its
fields. Each `>` is one of the Playground's own controls, pressed before the step. A step in which
nothing changed but by coasting has no line: unless `frozen`, the Ball in a Rally and the Paddles
go on at their speed. Step 0 is how things stand before the first step.
