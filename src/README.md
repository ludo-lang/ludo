# The toolchain, in C

The frontend and interpreter that prove the specification, the keeper compiler that grows on
the same frontend, and the runner that plays a program with either.
Established by [ADR-0020](../docs/adr/0020-the-bootstrap-compiler-is-written-in-c.md)
and scoped by [#49](https://github.com/ludo-lang/ludo/issues/49); it lives here
rather than in a repository of its own per
[ADR-0046](../docs/adr/0046-the-repository-becomes-a-public-monorepo-in-the-ludo-lang-org.md)
§7, which puts the bootstrap in `src/` and reserves `core/` for the standard
library when it exists.

**What there is**:

- a **lexer** (#141), a **parser with a session-owned AST** (#142), and a **checker and
  evaluator** grown region by region over `reference.ludo` (#143), over **every module the
  program's `use` lines reach** (#146). [`frontend/AST.md`](frontend/AST.md) describes the tree
  and recovery contract; `ludo ast FILE` dumps it and `ludo check FILE` checks the program FILE
  enters, both emitting ch7 JSON diagnostics;
- the **runner**: `ludo FILE.ludo` plays a program in a window (#175, below), on Linux and
  Windows and in a browser tab;
- the **keeper compiler**, which that command uses on Linux on x86-64: the program plays as machine
  code, and each save goes into the running game (below). Everywhere else the program is
  interpreted, and `ludo --interpreted FILE.ludo` does that on Linux too.

`make coverage` runs a program headless and lists what never executed (#139).

## What this is for

It began as a prototype, whose output is **holes in the specification** (#49).
[ADR-0044](../docs/adr/0044-the-map-ends-at-an-artifact-and-the-corpus-is-consolidated-into-a-spec.md)
§5 makes it the fastest hole-finder available and gates it on the grammar
chapter, which is done: [`docs/spec/grammar.ebnf`](../docs/spec/grammar.ebnf)
is the normative syntax authority, and this frontend's tests consume that file
directly — one working tree, one path, no vendoring (ADR-0046 §3). Since
[ADR-0071](../docs/adr/0071-the-keeper-compiler-generates-its-own-code-from-a-simple-instruction-list.md)
nothing of it is thrown away: the keeper compiler shares the frontend, which grows in place, and
the interpreter stays.

The prototype's completion test is a specification test, not a software test: **every
construct the spec mandates has been parsed, typechecked and executed at least
once, and the ambiguities that surfaced are resolved in the spec** (#49).

## The seam

ADR-0020: *"The compiler frontend is a library, not a binary's internals.
Parser, typechecker and diagnostics are embeddable, with no ambient I/O,
error-tolerant parsing and stable source spans; the CLI is one consumer among
several. This is what makes the playground, an LSP and a formatter buildable at
all, and retrofitting it is a frontend rewrite."*

That is why the split exists **from the first commit** rather than when a
second consumer appears.

| | |
|---|---|
| `frontend/` | Lexer, parser, typechecker, diagnostics. A library. **No ambient I/O** — no reading files, no writing to stdout, no assumed threads. Sources arrive as buffers the caller owns; diagnostics leave as values the caller renders. Parsing is error-tolerant and spans stay stable. |
| `interp/` | The tree-walking interpreter. A library, on the **same no-ambient-I/O rule** as `frontend/`; it never links SDL3. It reaches the five facades through a **host interface the caller injects**, and it declares that interface itself. |
| `compiler/` | The keeper compiler's back end ([ADR-0071](../docs/adr/0071-the-keeper-compiler-generates-its-own-code-from-a-simple-instruction-list.md)): from a checked program to an instruction list, to x86-64 machine code, and its run. A library on the same no-ambient-I/O rule, over the same host interface; the memory that holds code is the one thing it asks of the system. |
| `platform/` | The SDL3 host — the platform layer ([ADR-0057](../docs/adr/0057-the-delegated-platform-layer-is-sdl3.md)). Implements `interp/`'s header; nothing depends on it but the wiring. `native.c` or `web.c` is what differs by target, and so is `folder_posix.c` or `folder_windows.c`, which finds where a path in a tool's folder leads and replaces, deletes or renames a file. The build takes one of each, and the web has no folders. |
| `driver/` | The CLI. Owns the filesystem, the terminal and the process; one consumer of `frontend/` among several, and the thing that wires the three together. `main.c` is its entry, and `web.c` is the entry of the web build. |
| `web/` | The page a web game plays in, and the JavaScript that is linked into the web runner ([ADR-0069](../docs/adr/0069-the-web-build-is-a-second-compiler-and-one-shared-web-runner.md)). No C. |

ADR-0020 gives the no-ambient-I/O rule two independent reasons, and neither is
the other. The library shape is what makes the playground, an LSP and a
formatter buildable at all — those are native consumers, and they need the seam
whatever happens to the browser. Separately, *"the browser is a shaping
constraint on the toolchain, exactly as
[ADR-0001](../docs/adr/0001-own-the-platform-layer.md) makes it one on the
platform-layer API: no ambient I/O and no assumed threads in the compiler, with
the `wasm32` target itself deferred."* That target is no longer deferred
([ADR-0069](../docs/adr/0069-the-web-build-is-a-second-compiler-and-one-shared-web-runner.md)), and
the shape is what let it be built without a change to either library.

One reading is authored here rather than quoted: ADR-0020's *"one consumer among
several"* is what forbids a privileged path from `driver/` into `frontend/`, on
the grounds that a seam only one caller can cross is not a seam. ADR-0020 does
not say this in as many words.

## Out of scope here

Recorded so they are not mistaken for omissions. #49 kept code generation, the platform layer and
the runner out of the prototype. All three are here since: `compiler/` (ADR-0071), `platform/`
([#129](https://github.com/ludo-lang/ludo/issues/129)) and `driver/run.c`
([#175](https://github.com/ludo-lang/ludo/issues/175)). What is still out: optimised code
(ADR-0071 §1), and the standard library as ludo files, which is `core/`'s.

## This directory holds the toolchain, and there is no second repository

Settled by [#95](https://github.com/ludo-lang/ludo/issues/95), which confirmed
ADR-0046 §3's *holds everything* against the four own-repo promises that predate
it. **The keeper compiler is built here**, not in a repo of its own — ADR-0020
keeps one host language so this `frontend/` carries forward, and it reads
`docs/spec/grammar.ebnf` by relative path, both of which break at a repository
boundary. The platform layer is SDL3, a dependency rather than a repository
(ADR-0056, ADR-0057). See `docs/project-structure.md`.

## The interpreter is a sibling, and the platform layer is injected

Settled by [#96](https://github.com/ludo-lang/ludo/issues/96), amending
[ADR-0046](../docs/adr/0046-the-repository-becomes-a-public-monorepo-in-the-ludo-lang-org.md)
§7. The interpreter fitted neither `frontend/` nor `driver/`, and the map's
destination — a **played** reference program — turned that from a tidiness
question into a load-bearing one: `reference.ludo` reaches all five facades, so
the interpreter that reaches the destination does I/O.

It is a **library beside `frontend/`, not inside it**, and it keeps the
no-ambient-I/O rule by taking the platform layer as a **parameter**: the caller
injects a host interface, `interp/` declares that interface, and `platform/`
implements it. ADR-0020's rule reads as *no I/O the caller did not supply*
rather than *no I/O*. One evaluator therefore serves two consumers — the
hole-finder passes an empty host and needs no window, the runner passes the
SDL3 host.

Deferring the facade calls as an **effect list** was the other candidate and
loses on the reference program's own call sites: five drawing calls on the draw
target return nothing, but ten or more must answer mid-expression with a value
the program branches on (`measure_text`, `button_pressed`, the voice handle,
`cursor`, `render_scale`, `$.time.now`, `save1.write`). Deferring those needs a
suspend-and-resume evaluator — too large a machine for a prototype, and
injection answers them with an ordinary call.

## The interpreter stays beside the keeper compiler

Settled by [ADR-0071](../docs/adr/0071-the-keeper-compiler-generates-its-own-code-from-a-simple-instruction-list.md).
It is what compiled programs are compared with in tests, and it runs the web build until ludo compiles
to WebAssembly. It also runs `ludo FILE.ludo` where the keeper compiler has no generator yet, and
everywhere with `--interpreted`.

**The comparison** (`driver/tests/compare.h`, [#240](https://github.com/ludo-lang/ludo/issues/240))
plays a whole program twice over the stub host with the same input, and names the first thing the two
runs did differently: a call to the host, a printed line or the fault report, floats to the bit.
`test_compare` shows that it looks at every value of every call, and `test_compiled` plays programs
interpreted and compiled, the reference program among them, with every function it has. `make check` and `make asan` run both; where there is no generator for the
machine, `test_compiled` says that it skips.

`test_recordings` plays mypong's recorded Matches ([#271](https://github.com/ludo-lang/ludo/issues/271)):
`examples/mypong/replay.ludo` runs the game's rules on both engines and compares every step with what
the original game did, so a change in ludo that alters a rule is caught. `build/test_recordings
plain_returns` plays one. Without a generator it plays them interpreted only.
It also runs `unrecorded.ludo`, the rules that no recording shows, `heard.ludo`, what each event
sounds like and says, and `heard_music.ludo`, what the Music plays and when.

`test_patterns` plays the programs in the ludo skill's `references/patterns.md`
([#308](https://github.com/ludo-lang/ludo/issues/308)), taken from the page itself, on both engines.
A program added there needs a row in its table, which says what it must be seen to do.

## `ludo FILE.ludo` compiles on Linux

Built by [#241](https://github.com/ludo-lang/ludo/issues/241), on Linux on x86-64 only so far, and
what the plain command does there since [#255](https://github.com/ludo-lang/ludo/issues/255)
([ADR-0073](../docs/adr/0073-ludo-file-compiles-wherever-the-keeper-compiler-runs.md)). It compiles
the program in memory and plays it. Try it with
`make play && build/play/ludo examples/rectangle/rectangle.ludo`.

| | Linux on x86-64 | Windows, and other machines |
|---|---|---|
| `ludo FILE.ludo` | compiles | interprets |
| `ludo --interpreted FILE.ludo` | interprets | interprets |
| `ludo --compiled FILE.ludo` | compiles | is refused, with status 2 |

Both options at once are a usage error. The web build has no options, and interprets.

**A tool is started with `ludo tool TOOL.ludo FOLDER`**, with the same options after `tool` (ch5 §1.8,
[ADR-0099](../docs/adr/0099-a-tool-declares-the-one-folder-it-works-in.md)). It is a program that
declares an `extern folder`, and it lists, reads, writes, deletes and renames the files in that folder through `$.storage`.
The two commands each refuse the other's programs with status 2, and say what to type.

- **What it cannot do yet is refused before the window opens**, with the construct and its place, as
  the diagnostic `bootstrap:compile-unsupported`. Only what the program can reach counts. It never
  falls back to the interpreter: the message says whether `--interpreted` may run the program, or
  cannot either.
- **`compiler/lower*.c` turns the program into the instruction list** (`compiler/ir.h`), where values
  have simple types, each generic is written out for the types it is used with, and checks and jumps
  are instructions. `ludo list FILE` prints it.
- **`compiler/x64*.c` turns the list into machine code.** `ludo code FILE` prints the bytes under each
  instruction, and `tools/disassemble.py build/ludo FILE` what they are. The code holds no addresses,
  and its memory is writable first and executable after, never both.
- **`compiler/support*.c` is the support code**: C functions for what is no instruction, the host's
  calls included. Every call under `$.` that the interpreter makes is there
  ([#248](https://github.com/ludo-lang/ludo/issues/248)). A declared font or shader is not: neither has
  a loader yet.
- **A fault reports what the interpreter's does**
  ([#242](https://github.com/ludo-lang/ludo/issues/242)): both fill the same record, and
  `interp/fault.c` writes the report. A check that holds costs a compare and a jump. One that fails
  jumps to code at the function's end, which hands over the values. The chain of calls is then read
  off the stack, by a table of the addresses that calls return to.
- **Calls without an end are a fault** ([#259](https://github.com/ludo-lang/ludo/issues/259), ch5
  §6.1.9). Each function compares its frame with the lowest address the run may use, and the
  interpreter does the same before a call (`interp/stack.h`). That is 4 MiB down, or half of what
  the system gives if that is less. A browser's stack cannot be measured, so there the interpreter counts
  how deeply its own calls are nested. The two engines stop at different depths.

## Not yet decided

- The **host interface's surface** — which entry points the header `interp/` declares
  actually has, and at what granularity. #96 fixed its owner and designed nothing;
  [#133](https://github.com/ludo-lang/ludo/issues/133).

## The headless host is a stub with a table, not an empty one

Settled by [#134](https://github.com/ludo-lang/ludo/issues/134), implemented in
`interp/stub_host.c`, and **argued in full in `interp/include/ludo_interp.h`** — the
header is the single surface for it, and this section points rather than restates.

The shape, and only the shape: `reference.ludo` has **three** host-answer branch
points, not the ten the ticket feared, so the answers are **a table of constants and
the headless run varies the table** — three committed tables whose **union is the
coverage**, never any single run. The stub is **not stateful beyond what a clause
forces**, and its **creation-time configuration is not part of the varying table**.

`ludo_quantise_render_scale` lives in `interp/`, not in a host: ch6 §7.11's sixteenth
grid and §7.12's silent clamp are owed by **every** host, and a clause each
implementation re-derives is one each implementation gets subtly wrong. ch8 P15's
vector is a test.

## What never ran is a report, not a gate

Settled by #134, built by [#139](https://github.com/ludo-lang/ludo/issues/139).
`ludo coverage FILE EXEMPT` (`make coverage`) runs the program against each stub
table for 121 frames, two seconds of play, unions the evaluator's execution bits, and prints each
**maximal unreached region** — one line for an uncalled function, not one per node in
it — with its position and node count. It exits 0 whatever it finds: there is **no
threshold, no percentage and no CI gate**, because the destination is *played*.

What an AST node is and a spec construct is not — a type expression, an `impl` with no
body — is written down in [`interp/coverage.exempt`](interp/coverage.exempt), one kind
per line with its reason. A kind missing from it is counted, so a new AST kind shows
up in the report until someone says why it should not. `test_interp` reads the same
file, so the band tests and the report cannot disagree about what counts.

The frame runs since [#148](https://github.com/ludo-lang/ludo/issues/148), which is why
there are 121 of them: the program spawns and saves on whole seconds. What stays listed is
true. The program calls none of its band 1 to 3 functions from the frame, and six
`rescue return` tails follow an allocating call, which no stub table makes fail. The
tests do: `failing_allocation` in the host's constants names the one call that finds no
memory, and with it `test_interp` runs every node of the frame, and the fault of a
`persist` that cannot be allocated (ch5 §4.6.1).

## The frontend's API is a session, and the AST crosses as concrete structs

Settled by [#130](https://github.com/ludo-lang/ludo/issues/130). The seam above says
where the boundary is; this says what crosses it.

`frontend/` is entered through a **session**: the caller creates one, adds source
buffers, supplies the module mapping over them, and checks an entry file. Per-file parse and the lexer are exposed
underneath, because a formatter is a per-file consumer — but a program is not a pile of
files, and ch8 P6's incremental re-check needs something that can hold one. The session
is **immutable in the prototype**, with `replace_source` reserved by shape rather than
implemented: per-file arenas, and no cross-file pointers except through the name table.
Memory is a **session-owned arena** holding nodes and spans; source text is never copied
into it, because the caller owns the buffers.

The **AST is public `struct`s and `interp/` includes them directly**, along with the
type table and nothing else. This is deliberately right for the prototype and wrong for
the keeper — opaque node ids behind accessors is what survives a representation change —
so node access goes through a small accessor header, and the hedge is recorded here
rather than rediscovered. **Types are a side table keyed by node index**, so the parse
tree stays the single thing a formatter, an oracle and the interpreter all read, and a
formatter never links the typechecker. A **failed parse returns explicit error nodes**:
invisible recovery would hand `interp/` a tree it believes is well-formed, and P6 needs
a recovered tree to answer from. **Trivia rides the token stream, never the AST.**

A ch7 §6.1 location's `file` is a **session-minted id**, with the caller's name stored
alongside for rendering — the library never holds, or interprets, a path. Diagnostics
leave as ch7 values; one unit renders a message to a **caller-supplied buffer** as JSON,
which is not ambient I/O and is where ch7 §8.1's obligation lands. The newline, the
stream and the human form are `driver/`'s (ch7 §11.1, §1.2). **Diagnostics are the only
channel for errors in the program under compilation**; status codes cover allocation
failure and misuse, and nothing else. Misuse is a mapping that is not one: ch4 §7.4's
duplicate root name, §2.2.2's second `library` line, or an index out of range.

**`driver/` builds the module mapping.** ch4 §7.1 makes it a required input complete
before compilation begins, §7.2 forbids the compiler to search, and §8.1 puts the
`libs/` scan on the runner. This is what makes *no ambient I/O* concrete rather than
aspirational: the library has nothing it could open.

The **oracle** (ch4 §7.9, ch8 P6) is in scope here only as a constraint on the session's
shape — stable spans, a tree surviving errors, a queryable name table. Its query surface
is not designed, because no second consumer exists yet to shape it.

**No globals, no thread-local state, no internal synchronization, and two sessions on
two threads never interact** — ADR-0020's *no assumed threads* made checkable, and the
shape the web build needs. The public surface is one umbrella
header per library, beside `ludo_arena.h`, which the frontend, the interpreter and the
driver all allocate from, a `ludo_` prefix on everything exported, no varargs and no `errno`.
The C11 subset, the coding standard and the sanitizer CI are
[#131](https://github.com/ludo-lang/ludo/issues/131)'s, not this.

## The subset is a ban list, and the compiler enforces it

Settled by [#131](https://github.com/ludo-lang/ludo/issues/131), which supplies the three
things [ADR-0020](../docs/adr/0020-the-bootstrap-compiler-is-written-in-c.md) committed to
and left unspecified. No ADR: nothing is reversed.

**The build is a plain POSIX `Makefile` with `CC ?= zig cc`.** `build.zig` would drag back
the pre-1.0 Zig churn ADR-0020 declined to pay, and CMake reintroduces an install; the `?=`
is what keeps `zig cc` the *swappable build-time dependency* ADR-0020 calls it. The `zig`
version is **pinned** — `zig cc` is clang, clang's warnings drift between releases, and
`-Werror` on a drifting set stops CI on code nobody touched.

**The subset is a ban list, because a whitelist is unenforceable prose.** The warning
configuration is the primary artifact — `-std=c11 -Wall -Wextra -Werror -Wswitch-enum
-Wconversion -Wshadow -Wvla -Wstrict-prototypes` — and the written bans cover only what a
flag cannot see: VLAs, `alloca`, varargs, `errno`, file-scope mutable globals, TLS,
`threads.h`, atomics, `_Generic`, `malloc` outside the arena, unions for type-punning,
`goto` except single-exit cleanup, and function-like macros where an `inline` works.
**`default:` is banned in a switch over a tag enum, and that ban is ADR-0020's "canonical
switch helper"**: a `default:` case is precisely what silences `-Wswitch-enum`, so the ban
does the work and no macro is added. Formatting is `clang-format`, from the same pinned
toolchain.

**CI is Linux, but for one job that runs `ludo.exe`, and path-filtered to `src/**`**: ASan+UBSan over the whole suite per
push (ASan in a job of its own, `make asan`, because `zig cc` drops it silently), Valgrind and a long fuzz run nightly. **MSan is not adopted** — with a session-owned
arena and no `malloc` ([#130](https://github.com/ludo-lang/ludo/issues/130)) it finds
little ASan does not — **TSan never**, since it contradicts the no-assumed-threads rule
rather than checking it, and **AFL++ is deferred** because libFuzzer ships with the
toolchain already chosen. macOS and Windows are **compile-only cross checks**; without them
ADR-0020's single-binary cross-compilation claim is untested. Development is on macOS and
**CI decides** — `make check` reproduces the everyday signal locally, and Valgrind is
CI-only because it is dead on Apple Silicon.

***From the first commit* means not retrofitted.** The libFuzzer target lands with the
lexer, and its **corpus is committed as the permanent regression suite** — a CI cache is
evictable, and the value of fuzzing a parser is that findings never come back. Tests are
hand-rolled: one assert header, one binary per library, `make test`'s exit code is the
verdict.

The files themselves — [`docs/agents/c-standard.md`](../docs/agents/c-standard.md) and its
checker `tools/check-c-standard.py`
([ADR-0051](../docs/adr/0051-the-spec-is-the-only-normative-surface-and-an-absorbed-adr-is-stamped.md) §6),
the root `Makefile`, `.clang-format`, `build.yml` and `nightly.yml` — landed under
[#135](https://github.com/ludo-lang/ludo/issues/135), which is where the map began carrying
execution. They are the **first code this map produced**, and they landed **before** the code
they check: a coding standard adopted after the code exists is a migration, not a standard.
`src/platform/` waited on *which OS first* and on how CI acquires SDL3; #150 settled both, below.

## The lexer is a pull iterator, and its proof is a committed dump

Settled by [#141](https://github.com/ludo-lang/ludo/issues/141), in
`frontend/lexer.c` and argued in `frontend/include/ludo_frontend.h`.

The lexer **allocates nothing**: it walks a caller-owned buffer and hands back one
token at a time, so the arena #130 promised is the parser's to design, against a
consumer that actually stores tokens. It is **total** — every byte lands in exactly
one token, the tokens tile the buffer, and a problem in the source is a token
carrying an error rather than a stop. **Trivia are tokens**: whitespace and
comments ride the stream as #130 requires, and the parser skips them.

The proof that it read the reference program is
`frontend/tests/reference.tokens`, **committed and diffed by `make check`**. It
holds no positions, so an edit to `reference.ludo` diffs as exactly the tokens it
changed; `make tokens` regenerates it, and an edit to the reference program
without one turns CI red. Spans are proved elsewhere: the fuzz target checks that
the tokens tile every input, and that a token's bytes lexed alone are that token
again.

Two spec holes surfaced and were repaired in the spec text: `grammar.ebnf`'s
`Keyword` and `TypeKeyword` had lost `impl` and `interface`, which ch1 §2.3–§2.4
already listed, and nothing forbade a numeric literal running into a letter (ch1
§3.1.1).

## The checker and the evaluator grow by band

Settled by [#129](https://github.com/ludo-lang/ludo/issues/129)'s slicing and
begun by [#143](https://github.com/ludo-lang/ludo/issues/143), band 1:
`reference.ludo` from `MAX_ROCKS` to `count_where`, chapter 1's surface.

**Declaration collection is whole-file; checking is band-local.**
The checker is `frontend/check.c` and a `check_*.c` for each subject; `checker.h` says
which, and what they share. It collects every top-level name before it checks any body,
then resolves types, then signatures and constants, then bodies — so a body may
name a declaration written below it (ch4 §7.3's flat mapping), and band 2 does
not rewrite the name table. A construct no band has checked yet is
**PENDING**: its type satisfies every check silently and its declaration is
marked PENDING rather than CHECKED. PENDING is never an error, so a later band's
code produces no false diagnostic, and every diagnostic is about a construct
the checker claims to understand. `ludo check` lists the PENDING declarations.

**What the checker learns is a side table, never the tree.** Types are interned
in one table per program with the primitives at fixed ids; one `ludo_node_fact`
per node holds the node's type, what it refers to (a declaration, a local, a
field, a variant) and, for a call to a generic, its **instantiation**. The
**instantiation cache** is keyed by (declaration, type arguments) — `first[T]`
is band 1's one generic — and a call needs only the signature to check
(ch2 §5.3). Monomorphising off the cache is codegen's; the evaluator reads only
an instance's type arguments, which a call to a generic carries into its frame
(band 2).

**The evaluator runs only CHECKED declarations.** `interp/eval.c` walks the
tree reading the facts, refuses a PENDING declaration at the call rather than
guessing at it, and records an **execution bit per node**, unconditionally
(#134). Aggregates are copied out of a place on every read, so a value never
aliases a place, and a `!` parameter receives a reference to its caller's
place. Integer overflow and division by zero fault (ch2 §8.3); `f32`
arithmetic is done at `f32` (ch2 §2.5).

**Band 1 is run by a harness, not by the program.** None of its functions is
called after line 202 — the frame body never calls `overlaps`, `advance` or
`count_where` — so `interp/tests/test_interp.c` calls each one under all three
of #134's stub tables and requires every executable band-1 node to be reached
in the union. [#139](https://github.com/ludo-lang/ludo/issues/139)'s report,
which runs the program itself, lists them as unreached, and that is a true
statement about the reference program.

Three spec holes were found and repaired in the text: an unannotated
`const` had no type (ch1 §5.6.1), nothing said a function may not fall off its
end (ch1 §6.7.2), and §12.2's `!` made every reassigned local unwritable
(ch2 §12.2.1).

**Band 2** ([#144](https://github.com/ludo-lang/ludo/issues/144)), lines
208–279, adds interfaces, bounded generics and the failure line.

- **An `impl` is checked in its own pass**, after signatures and before
  bodies. It is discharged by name and signature, and recorded as a
  `ludo_impl` in the checked file: the interface, its written arguments, and
  the discharging fn per member.
- **A constraint member called in a generic body is a fact pointing at its
  constraint**, never at a function. The evaluator resolves it against the
  frame's type arguments, which is static dispatch kept as data (ch2 §6.3).
  `ludo_interp_call_instance` is how a caller outside the program supplies
  those arguments, and it checks the constraints the way a call site would.
- **A fallible value is a two-variant aggregate**: success is variant 0,
  failure is variant 1. Injection on return is by static type (ch2 §10.6.1).
  `rescue return` re-tags the same error value into the caller's result.

Nothing in the program calls band 2's functions either, so the same harness
runs them.

Three more holes were repaired:

- §10.6 gave the program zero error-set candidates (ch2 §10.6.0a).
- Nothing said which name wins when a constraint member collides with its own
  discharging function (ch2 §5.5.1).
- Nothing said what a `rescue` handler yields (ch2 §10.8: it diverges).

**Band 3** ([#145](https://github.com/ludo-lang/ludo/issues/145)), lines
281–467, adds fixed arrays, `List` and `Handle`, literals, views, casts, ranges
and multiple returns.

- **Constants are checked before types**, because an array length folds from
  them. The order is `distinct` types, constants, types, signatures, impls,
  bodies. A constant may be built from a type whose lengths read other constants
  (ch4 §12.2.2), so `demand` settles a constant or a type when it is first read.
  A constant that reaches more than 128 deep through later ones is `pending`.
  A length uses the constant folder, not a second one, and the folder
  now covers floats and casts, over the functions the evaluator calls.
- **A dead view is found by reading the body once, in textual order.** Each
  local that holds a view keeps the set of locals it derives from; a mark, a
  move or a rebinding of one of those kills it. The body leaves a list of
  events (use, take, block open, block close), and a loop's end reads its part
  of that list a second time for the next turn (ch3 §7.2.1). There is no alias,
  range, region or lifetime reasoning, and ch3 §7.8 says none is to be added.
- **A moved container is the same check**: a dead local with another message.
- **A returned group is a type inside the compiler only.** `check_expr` rejects
  it, and the destructuring binding and the `return` call `check_grouped`
  instead, so no other position can accept one by accident.
- **The evaluator reads places without copying them.** `locate` yields the cell
  an expression names, so `rocks[i].radius` copies one number and a view shares
  its container's items. A local's value has its own cell, so a `!` argument
  stays valid while the caller's frame grows.
- **A fault names its node**: the innermost expression that faulted, or an
  assert's condition, with the message's literal beside it (ch5 §6.5.1).
  `interp/fault.c` makes the report of it (#175).
- **`List` has the two removals this region calls**, `swap_remove` and
  `truncate`. Band 6 added `push`, `reserve`, `List.from` and the writable loop;
  the pairwise loop stays pending.

The harness runs band 3 too: nothing before the frame body calls it.

Eleven holes were repaired, listed in
[`coverage/03-memory.md`](../docs/spec/coverage/03-memory.md) §5.2, where the
ones left open are named as well. The widest is ch3 §7.2.1: the rule for a dead
view said *later in the body*, which decides nothing about a loop's next turn.

**Band 4** ([#146](https://github.com/ludo-lang/ludo/issues/146)) adds `use` in both
its forms, so the reference program is an entry file, `hud.ludo` and the two files of
`vec_utils`.

- **`driver/load.c` finds the files, and `frontend/modules.c` decides what they mean.**
  The loader scans `libs/` beside the entry file (ch4 §8.1), follows each path
  reference, parses everything, and calls `ludo_session_supply` once, before anything
  is checked. The mapping it hands over holds no path: directories are indices, a path
  reference is the `use` node that wrote it, and each file comes with the name a `use`
  would bind, which only diagnostics quote. The frontend reads
  each claim from the `library` line itself, and refuses a mapping with two claims on
  one name (ch4 §7.4). `check` and `coverage` load the same way.
- **A file that is not there is left out of the mapping**, and the frontend reports it
  at the `use`. The loader reports only what it cannot read.
- **A program's nodes are one table.** Node *n* of a module is node `base + n` of the
  program, and the entry file's base is 0, so one id names a declaration in any module
  and every side table, the execution bits included, stays an array. Execution bits per
  module are the run that starts at its base, and `ludo coverage` reports by file.
- **Only what a `use` reaches is checked.** A broken library that nothing uses is not
  reported.
- **A name is looked up in the module it is written in.** `mod.name` is a fact on the
  access that points at the declaration, exactly as a bare name's is; the name before
  the dot points at the module. The evaluator reads the first and never searches.
- **A `use` that fails is reported once.** The name it would have bound stays bound, to
  nothing, and what is written through it is not reported again.
- **A diagnostic can have a second place** (ch7 §6.3): the other claim on a name, and
  where a dead view or a moved value died, and where a line that continues the one above
  it starts (`check-joined-lines`, #195). Each location carries the file's name beside
  its session id.

`hud.ludo` and `vec-utils` need no facade, so the harness runs both files whole, and no
region of either is unreached.

Three holes were repaired: nothing said how the key `vec-utils` reaches the claim
`vec_utils` (ch4 §7.2.1), what two `use` lines binding one name mean (§4.4.1), or
whether two modules may use each other (§4.5: they may).

**Band 5** ([#147](https://github.com/ludo-lang/ludo/issues/147)) adds the entry file's
top level, `persist`, the `extern` items and the first two calls under `$.` that reach the
runner.

- **Top level is one body.** `check_top_level` reads the entry file's statements and
  `persist` declarations in source order, after every function, with the machinery a
  function body uses. A `persist` is bound like a local, so views, moves and scope follow
  the rules that already exist; its references point at the declaration, whose value lives
  in the interpreter's `globals` and so outlives any frame.
- **`ludo_interp_create` starts the program** in ch5 §2.4's order: the constants fold, every
  module's `extern` items resolve, then top level runs with each `persist` initialiser at its
  own place in it. A fault leaves the interpreter readable and the program stopped.
- **`ludo_interp_global` lends a `persist` as a place.** That is how a test passes one to a
  function between two frames and sees it survive, with no frame body to run.
- **A call under `$.` is a row.** `ludo_facade_calls` in `facades.c` holds each call's path
  and signature and whether only a frame may make it, and `ludo_facade_types` each closed enum's
  variants. The callee's fact carries a `ludo_facade_call`, and `eval_facade` has one case per
  value. The host gained one entry point, `print`; `set_canvas` has none, because the driver
  reads the style with `ludo_program_style` before the program runs.
- **An asset is bound by its declaration**, because two modules may each declare a `rock`.
  A binding with no `decl` names an item of the entry file. The loader reports the
  directory each asset's path leads to, so a path across a library boundary is refused; it
  does not look for the asset, and what one is on disk is undecided.

Seven holes were repaired: what `return` means at top level (ch5 §2.2.1), that a `persist` is
written only with a mark (§4.1.4), who may name one (§4.2.5), that the canvas style is written
in the call (§9.3.1), that a container never moves out of a `persist` (ch3 §3.1.1), that a
storage slot is the entry file's (ch6 §8.2.1), and what `$.print` takes (ch6 §12.6).

**Band 6** ([#148](https://github.com/ludo-lang/ludo/issues/148)) adds the frame body, so
`ludo check` lists no pending declaration in the reference program and
`ludo_interp_frame` runs it against the host.

- **The frame is checked as a body that runs again** (ch5 §2.6.1), with the machinery loops
  already had: a view that dies at the end of one turn is dead at the top of the next. A
  top-level binding is a constant in it.
- **The five facades are rows, as band 5's two calls were.** `facades.c` has a table each for
  their types, descriptor fields, constant values and calls; `eval_facade` turns a call into
  one host entry point, with every default filled in. The evaluator decides nothing a host
  should: colours, angles and units cross as the program wrote them.
- **What the clauses make a fault, the evaluator faults on, before the host is asked**: an
  infinite voice amplitude, pan or frequency (ch6 §5.7.8).
- **UFCS looks in one module**, the one that declares the receiver's type (ch2 §13.1). The
  receiver is argument zero, marks included, so a method call is checked and run as a call.
- **`format` writes text the prototype can promise** (ch2 §17.5.1). `interp/text.c` owns it:
  the shortest float digits that read back, whole scalars or none, U+FFFD for a bad byte.
- **A container made from `Scratch` is derived from it as a view is** (ch3 §9.7.1), so its
  escape is caught by the rules for views, and two of them cannot be alive together. The
  second half is a cost, stated there.
- **A turn's memory ends with the turn** ([#174](https://github.com/ludo-lang/ludo/issues/174)).
  Everything a frame allocates, `scratch` included, comes from one arena given back at the
  frame's end, a faulted frame's too. First each `persist` the turn marked is copied out whole
  into an arena of its own, so a turn costs a copy of what it marked, not of all the state. The
  mark is enough to go by because nothing writes a `persist` without one (ch5 §4.1.4). What
  top level made is never moved or freed: a top-level view may read it (ch5 §2.6.1). What a
  caller builds between frames also lives as long as the interpreter.
- **`make check` overwrites what a turn gave back** (`LUDO_ARENA_POISON`), holds it for one more
  turn, and aborts if anything wrote there. A stale read is then a wrong value under any
  `CC`. `ludo_interp_memory` is what the tests watch to see a long run stop growing.

The harness records every call the program makes on the host, as text, and compares whole
frames under each table; it checks the `persist` state at each of 121 frames. The
three host answers that branch the program are each seen both ways: whether a button is
pressed, whether the render scale is above one half, and whether the save fitted. So are the
three that arrive in the middle of an expression: `measure_text`, `$.audio.cursor()` and the
handle `play` returns.

Sixteen holes were repaired, listed in the chapters' ledgers under
[`coverage/`](../docs/spec/coverage/). The widest are the base types of `Seconds`,
`Radians` and `SampleFrames` (ch6 §3.7.1), what a hole in `format` writes (ch2 §17.5.1) and
what may hold a `Scratch` list (ch3 §9.7.1). The reference program changed twice: `buf` and
`edge` carry the `!` their writes need, and `elapsed` is a `$.Seconds`.

Still pending, because the program has none: comparing text, voices or colours, `match` on a
facade's enum, the pairwise loop, a descriptor literal in an `#explicit` module, and the
facade calls the program does not make. All ten drawing calls are built, though it makes five.

**The play loop** ([#182](https://github.com/ludo-lang/ludo/issues/182)) makes the program
one a person can play, and adds `$.audio.stop`. The stub tables hold a constant input, so
`ludo coverage` never sees the ship hit; the harness adds two scripted runs. One moves the
ship, shoots a rock, hears its tone stop and is hit. The other steers round the canvas for
3,000 frames and checks that no voice is ever lost.

**The review of the six bands** ([#129](https://github.com/ludo-lang/ludo/issues/129))
closed what probing found the checker accepting:

- **What a value wraps, it moves** (ch3 §3.1.2): `ludo_check_consume` in
  `check_views.c` looks through
  `some(…)`, `or`, `rescue` and groups, and the values of a `return` move in order.
- **A call is judged whole** (ch3 §7.3.1). Moves, loans and kills are events in the list
  that already replayed a loop, so a view is checked against what the later arguments do,
  and a loop's next turn against a view the last one took.
- **A generic is judged by its signature** (ch3 §6.3.3), and a view does not leave through a
  `!` parameter (§7.1.3).
- **A type parameter never stands for a container** (ch3 §3.3.1, ADR-0060), so a generic body
  that copies a `T` cannot give one list two owners.
- **A function type carries its parameters' marks** (ch2 §7.1.1, ADR-0059), so a call through a
  value and an `impl` are held to them as a direct call is.

## The programs the compiler must refuse are a corpus

[#149](https://github.com/ludo-lang/ludo/issues/149). The reference program proves what the
compiler accepts; `frontend/tests/reject/` proves what it refuses. Each file, or
directory for a program of several, is one ill-formed program with its expected code, position and entity in its header, taken from
the spec. `make check` runs `ludo check` over each and reads the JSON it writes, so ch7's
rendering is tested on the path a user gets.

[`INDEX`](frontend/tests/reject/INDEX) lists every clause whose wording rejects a program,
with the files that cover it or the band it waits for. `tools/check-reject-corpus.py` fails
on a clause that is missing, and on one still waiting for a band that has landed. **How a
band adds a case is at the top of that file.**

Writing it found rejections the landed bands owed and did not make: `_` as a value, a
mutation mark off the root, a field that does not exist, an operator or a field on a type
parameter, a type that contains itself, an unknown attribute, an untyped binding in an
`#explicit` file, a call with too few arguments, a constant that overflows or divides by
zero, and a bare `$`. It also found two holes, both repaired: nothing rejected a constant
that depends on itself (ch4 §12.3.1), and nothing said what `#explicit` asks of a
destructuring binding, which has no typed form (ch1 §11.3.1).

Every checker diagnostic also now carries ch7 §7.1's named entity.

Constant folding and the evaluator share `ludo_integer_op`, `ludo_float_op` and
`ludo_number_cast`, so ch4 §12.10 (a constant never
differs from the run-time value) does not rest on two copies agreeing.

## The SDL3 host is Linux first, over one pinned SDL3

Settled by [#150](https://github.com/ludo-lang/ludo/issues/150). **Linux is the first
playable OS**, so that the reference program can be playtested on the machine it is
developed on. `make play-windows` cross-compiles the same CLI for Windows (below). macOS stays
the compile-only check it was, over everything but `platform/`.

**`tools/build-sdl3.sh` is the pin**: the upstream release, its SHA-256 and the build
flags. It verifies the archive before unpacking it and builds a **static** library into
`.deps/sdl3`, which git ignores, so the host links one SDL version whatever the
distribution ships. The script's own hash is both the prefix's stamp and CI's cache key:
an up-to-date prefix is left alone, and any edit to the pin rebuilds it.

**Every backend SDL would probe for is named in the flags**, on or off, because SDL
otherwise builds whatever the host's headers allow. On are X11, Vulkan for SDL_GPU, ALSA
and PulseAudio, and the build fails if one of them is missing. Native Wayland is off, so a
Wayland desktop runs the host through XWayland.

**Only the `platform-*` targets need any of this.** `make check`, `make cross` and the
rest build without SDL3, CMake or a network, and CI keeps the SDL3 build in its own job.

**It implements `interp/`'s host interface**
([#172](https://github.com/ludo-lang/ludo/issues/172)), drawing with SDL's 2D API on its
`gpu` driver ([ADR-0061](../docs/adr/0061-desktop-draws-through-sdls-2d-api-on-its-gpu-driver.md)).
`platform/include/ludo_platform.h` is the surface: `driver/` calls it to open the host, load
the declared images and slots, and turn the loop.

- **What it does not draw, it remembers**: textured paint on shapes and text, a sprite filled
  with another image, the `multiply` blend and the `smooth` style. The call draws nothing,
  `ludo_platform_unsupported` names the first one of a frame, and the host tells `driver/` in the
  middle of it, which then asks the engine for the call's place
  ([#171](https://github.com/ludo-lang/ludo/issues/171)). Where a save can be taken in, the window
  pauses with the message as it does at a fault. Anywhere else the run ends.
- **Shapes are rows of whole pixels** ([#297](https://github.com/ludo-lang/ludo/issues/297)). Two
  triangles with a side in common work that side out from the same two points in the same order, so
  each pixel along it is in one of them, also in a half-clear paint. `stroke_sprite` draws a capsule
  round each side of the silhouette's edge and counts them for each pixel, so its cost grows with
  the length of the edge and the area of the sprite's box. For it the host keeps each image's pixels
  in memory beside the textures.
- **A slice is an id of the host's** ([#268](https://github.com/ludo-lang/ludo/issues/268), ch6
  §4.9.8). `interp/slice.c` keeps the image and the region behind it, each once, so a program may ask
  for its slices again in every frame; they are never forgotten, and take 28 bytes or so each. The
  engines check the region with the host's `image_size`, which `$.graphics.image_size` answers from too,
  before the host is asked. A part is read 1/512 of a
  pixel inside its edges, because a renderer may take the neighbour for a pixel centre on the edge.
- **`read_pixels` copies what the host has in memory already**
  ([#362](https://github.com/ludo-lang/ludo/issues/362), ch6 §4.9.13), so it asks nothing of the GPU. SDL's
  `ARGB8888` is the number a program reads. The copy lies in the frame's memory. The interpreter makes a
  value of each pixel, which takes 48 bytes or so. `interp/pixels.c` has what both engines do.
- **A pixel image has its pixels twice** ([#363](https://github.com/ludo-lang/ludo/issues/363), ch6 §4.9.3):
  the program's, and a copy as they were at the last upload, which outlines are made of. Compiled code
  writes the host's memory. The interpreter's view is of values, so it gives them back when somebody looks:
  before the image is first drawn, before it is read, and at the end of the frame. A colour's silhouette is
  made on the GPU from the texture, so that it is no second upload, but for a renderer that lacks the blend
  mode. At the end of a frame that took a view, the two copies are compared, which finds what was written
  too late. What `resize_image` and `decode_image` leave behind stays until the frame ends, or for the run if top level had a
  view of it, because a second name for the image may still have one.
- **A PNG is checked before it is decoded** ([#364](https://github.com/ludo-lang/ludo/issues/364), ch6
  §4.9.16.2): `png.c` goes over its chunks and their check values, which SDL's decoder skips, so a
  damaged one would give wrong pixels and no error. The size is known then too, before any memory is
  taken for it. A declared image goes to the decoder unchecked, as before, and the colours of both come the same way.
  The stub host decodes a made-up format of four bytes, because the libraries have no PNG decoder.
- **The camera is taken in where a shape becomes pixels** (`look` in `draw.c`,
  [#269](https://github.com/ludo-lang/ludo/issues/269), ch6 §4.2.9). `set_camera` reaches the host,
  and each engine keeps a copy for `to_world` and `to_logical`, which `interp/camera.c` works out
  for both. A frame begins with the identity in all three. Under a turned camera a rect is drawn a
  row of pixels at a time, as an ellipse and a line always are; under any other it stays one rect.
- **A target image is a texture that SDL renders to** ([#346](https://github.com/ludo-lang/ludo/issues/346),
  ch6 §4.12). `aim` in `draw.c` turns the renderer to the target of a call, and takes its view and camera
  along. What is drawn into a clear texture comes out multiplied by its alpha, so the picture is drawn with
  SDL's `PREMULTIPLIED` blends. Its silhouette and its outline need its pixels in memory, so the host reads
  them back when a call first asks, and again after the picture changed: such a call in every frame costs a
  wait for the GPU. `interp/target.c` holds the messages, the size check and a camera for each target, for
  both engines. A restart frees them all.
- **Its sound is mixed here and pushed** ([#173](https://github.com/ludo-lang/ludo/issues/173)).
  `mixer.c` sums the voices and includes no SDL, so `make check` and `make asan` test it.
  `audio.c` queues its output once a turn, two 1/60 s steps ahead of the chunk the device
  takes at once, so a turn more than about one step late is heard as a gap. Without an audio
  device it says so on the log and runs on SDL's silent `dummy` driver.
- **The play cursor is derived**: SDL says only how much is queued, which falls a chunk at a
  time, so the cursor follows SDL's clock between two chunks and is held to what the device
  took. `make platform-check` prints its error. What the system buffers past SDL is not in it.
- **The pointer is latched with the keys** (`input.c`,
  [#266](https://github.com/ludo-lang/ludo/issues/266)). SDL says where it is in the window's units,
  and the latch takes the fit out, so a resize moves the position without a move of the mouse.
- **`input.c` joins the keyboard to the player it is** ([#291](https://github.com/ludo-lang/ludo/issues/291),
  ch6 §6.4.7.2). `platform/` reports levels and `driver/` finds the edges, so when the keyboard goes to
  another player the latch also says, in `moved`, which buttons it took along (§6.4.7.3).
- **The lock is SDL's relative mode on a desktop, and the browser's own on the web**
  ([#267](https://github.com/ludo-lang/ludo/issues/267), ch6 §6.4.11). SDL's relative mode in a
  browser asks again at the next click after Esc and tells of no movement until then, so `web.c`
  asks the browser itself, and hears what came of it as an event in SDL's queue, in order with the
  mouse's. `let_go` in `driver/` frees the pointer when a run pauses or is over.
- **`driver/` turns the loop over it**, which is the next section.

## `ludo FILE.ludo` plays the program

Settled by [#175](https://github.com/ludo-lang/ludo/issues/175), in `driver/run.c` and the files
that `driver/runner.h` lists. One turn is
latch, one call of the frame entry, present.

- **What runs the program is behind one interface** (`driver/engine.h`,
  [#240](https://github.com/ludo-lang/ludo/issues/240)): start it, run a frame, read the fault,
  stop it. The runner is given one and knows nothing else of it. The interpreter is one, and compiled code the
  other.

- **The turn is a function** (`run_turn`, [#226](https://github.com/ludo-lang/ludo/issues/226)).
  The CLI calls it and waits until the next is due. A host that is called at its screen's rate,
  as a browser is, calls it every time, and a call that comes too early does nothing.
- **Two CLIs from one source.** `make play` builds `build/play/ludo`, with the SDL3 host.
  `build/ludo` is the one every headless target uses, and links `run_headless.c` in the
  runner's place, which only says that it cannot play.
- **60 Hz is counted from a start** (`driver/turn.c`), so rounding never adds up. A turn that
  ends late by less than a step shortens the next wait. One that is later than that loses the
  time, because ch5 §10.4 has the simulation slow down and never run twice.
  A call may begin its turn up to a quarter of a step early, so the jitter of a 60 Hz screen
  costs no turns.
- **A program with no `frame` opens no window** and needs no display (ch5 §2.5).
- **A program's files are in the user's data directory**, on Linux
  `~/.local/share/ludo/<stem>-<hash>/`. The hash is of the entry file's absolute path, because
  most entry files are called `main.ludo`; a program that moves starts with fresh saves. It
  holds one `.slot` file per storage slot, and `window`: the window's size, its display and the
  render scale, which ch5 §11 and ch6 §7.16 have survive a relaunch.
- **A fault prints ch5 §6.5.1's report and exits 1**, interpreted or with `--frames`. Otherwise a
  compiled program prints it and pauses, until its window is closed: see below. A script that waits
  for a program to end gives one of the two options.
- **stderr is ch7's stream.** A request the host does not support stops the run after that
  frame, and a save that fails is a warning, both with the producer `run` (ch7 §2.2.1). The
  host's own remarks, such as having no audio device, are written only to a terminal, because
  ch7 §11.1 keeps other lines out of a stream something reads. ALSA breaks that where there is
  no sound card: it writes to stderr by itself. `SDL_AUDIO_DRIVER=dummy` avoids it.
- **`--frames N` stops after N frames**, which is how CI runs it.

### A save changes the running game

Built by [#243](https://github.com/ludo-lang/ludo/issues/243), for compiled programs only (ch5 §5):
`--interpreted` reads the files once.

- **`driver/watch.c` looks at the time and size of each file** the last load read, or tried to, ten
  times a second. A save counts once a second look finds nothing more changed, because an editor may
  still be writing at the first. A `use` of a file that is not there yet counts once it is; a whole
  new folder in `libs/` counts from the next save of a file that is watched.
- **Everything is loaded, checked and compiled again**, and `engine.reload` swaps the builds between
  two frames. What cannot play is reported once for each save, and the old code goes on.
- **A `persist` has memory of its own** (`compiler/persist.h`), and code reaches it through a table,
  so its address stays the same while its name and structure do. Types are compared by structure,
  because their ids belong to one session.
- **A struct whose type changed keeps the fields that did not**
  ([#251](https://github.com/ludo-lang/ludo/issues/251), ch5 §5.7), in nested structs too. Top level
  runs the initialiser into fresh memory and then calls `persist_made`, which copies them over. An
  array or a `TextBuf` whose type changed in any part is fresh, whole.
- **A `List` keeps its items, and an enum its variant**
  ([#258](https://github.com/ludo-lang/ludo/issues/258), ch5 §5.7.1). `compiler/carry.c` rebuilds each
  item in new memory, by the shapes of both types (`ir_shape`). The defaults that new fields take are
  worked out by the new top level, once, before `persist_made`. When an item cannot be made whole the
  List starts empty: a warning says so in the terminal, and the banner until the next save that plays.
- **What is kept of an old build is the text of its literals**, until the run ends, because a
  `string` in a `persist` may point there (ch5 §4.5.9). Text that is the same as an earlier build's
  is kept once. Code, globals and the checked program are given back at the swap.
- **A save that cannot play shows a banner** (#244): the place and the first message, until a save
  plays. The runner gives it to `ludo_platform_present`, never to the program's host, and
  `platform/overlay.c` draws it over the finished picture: in device pixels, inside the canvas, and
  opaque, so the window's size, the render scale and the game's colours do not matter to it. A path
  loses its start when it is too long. A message goes on to a second row, and loses what does
  not fit there.
- **A fault pauses the window** ([#250](https://github.com/ludo-lang/ludo/issues/250), ch5 §6.3.2):
  the last picture stays, with the report over it, and the sound ends once what is queued has
  played. A save that plays goes on from there with `persist` as the faulting frame left it, and one
  that does not is shown above the report. Closing the window then exits 1. A fault at top level, before
  any frame, has left no state to go on from, because some initialisers never ran: the next save
  that compiles starts the program from its beginning.
- **F5 starts the program again**, playing or paused, with every `persist` new and every voice ended.
  Slots stay open, with what was saved. The running program has the key's frame first, as it would in
  release.
- **`driver/shown.c` makes the text** of the banner and the report. To have a last picture, the host
  draws each frame of such a run into a texture and copies it to the window (`keeps_picture`).
- **An edited image shows in the next frame** ([#252](https://github.com/ludo-lang/ludo/issues/252),
  ch5 §8.6), of another size too. `ludo_platform_reload_image` puts the new picture behind the handle
  that the program has, so nothing is compiled or started again. A file that cannot be read, or has
  gone, leaves the last good picture (ch5 §8.7): an error with the producer `run`, once for each
  save, and the banner names the file until it can be read. While the window is paused the last
  picture stays as it was drawn, and the new image is in the first frame after a fix or F5.
- **An image that a save has just declared must be there**, or the save is refused and the old code
  goes on. The file's arrival then brings that save in, or starts a program that could not start
  without it. `driver/images.c` keeps every image that was asked for, open and watched, until the run
  ends.
- **On a terminal it says how long the last save took** to the screen; `run_reloaded` gives the same.
- `test_reload` plays it over the made-up host and clock, and `tools/check-play.py` with a real file
  and window.

Not built: a key for fullscreen (ch5 §11.9) or the render scale
(ch6 §7.8), which the spec has a runner offer.

## `ludo.exe` is cross-compiled from Linux

`make play-windows` builds `build/windows/ludo.exe` with `zig cc`, over the same pinned SDL3
source. It is one file: SDL3 is linked in, and the rest is Windows' own. CI builds it, runs
`tools/check-play.py` with it on a Windows runner, and keeps it as the artifact `ludo-windows`.

- **It is a console program**: run it from a terminal, or drop a `.ludo` file on it.
- **`\` and `/` both split a path**, and a diagnostic shows `/`. Letter case is kept, so
  `Main.ludo` and `main.ludo` are two programs to the folder that holds their saves,
  `%APPDATA%\ludo`.
- **Its manifest asks for UTF-8 paths** (Windows 10 1903 and later), because SDL's are. The
  terminal keeps its own encoding: `chcp 65001` shows accents that `$.print` writes.
- **`$.print` is unbuffered there**: Windows' C library has no line buffering.

`src/platform/tests/` runs on Linux only, so on Windows the host is tested through the CLI.

## A game in a browser tab

`make play-web GAME=examples/invaders/invaders.ludo` writes `build/web/invaders/`, a folder of static
files. Any plain static server plays it, such as `python3 -m http.server -d build/web/invaders`.
Opening `index.html` as a file does not work, because a browser lets no page fetch files from disk.
[ADR-0069](../docs/adr/0069-the-web-build-is-a-second-compiler-and-one-shared-web-runner.md) has the
reasons and the costs.

- **Emscripten compiles it**, and only this target needs it. `tools/emscripten.sh` is the pin:

  ```sh
  tools/emscripten.sh install .deps/emsdk   # once
  . .deps/emsdk/emsdk_env.sh                # in each shell
  ```

- **The web runner is built once**, into `build/web-runner/`: this runner over the same pinned SDL3.
  `driver/web.c` is `main.c`'s place in it, and calls `run_turn` each time the screen is drawn.
- **`web/index.html` is the page**, the same for every game. `web/files.js` is linked into the web
  runner and fetches the game's files before the program starts.
- **A second game compiles nothing**, and needs no Emscripten: `tools/package-web.py` copies. It asks
  `build/ludo` for the files, so the first build also makes that, with `CC`.

What is in the folder, and what is refused:

- **Players can read your game's source.** The folder holds it as you wrote it, comments included,
  with your images. Publish a game only if that is all right with you.
- **The folder holds only what the program uses**: each module its `use` lines reach, libraries
  included, and each image one of those declares. Notes and drafts beside them stay with you.
  `ludo files FILE` lists what is copied, each path ended by a NUL.
- **Licences go along.** A file whose name starts with `LICENSE`, `LICENCE` or `COPYING`, in any case,
  is copied from each folder that something is copied from, and from the folders above it, up to the
  one that becomes `game/`. A licence kept above that one, or under another name, is yours to add.
  The browser does not fetch them to play.
- **Folder names can show.** Files keep their places relative to each other, so a game that reaches
  outside its own folder shows the names of the folders in between. A path that leaves a folder and
  comes back by its name, as `../mygame/rock.png` does, shows that name too. No other folder shows.
- **A program that would not play is refused**, with the messages `ludo` gives: one with
  diagnostics, one whose image is missing, one that names a file from the disk's root,
  which a browser does not have, and one this build cannot run yet. No folder is left,
  not even an older one of the same game. That an image is a sound PNG is not checked.
- **The folder is named after the entry file.** `WEB_OUT=site/mine` writes another one, which two
  games called `main.ludo` need. A folder that is not a packaged game is never replaced.

How it plays in the browser:

- **The program starts on the player's click**, once everything is loaded. The browser then lets it
  play sound, and it has the keyboard, also in a frame of another page.
- **What stops a program is shown over the last picture**, with its file, line and column, and thrown
  as an exception. The console also has the ch7 message, and `$.print`. A game that does not load
  says so too.
- **A hidden tab stops the game**, because the browser draws no frame of it. The sound runs out into
  silence, and the game goes on from there when the player returns.
- **The browser keeps F1 to F12 and every key held with Ctrl, Alt or Cmd.** The program sees them
  too. All other keys are the game's, so the arrows and space do not scroll.
- **The mouse is the game's over the tab**: the wheel does not scroll the page around it, and the
  right button opens no menu.
- **Saves are in the player's browser**, and are there before the program starts. They belong to the
  page's address and the entry file's name: **a game moved to a new address, or with its entry file
  renamed, starts its saves over**. An update at the same address keeps them.
- **A save made just before the tab closes may be lost**, because the browser stores it a moment
  after the turn it was made in. If a game is open in two tabs, the last one to save wins.
- **Where the browser refuses storage, the game plays without saves**, and the console has the usual
  warning.

**`pages.yml` publishes Invaders** at <https://ludo-lang.github.io/ludo/invaders/>, **mypong** at
<https://ludo-lang.github.io/ludo/mypong/> **and Rooftops** at
<https://ludo-lang.github.io/ludo/rooftops/> after each push to `main` that changes the web runner or
one of the three games. `make site` writes what it publishes, `build/site/`: the folder that `make
play-web` makes of each, and `web/site.html`, a root page with only the links to them.

`make web-check` plays games in headless Chromium, with `tools/check-web.mjs`. It needs Node 22 and
Playwright, found through `NODE_PATH` if it is not in a `node_modules` above the repository:
`npm install --prefix .deps/playwright playwright`, then
`.deps/playwright/node_modules/.bin/playwright install chromium`.

## Building it

```sh
make            # build/ludo
make test       # one binary per library; the exit code is the verdict
make check      # the same suite under UBSan -- the everyday signal
make asan       # and under ASan + UBSan, with ASAN_CC (default cc): zig cc has no ASan
make cross      # compile-only macOS and Windows checks (zig cc only)
make wasm-check # the C test programs as 32-bit WebAssembly (zig cc, and Node 22)
make format     # apply .clang-format
make standard   # the ban list a grep can see
make tokens     # regenerate the committed token dump after editing reference.ludo
make ast        # and the AST dump
make reject-corpus  # the ill-formed programs alone; `make check` runs them too
make fuzz       # libFuzzer over the lexer (FUZZ_CC=clang, FUZZ_TIME=60)
make sdl3       # download, verify and build the pinned SDL3 (Linux; once)
make play       # build/play/ludo, the CLI that runs a program in a window; builds SDL3 if needed
make play-windows     # build/windows/ludo.exe, the same for x86-64 Windows (zig cc only)
make play-web GAME=F.ludo   # build/web/F/, a folder that plays the game in a browser (Emscripten)
make site             # build/site/, what is published on GitHub Pages: Invaders, mypong, Rooftops and links to them
make web-check        # build games that way and play them in headless Chromium
make package-check    # what play-web copies and refuses; `make check` runs it too
make platform-check   # test the SDL3 host and that CLI in a window, under UBSan
make measure          # save-to-screen, cold start and check at three sizes and of mypong, in a window (Linux x86-64)
make measure-page     # the same, written to docs/save-to-screen.md with the machine it ran on
```

**`zig` 0.15.1 or newer** on a development host, and CI pins that exact version — `zig cc` is
clang, and `-Werror` on a drifting warning set stops CI on code nobody touched. `CC` is
overridable (`make CC=clang check`), which is what keeps `zig cc` the swappable build-time
dependency ADR-0020 calls it; `make cross`, `make wasm-check` and `make play-windows`
are the targets that need `zig` specifically.
**`clang-format` is pinned separately** — `zig` exposes `zig cc` and `zig ar`, not
`clang-format` — so the `Makefile` fetches the pinned release through `uvx`, which a host
needs on its path. `make CLANG_FORMAT=clang-format format` uses a local one instead, at the
risk of formatting differently from CI.

**The SDL3 host needs more**, and only it does: a C compiler as `cc`, CMake, `curl`,
`pkg-config`, and the X11, ALSA and PulseAudio headers. On Debian or Ubuntu:

```sh
sudo apt-get install -y $(tools/build-sdl3.sh --packages)
```

The first `make sdl3` takes a minute or two; `SDL3_JOBS=2` limits its parallelism.
`make platform-check` opens real windows, so without a display run it as `xvfb-run -a make
platform-check` (package `xvfb`, and `libxtst6` to press a key), which is what CI does. Its tests require SDL's `gpu` renderer
(ADR-0061), so the machine needs a Vulkan driver: without a GPU, install `mesa-vulkan-drivers`. `make clean` leaves `.deps/` alone.
