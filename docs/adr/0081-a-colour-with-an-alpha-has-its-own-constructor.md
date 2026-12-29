---
status: accepted
---

> **Absorbed by [spec ch6 §4.3](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A colour with an alpha has its own constructor

[#294](https://github.com/ludo-lang/ludo/issues/294). A `Color` has an alpha (ch6 §4.1.4) and a host
draws it, but `$.rgb8` is always opaque, so no program could write one. Porting mypong found this. Its
shadows, fades and dimmed screens had four ways around it: mixing with the colour that was thought to
be underneath, adding light, stretching a pixel from an image of 256 alphas, and for letters only the
first. Each was wrong somewhere. The driving dev chose the rule below on 2026-12-28.

## 1. The rule

```ludo
screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.graphics.canvas_size,
                    paint = $.rgba8(0, 0, 0, 140) })   -- dims what is drawn so far
```

`$.rgba8(r: u8, g: u8, b: u8, a: u8) -> Color`. The alpha is straight: 0 cannot be seen, and 255 is
`$.rgb8(r, g, b)`. The colour goes wherever a `Color` does.

## 2. Why

It reads as `$.rgb8` does, in a table of colours too, and it is the name an author or an agent already
knows from other languages. All four numbers are of one type, so none of them has a scale of its own.

## 3. Rejected

- **`with_alpha(color, a)`.** It also works on a colour that the program was given, but it reads less
  plainly in a table of colours. Nothing here stops it from coming later.
- **A fourth parameter of `$.rgb8` with a default.** Ch6 §1.1.6 has no optional argument that changes
  what a call means, and the name would no longer say what it takes.
- **An `alpha` field on each descriptor.** It would give a paint two places for one thing.

## 4. The cost

A see-through shape shows what it overlaps. Lines that meet are separate calls, so where their ends
overlap the colour shows twice.

## 5. #24 delta

**One root name**, `$.rgba8`: 32 become 33 (ch8 §9.3.1.3). There is no new token, keyword or
production.

## 6. Amendments this ADR makes

- **[ADR-0004](0004-a-mandated-drawing-facade-over-a-delegated-renderer.md)**, *consequences*:
  `Color` has a third constructor beside `$.rgb8` and `$.rgbf`.
