# The C standard for `src/`

Settled by [#131](https://github.com/ludo-lang/ludo/issues/131), which supplies what
[ADR-0020](../adr/0020-the-bootstrap-compiler-is-written-in-c.md) committed to and left
unspecified. This file is **the remainder**: prose bans only what a flag cannot see.

The primary artifact is the warning configuration in the root `Makefile`:

```
-std=c11 -Wall -Wextra -Werror -Wswitch-enum -Wconversion -Wshadow -Wvla -Wstrict-prototypes
```

A ban list nothing checks is the failure this exists to prevent. Everything mechanisable is
mechanised — by the compiler where a flag sees it, by `tools/check-c-standard.py` where a
grep does ([ADR-0051](../adr/0051-the-spec-is-the-only-normative-surface-and-an-absorbed-adr-is-stamped.md)
§6: a convention in `docs/agents/` ships with a checker). What neither can see is reviewed
by a human, and is the short list at the end.

## Scope

Everything under `src/`, `src/platform/` included, with two carve-outs that are not
exceptions to the *rules* but to where the rules bite:

- **`src/driver/`** owns the filesystem, the terminal and the process (ADR-0020). It may
  call the `printf` family and open files; `frontend/` and `interp/` may not.
- **Test binaries** (`src/*/tests/`) and the headers they share, `src/test.h` and
  `src/test_program.h`, may hold file-scope mutable state and print. They are not
  library code.

`src/platform/` compiles under the same warning set, in targets of its own (`make
platform-check`) because it needs SDL3's headers; `mixer.c`, which needs none, is in `make
check` too. SDL's headers are included with `-isystem`: the standard is for our code, not
SDL's.

## Banned, and the compiler enforces it

Nothing to remember: these fail the build.

| Ban | Enforced by |
|---|---|
| Variable-length arrays | `-Wvla` |
| Non-exhaustive switch over a tag enum | `-Wswitch-enum -Werror` |
| Implicit narrowing or sign conversion | `-Wconversion` |
| Shadowed declarations | `-Wshadow` |
| `()` in place of `(void)` in a prototype | `-Wstrict-prototypes` |
| Anything C11 does not have | `-std=c11` |

## Banned, and a grep enforces it

`tools/check-c-standard.py`, run by `make standard` and by CI.

- **`alloca`** — an unbounded stack allocation with no failure mode.
- **`errno`** — the frontend reports through diagnostics and status codes only (#130); the
  driver reads a return value, never a global.
- **`malloc` / `calloc` / `realloc` / `free` outside the arena** — memory is a
  session-owned arena (#130). The arena implementation is the one place allowed to allocate,
  and it says so with an explicit allow-comment.
- **File-scope mutable globals** — no globals, no shared state, two sessions on two threads
  never interact (#130). A file-scope `const` or `static const` is fine.
- **`threads.h`, `<stdatomic.h>`, `_Thread_local`, `thread_local`** — ADR-0020's *no assumed
  threads*, which is a shape the web build requires.
- **`_Generic`** — type-directed dispatch a reader cannot follow, in a codebase whose whole
  argument is that an agent's mistakes should be visible.
- **`default:` in a switch over a tag enum** — this ban **is** ADR-0020's "canonical switch
  helper". A `default:` case is precisely what silences `-Wswitch-enum`, so banning it makes
  the flag fire on every missed AST node. No macro is added, because a wrapper obscures the
  control flow both agents and humans read most often. A switch over a plain `int`, a `char`
  or a bitmask is not a tag-enum switch and may have a `default:` — write it as
  `default: /* not-a-tag-enum */` so the checker can tell.

## Banned, and only a reader enforces it

The remainder, in review:

- **A tag-enum switch that lists kinds it does not decide** — a switch over a tag enum must
  name every kind, so use one only where each kind needs its own decision: the main
  dispatchers over expression and statement kinds. Code that handles a few kinds and treats
  the rest alike tests those kinds with `if`. A switch whose cases mostly fall through to one
  shared branch is this mistake (#143 wrote 1,052 such labels before converting them).
- **Varargs functions of our own** — no `<stdarg.h>` in a definition we write. Calling
  `printf` from `driver/` or a test is fine; exporting a `ludo_*` function that takes `...`
  is not, because it defeats every prototype check the flags buy.
- **Unions used for type-punning** — a union is a tagged variant. Reinterpreting bytes goes
  through `memcpy`.
- **`goto` except single-exit cleanup** — one label at the end of a function, jumped to
  forward. Never backwards, never into a block.
- **Function-like macros where an `inline` function works** — a macro that could have been a
  function loses type checking and lies in a debugger. `test.h`'s assert macro is the shape
  that earns one: it needs `__FILE__`, `__LINE__` and the stringised expression.

## The toolchain is pinned

`zig cc` is clang, and clang's warning set drifts between releases: `-Werror` on a drifting
set red-lines CI on code nobody touched. CI pins the exact `zig` version; `src/README.md`
documents the minimum for a development host.

**`clang-format` is pinned separately.** #131 assumed it shipped with the pinned toolchain;
it does not — `zig` exposes `zig cc` and `zig ar`, not `clang-format` — so the `Makefile` pins
the version and fetches it with `uvx`, the same on CI and on every host. The config is `.clang-format` at the root: LLVM base,
4-space indent, 100 columns. `make format` applies it, `make format-check` is what CI runs.

## What CI does

**What can run without a human, does.** A step stays manual only when it cannot be automated
safely, and says why. This is a design default rather than a property of a file, so it has no
checker (ADR-0051 §6).

`build.yml`, on every PR, merge-queue entry and push to `main`, `ubuntu-latest`: `make check`
(UBSan over the suite, `-fno-sanitize-recover=all`, with the token dump), `make asan` (the same
suite under the runner's own `cc`, because `zig cc` drops ASan silently), `make format-check`, `make standard`, `make cross` for the macOS and Windows compile-only checks,
`make wasm-check` (the C test programs as 32-bit WebAssembly under Node), `make web-check` (the
web build, played in headless Chromium, over an Emscripten and an SDL3 the job caches), and
`make platform-check` under Xvfb and on lavapipe, a Vulkan driver that needs no GPU, over the pinned SDL3 that `tools/build-sdl3.sh` builds and
the job caches (#150). The same job runs `make measure`, which a slow number does not fail (#254). `make play-windows` cross-compiles `ludo.exe`, and a `windows-latest` job runs `tools/check-play.py` with it. They run only when `src/`, `docs/spec/reference/`, `examples/`, `libs/`, `.agents/skills/ludo/`, the `Makefile`,
`.clang-format`, `tools/check-c-standard.py`, `tools/check-reject-corpus.py`,
`tools/build-sdl3.sh`, `tools/emscripten.sh`, `tools/package-web.py`, `tools/check-package.py`, `tools/check-web.mjs`, `tools/check-asan.sh`, `tools/check-play.py`, `tools/mypong-last-serve.ludo`, `tools/generate_program.py`, `tools/measure_times.py` and its test, `tools/run-wasm.mjs`, `.github/actions/web-tools/` or `build.yml` changed. The filter is a `changes` job, not a trigger
filter, so `build-ok` always reports and a docs-only PR is not left waiting on it.

`checks.yml`, on the same events: the docs checkers, as `docs-conventions`.

`pages.yml`, on a push to `main` that changes what the site is made of: `make site`, published to
GitHub Pages (#231). No check requires it, and no PR or merge-queue entry starts it. It and
`build.yml`'s web job get zig, Emscripten and the web's SDL3 from one local action,
`.github/actions/web-tools`.

**`main` takes PRs only, through the merge queue.** The required checks are `build-ok` and
`docs-conventions`; the queue re-runs them on the PR merged onto the latest `main`, so no one
rebases by hand. Squash is the only merge method. An agent sets `gh pr merge --auto` once the
user has said in that session that the PR is ready. The ruleset is changed by hand through `gh
api`: applying it from CI would need a stored admin token.

`nightly.yml`, on `schedule:`: Valgrind over the suite, and the long fuzz run. A failing job
opens `nightly: <job> failing` (`needs-triage`, `bug`), or comments on it if it is open; the
fixing PR closes it with `Fixes #n`.

## Fuzzing

The lexer's libFuzzer target is `src/frontend/tests/fuzz_lexer.c` (#141), and its committed
corpus is `src/frontend/tests/corpus/lexer/` — the permanent regression suite #131 asked
for. The parser's is `fuzz_parser.c` with `corpus/parser/` (#142). **Every `make check`
replays both**: `fuzz_replay` and `fuzz_parser_replay` drive the same entry points over each
corpus file and the reference program under any `CC`, sanitizers on, so a finding never
comes back. `make fuzz` is the search (`make fuzz-lexer` and `make fuzz-parser` run one
each, and the nightly matrix runs them independently), and it builds with `FUZZ_CC` (default `clang`)
rather than `CC`, because libFuzzer's runtime comes with an LLVM clang install, not with
`zig cc` — #131 read *libFuzzer ships with the toolchain already chosen*, which holds for
clang and not for the pinned `zig`. A finding worth keeping is minimised and committed to
the corpus by hand; the nightly job's own new inputs are not.

**Development is on macOS and CI decides.** `make check` reproduces the everyday signal
locally; Valgrind is CI-only, because it is effectively dead on Apple Silicon and is a
backstop for ASan here rather than a primary.
