---
status: accepted
---

> **Amended by [ADR-0102](0102-monogram-is-the-default-font-and-text-is-drawn-in-whole-pixels.md):** §1's
> two smaller drawings are gone. Text is whole at every size, with one drawing. What §1 says of strokes stands.

> **Absorbed by [spec ch6 §4.6.1.1, §4.8.6.2](../spec/06-stdlib.md):** the chapter is normative; this
> ADR keeps the argument.

# Small text and thin strokes are drawn whole

[#257](https://github.com/ludo-lang/ludo/issues/257). In a window smaller than the canvas, or at a
render scale below 1, letters of an 8-unit text lost rows of their pixels, and a thin line could be
missing. The program had done nothing wrong, and it cannot know: the window is the player's.

The cause is a rule, not a fault in the host. A pixel is drawn when its centre is covered. When a
pixel of the font is smaller than one of the window's, some of them have no centre in them.
[ADR-0036](0036-the-window-opens-maximal-and-belongs-to-the-player.md) §6 named that cost for pixel
art and accepted it as one of looks. For text it is one of reading: an `E` without its middle row is a
`C`.

## 1. The rule

**The default font has two smaller drawings of the same glyphs**: one for six pixels to a character and
one for five. Text that comes to fewer than eight pixels of the window to a character is drawn with
the largest that fits, pixel for pixel. **Each character stays where `measure_text` has it**, so the
text fits the box that the program made for it.

**Under five pixels to a character, text is drawn at five**, and grows from its `anchor`.

**A stroke is at least one pixel of the window thick**, on either style.

Everything else stays as it was: larger text, images, and filled shapes.

## 2. Why

Eight rows do not fit in seven pixels, so one drawing cannot be whole, sharp and in its place. A letter
that is drawn for six pixels can. The driving dev asked for all three on 2026-12-28: *keep it crisp
and whole*, and then no text that outgrows its box. ADR-0031 §3 stands as it was: `crisp` is nearest
sampling at every scale.

The floor is at five because an `E` has three bars and two gaps.

## 3. Rejected

- **Leave it**, and let the program choose a larger font. It cannot see the window, so it would have to
  choose for the smallest one.
- **Draw small text by coverage**, softer and at its own size. It was built and turned down: it is not
  crisp.
- **Never draw a character under eight pixels.** It was built and turned down: in the reference program
  the score ran over the edge of its box.
- **Light each pixel of the window that a glyph touches.** It is sharp and has every row, but the gaps
  between the rows fill, and an `E` is a block.
- **A smallest window size.** ADR-0036 §6 refused it.

## 4. The cost

The font is three tables, and a glyph that is added is drawn three times. The small letters are
thinner, so text changes its look as a window shrinks past eight and six pixels. Under five pixels to
a character, text takes more room than `measure_text` says. A thin stroke is wider than the program
wrote, by less than a pixel.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

ADR-0031 §3 and ADR-0036 §6 are amended: their dropped texels are an image's, and not the default
font's.
