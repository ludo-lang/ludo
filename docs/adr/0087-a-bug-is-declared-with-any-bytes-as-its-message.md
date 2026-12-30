---
status: accepted
---

> **Absorbed by [spec ch6 §12.2](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A bug is declared with any bytes as its message

`$.assert` and `$.panic` took a `string`, and only a literal is one
([ADR-0043](0043-a-string-is-a-literal-and-constructed-text-is-bytes.md) §1). So no value could be
in a message, though chapter 6 §12.2.8 refuses `$.assert_equal` because *a comparison an author wants
to see is written into `message`*. The port of mypong found this
([#301](https://github.com/ludo-lang/ludo/issues/301)): it printed the values and then stopped with a
fixed text, which is all that the screen with the fault could show. The driving dev agreed to the
change on 2026-12-28.

## 1. The rule

```ludo
$.assert(condition: bool, message: []u8)
$.panic(message: []u8)
```

`message` is `[]u8`, as every other text that a program hands over is. A literal still fits, because a
`string` widens at a parameter, so no program changes.

## 2. The report has its own copy

A built message is in a buffer of the function that faults, and the report is read later: by the
runner, on the paused screen, after a reload. So the bytes are copied when the fault is raised.

The copy has a fixed room, 512 bytes, so that a fault never needs memory. A message too long is cut as
`format` cuts, at a whole character, and bytes that are no text become U+FFFD as they do there. One
rule then says what both do, and a report is always valid UTF-8. 512 is about six lines of 80 columns.
A cut is not marked: a mark would take room from the message, and a reader sees that it stops.

A zero byte ends the text. A literal with one has always been reported so, and a whole buffer can be
passed without the zeros after its text.

## 3. The message is evaluated each time

It is an ordinary argument, evaluated before the call like any other. To evaluate it only when the
condition is false would make `$.assert` a call unlike all others, whose argument may or may not run.
The cost is that an assert that holds still builds its message. A literal costs nothing, and a program
that asserts in its hottest loop can write `if` and `$.panic`.

## 4. Rejected

- **Keep `string`, and tell authors to print the values first.** The values are then in the terminal,
  and not in the report, on the paused screen or on a web page.
- **A format string and its values as arguments of `$.assert`.** It is a second `format` with its own
  signature, for a buffer that the author already knows how to write.
- **A message of any length.** It would allocate at the moment when memory may be what ran out.

## 5. #24 delta

**Zero.** No token, keyword, production or root name is new.
