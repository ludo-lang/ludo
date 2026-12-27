---
status: accepted
---

> **Absorbed by [spec ch5 §5.1](../spec/05-runner.md):** the chapter is normative; this ADR
> keeps the argument.

# How a new build reaches the runner is the implementation's choice

[#17](https://github.com/ludo-lang/ludo/issues/17) §1 had the compiler write a shared library on each
save, for the runner to load in place of the old one, and ch5 §5.1 made that the rule. The driving
dev chose otherwise for the keeper compiler on 2026-12-27.

## 1. The rule

**The specification fixes what a reload does, and not what carries the new code.** The runner owns the
process, swaps one build for another between two frames, and keeps `persist`. A build can be a shared
library, or code written straight into memory. No program can tell which it was.

## 2. What the keeper compiler does

**It writes the code into memory.** There is no file to write and load on each save, and no library
format to produce for each operating system before the first reload works.

## 3. What it costs

- **A debugger does not see the functions by itself.** It has to be told about code that came from no
  file, and the first version does not do that. Fault reports carry the line and the calls (ch5 §6.5).
- **`ludo build` still needs an executable file format for each system.** That work is put off, not
  avoided.
- **Each system has its own rules for memory that holds code**, and the runner has to follow them.

## 4. Rejected

- **A shared library on each save.** Debuggers understand it, but it needs the file formats first, and
  adds a file and a load to every save.
- **Changing §5.1 to require memory instead.** It would replace one mechanism nobody can observe with
  another. The web is a third case already (ch5 §5.2).

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended. #17 is an issue, and its row in [`SOURCES.md`](SOURCES.md) says what moved.
