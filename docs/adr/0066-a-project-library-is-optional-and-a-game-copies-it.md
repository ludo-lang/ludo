---
status: accepted
---

> **Absorbed by [spec ch6 §5.3.4](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

> **Amended by [ADR-0101](0101-nekomata-has-a-repository-of-its-own.md):** `nekomata` left §2's `libs/`
> before there was an installer.

# A project library is optional, and a game copies it

[#198](https://github.com/ludo-lang/ludo/issues/198),
[#214](https://github.com/ludo-lang/ludo/issues/214). Chapter 6 §12.1 closes `$.`, and `$.` has no
scalar math: no `clamp`, no square root, no sine. Both games in this repository clamp by hand. Yet ch6
§5.3.4, from [ADR-0006](0006-forbidden-and-required-shapes-of-the-platform-layer-api.md), tells an
author that an LFO is *a `sin` computed in the frame entry*, and no `sin` exists.

The driving dev chose on 2026-12-26 to answer this with a library and not with names under `$.`. This
ADR says what such a library is. The first is `math`.

## 1. What a project library is

A **project library** is a library ([ADR-0014](0014-a-library-is-a-directory-that-claims-a-name.md))
that this project writes and publishes. It is ordinary ludo: it has no `unsafe` and no `extern`, and
it uses nothing the specification does not give every program. The compiler does not know it is there.

**No implementation is required to supply one.** A conforming implementation runs a project library
because it runs ludo. Float evaluation is exact as written (ch8 §7.3), so the same source also gives
the same numbers on each.

It claims its name as any library does. A program that uses `math` cannot also use another library
that claims `math` (ch4 §6.2). That cost is accepted, because `math.sin` is the first name an author
or an agent will try.

## 2. Where it lives, and how a game gets it

The source is in `libs/<name>/` at the root of this repository. **A game copies that folder into its
own `libs/`** and writes `use "math"`. Nothing is installed, and a finished game does not change when
the library does: an update reaches it when its author copies the folder again.

The copy belongs to the game. An author who edits it has made a fork, which ADR-0014 §10 already
allows.

The libraries move to repositories of their own when there is an installer
([#211](https://github.com/ludo-lang/ludo/issues/211)) or when people outside the project contribute
to them. Until then one repository lets a language change that breaks a library fail its own checks.

## 3. What gets in

After the first version, **a function gets in when a real game needed it**. A call that can only be a
mistake, such as a `clamp` whose bounds are swapped, stops the program with a message that names the
function.

## 4. Rejected

- **Put the functions under `$.`.** No `use` line would be needed. But every implementation would
  have to agree on the last bit of a sine, and each name is a #24 delta.
- **Ship the libraries with the runner.** A game would then depend on the version of the runner that
  plays it, and ch4 §8 would need a second place to look.
- **Leave them to each game, and only reword §5.3.4.** An accurate sine is easy to get wrong, and two
  games had already written the same clamp.
- **The word *blessed*.** It says that these libraries are better than anyone else's, and nothing in
  the language makes them so.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

- **[ADR-0006](0006-forbidden-and-required-shapes-of-the-platform-layer-api.md)** — its `sin` in the
  frame entry is a library's or the program's own. The facade has none.
