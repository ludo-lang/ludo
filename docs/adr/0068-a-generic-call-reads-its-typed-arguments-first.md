---
status: accepted
---

> **Absorbed by [spec ch2 §5.9](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# A generic call reads its typed arguments first

[#220](https://github.com/ludo-lang/ludo/issues/220). A numeric literal takes its type from its
context (ch1 §3.2), and an array literal takes its meaning from the expected type (ch3 §5.1). In a
generic call the expected type is `T`, which the arguments themselves fix, and chapter 2 never said
how. So `clamp_to(x, 1.0)` was an error for every generic with a second `T`, and the author wrote
`1.0 as f32` beside an `x` that was plainly an `f32`.

The driving dev chose the rule below on 2026-12-26.

## 1. The rule

**The arguments with a type of their own fix the type parameters, and the literals then take
theirs.** `big(x, 1.0)` and `big(1.0, x)` mean the same, because the order of the arguments does not
decide which is read first.

**An array literal has the element type of its items that have one**, at any depth:
`count({ x, 2.0 })` is a call over `f32`. Two items of different types are an error, as in any array.

**Where nothing has a type, the call is an error.** `count({ 1.0, 2.0 })` could be over `f32` or
`f64`, and ch2 §11.5 forbids a silent pick. One item written `1.0 as f32` settles it (ADR-0067).

## 2. What it does not reach

**A bare `{...}` for a parameter that is `T` itself stays an error**, even beside an argument that
fixes `T`. Such a literal may be a struct whose fields call functions, and reading it after the other
arguments would check those calls out of the order they run in. A struct literal has a prefix to
write, `Rock{ radius = 1.0 }`, and an array can be bound first.

**The result is not read.** `y: f32 = pick(1.0, 2.0)` does not type its literals from `y`. ch2 §5.8
already refuses to fix an instantiation from an expected type, for a function value.

## 3. Rejected

- **Read the arguments left to right**, so that a literal is typed only by what stands before it.
  `big(x, 1.0)` would work and `big(1.0, x)` would not, for no reason a reader can see.
- **Default a lone literal to `f32` or `i32`.** It is the silent pick ch1 §3.2 forbids.

## 4. The cost

Whether `1.0` is an `f32` or an `f64` can now depend on an argument written after it. It never
depends on more than the call and the generic's signature, so ch2 §5.3 and §11.4 hold.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended.
