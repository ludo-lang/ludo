---
name: ludo
description: Write and fix ludo code (.ludo files) against the bootstrap compiler. Use when writing ludo, or when `ludo check` reports a `bootstrap:` diagnostic or a `pending` line.
---

# Writing ludo

`docs/spec/` defines ludo; the C bootstrap in `src/` checks it. The bootstrap grows in
bands, so it checks less than the spec defines, and **the spec wins** where the two
disagree.

## The loop

1. Build once: `make all` (or `make CC=clang all` without zig). The binary is `build/ludo`.
2. Run `build/ludo check FILE`. Each diagnostic is one JSON line on stderr in chapter
   7's envelope, and the exit status is 1 if there is any.
3. Take the **first** diagnostic. Find its code, then its message, in
   [`references/errors.md`](references/errors.md) and apply that row's *Write*. Check
   again: later diagnostics are often cascades of the first.
4. Done when `ludo check` exits 0 **and** prints no `pending` line for a declaration you
   wrote. A `pending NAME` line on stdout means the bootstrap left that declaration
   unchecked; if one remains, say which declarations went unchecked.
5. To run it, build once with `make play` (Linux), then `build/play/ludo --frames 120 FILE`;
   without a display, put `xvfb-run -a` in front. A fault is one JSON line on stderr with
   its `values` and `calls`, and exit status 1. Keep `--frames`: without it, a fault pauses
   the window and the command does not end. A program that declares an `extern folder` is a
   tool: `build/play/ludo tool --frames 120 FILE FOLDER` runs it on that folder.
6. On Linux on x86-64 that compiles the program. `bootstrap:compile-unsupported` on stderr,
   with exit status 2, names a construct the compiler does not build yet, and its place. It is
   no mistake in the program: where the message says that `--interpreted` may run it, add that
   option; where it says `nor can`, write it another way, or report it.

## Shapes

Copy constructs from `docs/spec/reference/reference.ludo`; each carries a comment citing
the rule it exercises. Most first errors come from these differences from Lua and Rust:

- `end` closes every block. `if`, `for`, `while` and `match` are statements; a function's
  value is its tail expression or a `return`.
- A newline ends no statement. Write `return` before a function's value that starts with
  `{`, `(` or `-`, or it continues the line above.
- An enum with no payload on any variant compares with `==` and `!=`: `p == Phase.over`.
  One with a payload is read only by `match`.
- Mutation is marked twice: on the parameter (`r: !Rock`) and after the root at the write
  or call (`r!.radius = 1.0`, `g(r!)`).
- Absence is `?T`, handled with `?.`, `or`, `match` or a bind: `if e := x then`,
  `while e := x do`, `return unless e := x`. `a or b` gives a `T` where `b` is a `T` and a
  `?T` where `b` is a `?T`. `x == none` is an error: bind or `match`. Failure is `-> T rescue E`,
  handled with `rescue`. A fallible result is always handled, propagated or discarded
  with `_ =`.
- A literal takes its type from context, and no conversion is implicit: annotate the
  binding, or write `as`.
- Text in `$.graphics.default_font` takes half of `font_size` for each character, and a line is
  `font_size` high. It is equally sharp at any size. It fills its room best at 12, 24, 36
  and so on, where the window is a whole multiple of the canvas.
- Satisfaction is declared: `impl Rock: Ranked[Rock]`, discharged by a module-level `fn`
  with each member's name and signature.

Read [`references/patterns.md`](references/patterns.md) before you write music or timed notes,
a pitch slide over an octave or more, or anything random that should differ between visits: it
has a whole program for each.

## Fixes keep the meaning

A fix moves the code toward what it was written to do. Copy every name from the
diagnostic's subject or its declaration. When the only change that clears a diagnostic
alters what the program does (deleting the code, adding `unsafe`, widening a type to
fit), stop and report the diagnostic and what you would have to give up.

When a row's *Cause* does not fit the case, read the spec clause the row cites. A real
disagreement between that clause and the bootstrap is a **spec hole**, which is what
the bootstrap exists to find (`src/README.md`): report it with the program that shows it.

## When you change a diagnostic

Adding or rewording a diagnostic in `src/frontend/` means adding or editing its row in
`references/errors.md` and its case in `tools/error_table_cases.py`, in the same commit.
`make test` runs `tools/check-error-table.py`, which fails on a diagnostic with no row,
a row with no diagnostic, or a case whose *Write* no longer checks clean.
