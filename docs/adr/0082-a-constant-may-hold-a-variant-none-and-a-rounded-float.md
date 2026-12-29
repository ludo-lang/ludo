---
status: accepted
---

> **Absorbed by [spec ch4 §12.2](../spec/04-modules.md):** the chapter is normative; this ADR
> keeps the argument.

# A constant may hold a variant, `none` and a rounded float

[#295](https://github.com/ludo-lang/ludo/issues/295).
[ADR-0065](0065-a-constant-may-hold-an-array-or-a-struct-literal.md) let a `const` hold a table, and
the third game, [#265](https://github.com/ludo-lang/ludo/issues/265), then ran into what a table may
hold. A list of an enum's values was refused, and so was every struct with a field `aim: ?f64 = none`,
because the default counts. So adding an optional field to a struct broke each constant of that type.
A cast from `f64` to `f32` was refused whenever it lost digits, which `0.1` does.

The driving dev chose the rules below on 2026-12-28.

## 1. A variant without a payload and `none` are constant

```ludo
const PICKED: [2]Shot = { Shot.smash, Shot.place }

type Input = struct
  dir: f64
  aim: ?f64 = none
end

const DOWN: Input = { dir = 1.0 }
```

Each is a value that the source writes out, as a number or a string is, and building one runs
nothing. Every reason ADR-0021 gives for its floor is untouched. This holds for the program's own
enums and for a facade's, at any depth, and where an optional is expected.

It follows that `==` and `!=` between two such values fold, since ADR-0021 §1 has comparison already.

**A variant with a payload stays out.** It is built by a call, `Shape.circle(1.0)`, and *no calls*
stays whole.

## 2. A cast between floats rounds, and rounding is no loss

`const R: f32 = BALL_R as f32` is the `f32` nearest to `BALL_R`, ties to even. **It has the bits that
the same cast gives at run time** (ch4 §12.10), and every rule of ch2 §2.9.4 holds: a value too large
for `f32` becomes the infinity of its sign, and NaN stays NaN.

A lossy cast fails the build because a loss in a value that is fully known is taken for a typo. That
argument is weak here. Nearly every decimal fraction is rounded once already, when its literal is
read, and `x * 0.1` rounds again without a word. A program that computes in `f64` and draws in `f32`
means each of these casts.

An infinity is allowed for the same reason: `1.0 / 0.0` is a constant today, and const evaluation
must not differ from the running program.

**Every other lossy cast still fails the build**: a float to an integer that drops a fraction or
saturates, an integer that does not fit, and an integer that a float cannot hold exactly.

## 3. Rejected

- **Admit `$.rgb8` as well.** A palette would be a constant. It would be the one exception to *no
  calls*, which ADR-0065 §3 already turned down, and the next request would be `$.vec2`.
- **Admit variants with a payload.** The form is a call to a reader and to the grammar, and no game
  has needed one yet.
- **Refuse the cast that overflows to infinity.** It is more likely a mistake than a rounding is. It
  would also be the only float operation in a constant that fails the build.
- **Keep the rule.** The port worked around it with a function for each value and a chain of
  `return .. if ..` for a table.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

- **[ADR-0065](0065-a-constant-may-hold-an-array-or-a-struct-literal.md) §1** — the values that an
  array or a struct literal may hold gain variants without a payload and `none`.
- **[ADR-0021](0021-const-eval-folds-an-expression-and-never-runs-a-program.md) §1 and §5** — the
  evaluable subset gains the same two, and a cast between float types rounds and is not lossy.

[#98](https://github.com/ludo-lang/ludo/issues/98) defined *lossy* and has no ADR. Ch2 §2.9.8 is its
only home, and it changes with this one.
