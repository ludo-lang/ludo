---
status: accepted
---

> **Absorbed by [spec ch2 §17.2.2](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

> **Absorbed by [spec ch4 §12.2.2](../spec/04-modules.md):** the chapter is normative; this ADR
> keeps the argument — what folds is transcribed there.

# A string is read as its bytes are

[ADR-0043](0043-a-string-is-a-literal-and-constructed-text-is-bytes.md) made a `string` a view of
bytes that widens to `[]u8` as an argument, and no clause said whether `text.len` or `text[i]` may be
written on the `string` itself. The bootstrap left both pending. The port of mypong met this in its
songs, which are text with one character for each step of a bar
([#302](https://github.com/ludo-lang/ludo/issues/302)): the text had to go through a function with a
`[]u8` parameter before a byte of it could be read. The driving dev agreed to the rule on 2026-12-28.

## 1. The rule

```ludo
bar: string = "x..é"

bar.len         -- 5: `é` is two bytes
bar[0]          -- 120, a u8
bar[1..<3]      -- a []u8
```

`.len`, `[i]` and `[a..<b]` mean on a `string` what they mean on the `[]u8` it widens to. They count
**bytes and never characters**. `.len` leaves out the hidden NUL, and an index or a slice past the end
is the fault it is on a slice.

**A slice of a `string` is a `[]u8`.** Only a literal is a `string`, and a part of one is no literal:
it has no NUL after it. The slice derives from the constant blob, so no mark kills it and a function
may return it. It is still a view, so nothing stores it.

**Nothing writes to a `string`'s bytes**, with a mark or without. A `!string` is a place that another
literal can be put in, and the mark reaches no further.

## 2. What folds

`.len` and `[i]` fold in a constant, on a constant `string`, on one inside a constant and on a literal
as it is written: `[NAME.len]u8`. The text is known whole, and [ADR-0065](0065-a-constant-may-hold-an-array-or-a-struct-literal.md)
§2 already folds both on a constant array. An index past the end fails the build. A slice is a view, so
it does not fold.

## 3. What this reverses

[#15](https://github.com/ludo-lang/ludo/issues/15) Q11 called strings *not an indexable aggregate*.
ADR-0043 replaced that ticket's string rule and did not say whether this part of it stood. The reason
for it was that an index which looks like the *n*-th character and is a byte misleads. That danger is
already in the language: `[]u8` is what all other text is, and it has an index. Refusing one on a
literal alone protects nobody, and sends a reader through a function that does nothing.

## 4. Rejected

- **A literal for one byte as well, such as `b'x'`.** It changes the grammar for one program so far. A
  named constant says the same.
- **`for` over a `string`.** `for c in text.chars()` reads characters, and a loop over bytes that
  looks the same would hide which of the two it is.
- **A slice that is a `string`.** ADR-0043 §7 promises a NUL after every `string`, and a slice has none.
- **Leave it, and say that a `string` is read through a parameter.** It would be a rule to learn with
  no reason behind it.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

- **[ADR-0043](0043-a-string-is-a-literal-and-constructed-text-is-bytes.md)** §2: a `string` has the
  length, the items and the slices of its bytes without widening first.
- **[ADR-0065](0065-a-constant-may-hold-an-array-or-a-struct-literal.md)** §2: the reads that fold
  include a string's length and its bytes.

#15 is an issue and takes no stamp; `SOURCES.md` records the change.
