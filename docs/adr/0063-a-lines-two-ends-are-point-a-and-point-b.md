---
status: accepted
---

> **Absorbed by [spec ch6 §4.5](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A line's two ends are `point_a` and `point_b`

[#194](https://github.com/ludo-lang/ludo/issues/194).
[ADR-0009](0009-the-drawing-facades-call-spellings.md) gave `LineDesc` the fields `start` and `end`,
and [ADR-0010](0010-paint-and-the-two-verb-drawing-facade.md) repeated them. `end` is a keyword, and
ch1 §2.3 reserves keywords in every position, so this does not parse:

```ludo
screen!.stroke_line({ start = $.vec2(1.0, 1.0), end = $.vec2(2.0, 2.0),
  thickness = 2.0, paint = $.rgb8(1, 2, 3) })
```

The field has no default (ch6 §4.5.8), so it cannot be left out either. No program could call
`$.graphics.stroke_line`. The reference program draws no line, so nothing showed it until the second
game, [#193](https://github.com/ludo-lang/ludo/pull/193). The driving dev chose the rule below on
2026-12-26.

## 1. The rule

```
LineDesc            { point_a: Vec2, point_b: Vec2, thickness: f32 }
```

These are the names `TriangleDesc` already gives its corners. The types, `paint`, `blend` and the
drawing are unchanged. Swapping the two points draws the same line, so the names lose no meaning by
giving no direction.

## 2. Rejected

- **Rename `end` alone**, for example to `finish`. The change is smaller, but the pair would then be a
  word of its own to remember, beside a triangle that already names its points.
- **Allow keywords as field names inside a literal.** It would help any later field with the same
  problem. But `end` closes blocks, so a parser recovering from an unclosed block could no longer
  trust it, and ch1 §2.3 would lose *in every position*.

## 3. #24 delta

**Zero.** Two fields are renamed. There is no new token, keyword, production or root name.

## 4. Amendments this ADR makes

- **[ADR-0009](0009-the-drawing-facades-call-spellings.md)** — `LineDesc`'s `start` and `end` are
  `point_a` and `point_b`.
- **[ADR-0010](0010-paint-and-the-two-verb-drawing-facade.md)** — the same two fields in its copy of
  the descriptor table.
