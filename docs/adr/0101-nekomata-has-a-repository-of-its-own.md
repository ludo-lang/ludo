---
status: accepted
---

# nekomata has a repository of its own

[#366](https://github.com/ludo-lang/ludo/issues/366). `nekomata` began in `libs/`, as each project library
does ([ADR-0066](0066-a-project-library-is-optional-and-a-game-copies-it.md)). Its second stage
([#358](https://github.com/ludo-lang/ludo/issues/358)) adds a window of tools, which is a program with
tests and words of its own, and more of them follow. The driving dev chose on 2026-12-30 that they are
built elsewhere, and on 2026-12-31 that the repository is made.

## 1. The rule

**The library and its tools live in
[`nekomata-engine/nekomata-ludo`](https://github.com/nekomata-engine/nekomata-ludo)**, with the library's
history, its tests and its glossary. `math`, `precise`, `random` and `text` stay in `libs/`.

mypong and Rooftops keep their copies here, as any game does. **Each copy says its version, and a check
fails when the two differ.** A copy is never edited here.

## 2. How each repository notices the other

- **A change to ludo that breaks the library** fails ludo's own checks, because the two games are played
  there, interpreted and compiled. Between them they use every function that the library offers.
- **A change to the library** is tested over ludo at a commit that its repository names. A newer ludo
  reaches it when somebody moves that commit.

So a fault that only the library's own test program would show is found when the commit moves, and not
before. That is the price.

## 3. Rejected

- **Stay in `libs/`.** The tools would bring their tests, their issues and their words into the
  language's repository.
- **Fetch the library when ludo is checked.** ludo's checks would need the network and could fail for a
  change made elsewhere. ADR-0066's copy needs neither.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

- **[ADR-0066](0066-a-project-library-is-optional-and-a-game-copies-it.md)** — §2 kept every project
  library here until there is an installer or a contributor from outside. `nekomata` leaves before
  either, for its tools.
