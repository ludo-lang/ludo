---
status: accepted
---

> **Absorbed by [spec ch2 §7.1.1](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# A function type records its parameters' marks, and never converts

[#177](https://github.com/ludo-lang/ludo/issues/177) found that calling through a function value
writes through a view that was lent to be read:

```ludo
fn zero(xs: ![]i32)
  xs![0] = 0
end
fn f(xs: []i32)
  g := zero
  g(xs)
end
```

A direct `zero(xs)` is refused, because the declaration says its parameter is a `!` one. `g` has
only a type to say so, and the type was `fn([]i32)`. Three things followed, and one cause gives all
of them:

- **An unmarked call wrote.** The program above was accepted, and changed the caller's array.
- **A marked call was refused** where the parameter is a container: `g(xs!)` with a `!List[i32]`
  read as moving the list out of a place the function only borrows.
- **An `impl` could drop the mark.** Chapter 2 §6.7.3 matches a function to an interface member by
  signature, so `fill(v: Rock, out: ![]i32)` discharged `fill(v: T, out: []i32)`, and the generic
  wrote through its caller's read-only view.

The driving dev chose the rule below on 2026-12-24.

## 1. The rule

**Which parameters are marked `!` is part of a function type.** `fn(![]i32)` and `fn([]i32)` are two
types. A call through a function value takes a mark exactly where a direct call does, and the same
kills follow from it (chapter 3 §7.3).

**Neither converts to the other**, as no two function types do. An `impl` and the blessed `fn` rule
(chapter 2 §6.5) compare signatures, so they compare marks.

```ludo
fn hurt(r: !Rock)
  r!.hp -= 1
end
fn each(xs: ![]Rock, act: fn(!Rock))
  for i in 0..<xs.len do
    act(xs![i])
  end
end
-- each(rocks!, hurt)
```

## 2. `!T` is still not a type

The mark belongs to the function type, beside its parameters' types, and not to a parameter's type.
`!T` and `T` stay one type (chapter 2 §12.1), and there is still no `[]!T`. Chapter 2 §12.3 said no
conversion question arises from `!`. One does, once a function has a type, and the answer is that
there is no conversion.

## 3. What was rejected

- **A function with a `!` parameter has no value.** It needs less of a checker, though `impl` still
  has to compare marks. It takes every such function from every higher-order call: a callback that
  writes would need an interface, an `impl` and a struct, and the case ADR-0017 §3 exists to make
  cheap is the bare function name.
- **An unmarked function also fits a marked parameter.** It reads as harmless, since the callee only
  asks for less. It is not, for a container: `fn(List[T])` takes the list away and `fn(!List[T])`
  borrows it, so the conversion moves a list its caller still names. Excepting move-only types makes
  a rule with a boundary to learn, and a struct passed by value and one passed in place are different
  calls, so the value would no longer be a plain function pointer (ADR-0017 §1).
- **`!T` as a type of its own.** It reverses chapter 2 §12.1 and brings back every question §12.3
  declines.

## 4. The cost

A function that only reads does not fit a `fn(!T)` parameter. Its author marks the parameter, or
writes a named function that calls it. The one-way conversion can be added later without breaking a
program written to this rule.

## 5. #24 delta

**None.** `FnType` holds a `TypeList`, whose items are `TypeExpr`, so `fn(!T)` always parsed. No
keyword, operator or production is added.

## 6. Amendments, and stamps this ADR owes

- **ADR-0017** — §2's type says which parameters are marked, and §3's *matches exactly* includes the
  marks.

#11 Q3, the source of chapter 2 §12.3, is an issue and takes no stamp; its row in
[`SOURCES.md`](SOURCES.md) names this ADR.
