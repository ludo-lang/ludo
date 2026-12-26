---
status: accepted
---

> **Absorbed by [spec ch4 §12.2](../spec/04-modules.md):** the chapter is normative; this ADR
> keeps the argument.

# A constant may hold an array or a struct literal

[#197](https://github.com/ludo-lang/ludo/issues/197).
[ADR-0021](0021-const-eval-folds-an-expression-and-never-runs-a-program.md) §1 lets a `const`
fold *literals, other constants, arithmetic, comparison and bitwise operators, and casts*, and never
says whether `{ 73.4, 65.4 }` is a literal. The bootstrap read it as no. ADR-0021 §2 needs it to be
yes: its first answer for a lookup table is *write the literal — the table is data, and data belongs
in source*, and with no constant to hold the literal, that answer could not be written.

The second game, [#193](https://github.com/ludo-lang/ludo/pull/193), met this twice, and built its
four march notes again on every call. The driving dev chose the rule in §1 on 2026-12-26.

## 1. The rule

An **array literal or a struct literal is constant when every value in it is**, at any depth:

```ludo
const NOTES: [4]f32 = { 73.4, 65.4, 58.3, 55.0 }
const EMPTY: [64]u8 = { [_] = 0 }

type Level = struct
  speed: f32
  lives: i32 = 3
end

const LEVELS: [2]Level = { { speed = 1.0 }, { speed = SPEED * 2.0, lives = 1 } }
```

The value of a fill arm counts, and so does **the default of a field the literal leaves out**,
because that default is part of the value built. A type may still have a default that calls a
function; a constant of that type writes the field.

No call is admitted, so `$.vec2(1.0, 2.0)` and `$.rgb8(1, 2, 3)` stay out of a constant, and out of
an array in one. Every reason ADR-0021 gives for refusing calls is untouched: a literal runs nothing,
so there is still no recursion, no step limit and no second interpreter.

## 2. Reading an element or a field is not constant

`[SIZES[0]]u8` is a compile error, and so is `const FIRST: f32 = NOTES[0]`. This follows from
ADR-0021 §1, whose list has no indexing and no member access and closes with *nothing else*. §1 above
widens what a literal is and adds no operator. Running code reads both freely.

It also keeps types and constants in an order. A length decides a type, and an array or struct
constant is built from types. If a length could read an element, each could wait on the other. Name
the number, and use the name in both places:

```ludo
const FIRST: usize = 16
const SIZES: [2]usize = { FIRST, 32 }
```

## 3. Rejected

- **Admit the blessed constructors too**, such as `$.vec2` and `$.rgb8`. This is the most useful form
  for a game, and it is an exception to *no calls*: a reader would need a list of which calls fold.
- **Keep the rule and say that these are not literals.** A library cannot declare a `persist`, so it
  would have no way to hold a table except to build it on every call.

## 4. #24 delta

**Zero.** Both literals exist, and a `const` already takes any expression. There is no new token,
keyword, production or root name.

## 5. Amendments this ADR makes

- **[ADR-0021](0021-const-eval-folds-an-expression-and-never-runs-a-program.md) §1** — its
  *literals* include array and struct literals whose values are all constant.
