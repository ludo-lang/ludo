---
status: accepted
---

> **Absorbed by [spec ch1 §3.2.2](../spec/01-grammar.md):** the chapter is normative; this ADR
> keeps the argument.

# A literal in a cast takes the target's type

[#216](https://github.com/ludo-lang/ludo/issues/216). Chapter 1 §3.2 gives a numeric literal its type
from its context, and calls a literal without one an error. No clause said whether a cast is a
context. So `0.5 as $.Radians`, which every caller of `math.sin` writes, had no meaning, while ch2
§2.9.1 cast bare literals in its own examples without saying what type they had first.

The driving dev chose the rule below on 2026-12-26.

## 1. The rule

**The target of a cast is the context of a literal under it.** `65 as u8` is a `u8` literal and
`3 as f32` is an `f32` one. Where the target is a `distinct` type over a number, the literal has the
base type, and the cast then does what ch2 §2.9.5 says: `0.5 as $.Radians` is the `f32` 0.5, made
`Radians`.

**A literal the type cannot hold is the error it is everywhere else.** `x: u8 = 300` and
`x: i32 = 3.7` do not compile, and neither do `300 as u8` and `3.7 as i32`. The author can write the
number they mean.

Only a literal is typed this way: alone, in parentheses, or under a `-`. `(1 + 2) as f32` is an
operation on two literals, and it stays an error, because the target says nothing about the type an
operation is done in.

## 2. What this changes in chapter 2

§2.9.1 gave `300 as u8` as `44`, `-1 as u8` as `255`, `200 as i8` as `-56` and `0xFFFFFFFF as i32` as
`-1`. Each is now a compile error. The conversion they illustrated is unchanged, and the examples
name a typed source instead: a `u32` holding 300 still casts to the `u8` 44.

**The cost is a bit pattern written as a literal.** `0xFFFFFFFF as i32` lost nothing, and it now takes
a typed name first, or the value itself: `-1`.

## 3. Rejected

- **No literal under a cast.** The author names the value first. It is the smallest rule, and it makes
  the ordinary call `math.sin(0.5 as $.Radians)` take two lines.
- **A literal that does not fit keeps the bits that do**, as §2.9.1's examples had it. The literal then
  needs a type before the cast, and nothing in the source names one. Picking one is the silent pick
  §3.2 forbids. It would also let a typing mistake through that the annotation catches.
- **`3.7 as i32` truncates to 3.** The author can write `3`, so the longer spelling is more likely a
  mistake than a request.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

No ADR is amended. [#98](https://github.com/ludo-lang/ludo/issues/98) decided the conversions and has
no ADR; ch2 §2.9.1 is their only home, and it changes with this one.
