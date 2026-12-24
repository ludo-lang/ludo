---
status: accepted
---

> **Absorbed by [spec ch2 §4.6](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# A pattern name gets its meaning from its position

[#162](https://github.com/ludo-lang/ludo/issues/162). [#11](https://github.com/ludo-lang/ludo/issues/11)
Q10 let a bare name in a pattern mean two things: a variant if the scrutinee's type declares one with
that name, and a fresh binding otherwise. So a misspelled variant was not an error. It became a
binding that matches everything:

```ludo
match s do
  circle(r) then … end
  pont then … end        -- meant `point`; binds, and catches every variant added later
end
```

Making unreachable arms an error (ch2 §4.5.1) caught it wherever an arm followed. It missed a
misspelling in the last arm and one inside a payload. The driving dev chose the rule below on
2026-12-24.

## 1. The rule

| Written | As a whole arm | Inside a payload or struct field |
|---|---|---|
| `point` | the variant | error: write `Shape.point` |
| `pont` | error: no such variant | binds `pont` |
| `Shape.point` | error: write `point` | the variant |
| `circle(r)` | the variant, binds `r` | the variant, binds `r` |
| `Shape.circle(r)` | error: write `circle(r)` | error: write `circle(r)` |
| `none` | the variant | error: bind the value and match it on its own |
| `_` | catch-all | ignores the value |

**The place decides what a bare name is, and the type only decides whether it is right.** A whole arm
is where variants are listed, so a bare name there is a variant. A payload is where values are taken
out, so a bare name there is a binding.

A binding may not have the name of a variant of the type at that place. Without that, `on(point)`
would bind silently, which is the first mistake a reader of the old rule makes.

What a program loses is the named catch-all, `other then`. An arm that needs the value uses the
scrutinee's name, given before the `match` if it had none.

## 2. Rejected

- **A marker on every binding**, as `circle(let r)`. It closes every case, §3's included. It also
  charges the most common pattern in the language for the rarest mistake, and changes every payload
  pattern already written.
- **`none` allowed inside a payload**, because it is unqualified everywhere else. Then `on(none)` is
  correct and `on(nonee)` binds: the correct spelling is one letter from the silent one, which is the
  hole this closes. A second `match` costs a few lines in a rare case.
- **The qualified form allowed everywhere.** Every arm would have two spellings, and `circle(r)` is
  not ambiguous. The cost is that `on(Shape.point)` and `on(circle(r))` look unlike each other.
- **An error for a binding one letter from a variant's name.** A heuristic the spec would have to
  define, and it refuses correct programs.

## 3. What it does not catch

`on(pont)` still binds. Its author has both misspelled the variant and left out the type that is
required there. The unmisspelled `on(point)` is an error, so nobody learns the form that fails
silently. `on(nonee)` is the same case. This is accepted, and ch2 §4.5.3 and ch8 §13.5 record it.

## 4. #24 delta

**Zero.** `Shape.point` reuses `.`. There is one new production, `QualifiedPattern`, and no new token,
keyword or operator. ch1 §13.9.1's register is untouched.

## 5. Stamps

No ADR is changed. The rule reverses part of #11 Q10, which is an issue and cannot carry a stamp, so
[`SOURCES.md`](SOURCES.md) records it.
