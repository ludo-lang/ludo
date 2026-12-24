---
status: accepted
---

> **Absorbed by [spec ch3 §3.3.1](../spec/03-memory.md):** the chapter is normative; this ADR
> keeps the argument.

# A type parameter never stands for a container

[#176](https://github.com/ludo-lang/ludo/issues/176), found while building
[#145](https://github.com/ludo-lang/ludo/issues/145). A generic body is checked once, for any `T`
(ch2 §5.2), and nothing in a signature says whether `T` moves (ch3 §3.3). So this program was
accepted, and left one list with two owners:

```ludo
fn dup[T](x: T) -> T, T
  return x, x
end
fn f(l: List[i32]) -> List[i32], List[i32]
  dup(l)
end
```

`first[T](xs: []T) -> ?T` over a list of lists did the same, and so did `xs[0]` returned as a `T`.
ch3 §3.1 says a container is not copyable, and written out for `List[i32]` each of these is an
error. The driving dev chose the rule below on 2026-12-24.

## 1. The rule

**A type argument of a generic function is never move-only.** A container, or a struct, enum,
array or `?T` that holds one, is refused at the call, and the error names the type and the field
that makes it move.

The body may therefore copy a `T` freely, which is what `first` and `best` in the reference program
already do. Neither changes, and there is no marker to write.

This is the shape ch3 §6.3.3 already has for a view: the call is refused from the type arguments and
the signature, and the body is never read. ch2 §5.2 and §5.3 stand as written. The error appears at
the call, but it is an error of the call and not one deferred from the body.

It reaches generic **functions** only. `List[List[i32]]` stays legal, because the operations of a
mandated container are the language's own and each says what it moves (ch3 §11.13.2).

## 2. What it costs

- **A generic that only passes a `T` through refuses a list**, although it would be sound: `id(l)`,
  or `count(xs)` over a `List[List[i32]]`.
- **A struct with a `List` field cannot use a generic function.** `best(entities)` is refused if an
  entity holds a list. ADR-0017 §1's `sort[T, C]` inherits this. The program writes the function for
  the one type, or keeps the list outside the struct.

The loss is smaller than it looks. Only an owner moves a container out (ch3 §3.1.1), so a body that
treated `T` as move-only could take nothing out of a `[]T` or a `!T`: `swap` over two lists is an
error today even when written for `List[i32]`. What a more permissive rule would add is mostly
functions that hand a value through or never read it.

## 3. Rejected

- **Every `T` is move-only in the body.** `first`, `best` and `swap` cannot be written at all, for
  any type. It charges every generic for the one that is handed a container.
- **The signature marks a `T` that copies**, as a keyword or as a language-known `Copy[T]`
  constraint. Sound, and the constraint form costs no grammar. But `first` becomes
  `first[T: Copy[T]]`, so the first generic a beginner writes needs a concept Lua does not have, and
  §2's last paragraph says how little it buys.
- **Check the body again for each instance.** Reverses ch2 §5.2 and §5.3, puts the error inside a
  body its reader did not write, and makes the oracle monomorphise
  ([#22](https://github.com/ludo-lang/ludo/issues/22)).
- **Infer from the body whether it copies `T`.** Refuses exactly the unsound calls, but then an edit
  to a body breaks callers whose signature did not change. ch2 §5.3 exists to prevent that.

## 4. The door stays open

An opt-in for a `T` that may move would accept programs this rule refuses and refuse none it
accepts, so it can be added when a real program needs it. The reverse is not true: a rule that
starts permissive cannot be tightened without breaking callers.

## 5. #24 delta

**Zero.** No token, no production, no prelude name. ch1 §13.9.1's register is untouched.

## 6. Stamps

No ADR is changed. ADR-0017 §1's `sort` signature stands, with the reach §2 gives it.
[#11](https://github.com/ludo-lang/ludo/issues/11) Q11's one check per body stands too. The rule
extends [#15](https://github.com/ludo-lang/ludo/issues/15) Q14 and Q20, which an issue cannot carry
a stamp for, so [`SOURCES.md`](SOURCES.md) records it.
