---
status: accepted
---

> **Amended by [ADR-0073](0073-ludo-file-compiles-wherever-the-keeper-compiler-runs.md):** the
> interpreter is also what `ludo --interpreted` runs, and what plays a program where there is no
> generator yet.

# The keeper compiler generates its own code, from a simple instruction list

[ADR-0020](0020-the-bootstrap-compiler-is-written-in-c.md) says that we write our own code generator.
It compared that to owning the platform layer (ADR-0001), which
[ADR-0056](0056-the-platform-layer-is-delegated-to-a-third-party-library.md) has since reversed. So
the choice was put to the driving dev again on 2026-12-27, together with what the prototype is still
for. This ADR records the answers. Nothing here is built yet.

## 1. The decisions

- **The code generator is ours**, and does not optimise at first. LLVM or Cranelift can still be
  added later, for release builds.
- **A simple instruction list sits between the checker and the generators.** Its types are known, its
  generics are already expanded, and its checks and jumps are written out. The rules of the language
  are put into it once, and each target only translates it. It is not in SSA form.
- **The checker is shared.** The prototype and the keeper compiler use the same `frontend/`, which
  grows in place.
- **The interpreter stays**, and keeps walking the syntax tree. Tests run a program both ways and
  compare the results. It also runs the web build
  ([ADR-0069](0069-the-web-build-is-a-second-compiler-and-one-shared-web-runner.md)) until ludo itself
  compiles to WebAssembly.
- **The support code is C for now**: what a compiled program calls to grow a `List`, format a number
  or allocate.
- **A fault finds its place from a table** of code addresses and source lines, and its chain of calls
  from linked stack frames. A target that cannot read its own stack needs a recorded one instead
  (ch5 §6.5.2).
- **Linux on x86-64 comes first**, then Windows on x86-64, then macOS on ARM.

## 2. Why our own generator

- Users install nothing else, and the compiler stays one file.
- Hot reload needs code quickly and does not need it optimised. Zig's own x86 generator took its
  [hello-world build](https://ziglang.org/devlog/2025/) from 918 ms to 275 ms, against LLVM.
- Integer checks and float evaluation have to be exactly the spec's (ch2 §8.3, ch8 §7.3), and here
  nothing between us and the machine can change them.
- Unoptimised code should already be a large gain. In one integer loop, the interpreter took 1.1 s and
  unoptimised C with the same overflow checks took 0.05 s. That is one loop on one machine, not a
  benchmark.

## 3. What it costs

- **Each kind of CPU is a generator to write and test.** This is the largest cost.
- **Unoptimised code is slower than what LLVM makes.** A game that needs more waits for the release
  generator.
- **Two ways to run a program have to agree**, and each new feature is built in both.
- **`$.` is meant to be ludo files (ch4 §9.1), and the C support code is not.** That is a shortcut
  with an end: it moves to `core/` piece by piece, once the checker covers what it needs, such as
  `extern fn` and a program's own generic structs. The mandated allocators may stay in C, because they
  belong to the runner (ch3 §9.10).

## 4. Rejected

- **Emitting C.** The quickest start, but every user then needs a C compiler. ADR-0020 rejected it for
  the same reason.
- **QBE.** Small, written in C, and with Windows support since version 1.3. It outputs assembly text,
  which must still be assembled and linked, and it has no debug info.
- **LLVM or Cranelift from the start.** The fastest games, for a very large C++ or Rust dependency.
- **Machine code straight from the syntax tree.** Every target would repeat the language's rules.
- **SSA form.** It pays off when we optimise, and we do not yet.
- **Interpreting the instruction list.** One mistake in making the list would then show up in both
  runs, and comparing them would not find it.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

- **[ADR-0020](0020-the-bootstrap-compiler-is-written-in-c.md)** — the prototype is not thrown away:
  its interpreter stays, for tests and the web. The choice of our own generator is confirmed.
