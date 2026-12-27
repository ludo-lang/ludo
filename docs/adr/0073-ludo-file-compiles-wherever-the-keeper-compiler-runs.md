---
status: accepted
---

# `ludo FILE.ludo` compiles wherever the keeper compiler runs

[ADR-0071](0071-the-keeper-compiler-generates-its-own-code-from-a-simple-instruction-list.md) keeps
the interpreter beside the keeper compiler, and does not say which of the two `ludo FILE.ludo` uses.
While the compiler was being built it was the interpreter, and `--compiled` asked for the other. On
2026-12-27 the driving dev had played the reference program and Invaders compiled, and gave the
go-ahead to turn that round ([#255](https://github.com/ludo-lang/ludo/issues/255)).

## 1. The rule

- **`ludo FILE.ludo` compiles where the compiler's machine code can run**, which is Linux on x86-64
  today, and interprets everywhere else. A new generator changes the command on its system too.
- **`--interpreted` and `--compiled` name one of the two.** Both at once are a usage error.
  `--compiled` is refused where there is no generator.
- **A program that the compiler cannot do yet is refused, and never interpreted unasked.** The message
  names the construct, its place and `--interpreted`, and says so when that cannot run it either.

## 2. What it costs

- **A fault no longer ends the plain command on Linux.** The window pauses until a save mends the
  program or the player closes it (ch5 §6.3.2). A script gives `--frames` or `--interpreted`.
- **A program that played can be refused**, if it uses what only the interpreter does.
- **The same command does more on one system than on another**: a save changes the running game on
  Linux only, until Windows has a generator.

## 3. Rejected

- **Falling back to the interpreter by itself.** The game would play, but slower and with no reload,
  and nobody would know why.
- **Interpreting everywhere until every system has a generator.** The people on Linux would go on
  without reload for no gain to the others.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

- **[ADR-0071](0071-the-keeper-compiler-generates-its-own-code-from-a-simple-instruction-list.md)**
  §1, *the interpreter stays*: it is for more than tests and the web. It plays programs where there is
  no generator, and wherever `--interpreted` asks for it.
