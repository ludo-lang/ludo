---
status: accepted
---

> **Absorbed by [spec ch2 §16.2.1](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# An enum without a payload has `==` and `!=`

[#196](https://github.com/ludo-lang/ludo/issues/196). Chapter 2 §16.2 defines comparison on the
primitive types and on `distinct numeric` types, and says nothing of an enum. So asking whether a
value is one variant took a whole `match`:

```ludo
fn is_over(p: Phase) -> bool
  match p do
    over then
      return true
    end
    _ then
      return false
    end
  end
end
```

The second game, [#193](https://github.com/ludo-lang/ludo/pull/193), found it. The driving dev chose
the rule below on 2026-12-26.

## 1. The rule

`==` and `!=` are defined on an enum whose variants all have no payload. Two values are equal when
they are the same variant.

```ludo
return if p == Phase.over
```

On an enum where any variant has a payload, both are a compile error, even when the variant compared
has none. No enum has `<`, `<=`, `>` or `>=`: the order of the declaration carries no meaning.

Three things follow from rules the spec already has:

- **An enum the standard library declares is an enum**, so `$.graphics.Blend` compares too.
- **A `distinct` type over an enum compares as the enum does.** ch2 §3.1 keeps the comparison the
  base has and adds none.
- **An element supports `==` in ch3 §13.1 when its type does.** A struct that holds an enum without a
  payload keeps its `==`, and one that holds an enum with a payload has none.

`?T` is unchanged. It is a sum type with a payload, and ch2 §9.9 already declines to test absence
without binding.

## 2. Rejected

- **A test for one variant, such as `phase is dying`.** It would work with payloads too. It costs a
  keyword (ch1 §13), and it reads a variant while dropping what the variant carries.
- **`match` only, said outright.** A variant added later is then never missed, because each question
  is exhaustive. The price is several lines for every question.
- **`==` on every enum, comparing the payloads as well.** `shot == Shot.flying(at)` would compare
  floats inside a sum type, and a payload that has no `==` would make the rule depend on each
  variant's contents.

## 3. The cost

`p == Phase.over` is not exhaustive. A variant added later makes it false without a word from the
compiler, where a `match` with no `_` would stop the build. A program that must decide every variant
still writes the `match`.

Giving one variant a payload also breaks every `==` on that enum. Each one is a compile error that
names the variant, so none changes meaning silently.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

No ADR is amended. [#11](https://github.com/ludo-lang/ludo/issues/11) Q10 let only `match` read a
variant; an issue cannot be stamped, so its row in [`SOURCES.md`](SOURCES.md) says so.
