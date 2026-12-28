---
status: accepted
---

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

**The default font is never drawn smaller than one pixel of the window for each of its own.** Text that
would come to less is drawn at exactly that size, eight pixels to a character, on whole pixels. It
grows from its `anchor`, so centred text stays centred and right-aligned text ends where it did.

**A stroke is at least one pixel of the window thick**, on either style.

Everything else stays as it was: larger text, images, and filled shapes. `measure_text` still answers
for the size that the program asked for, because a program cannot see the window.

## 2. Why

Eight rows do not fit in fewer than eight pixels. So small text can be whole, sharp or as small as it
was asked for, and only two of the three. The driving dev chose on 2026-12-28: *keep it crisp and
whole*. ADR-0031 §3 stands as it was: `crisp` is nearest sampling at every scale.

## 3. Rejected

- **Leave it**, and let the program choose a larger font. It cannot see the window, so it would have to
  choose for the smallest one.
- **Draw small text by coverage**, softer and at its own size. It was built and turned down: it is not
  crisp.
- **Light each pixel of the window that a glyph touches.** It is sharp and has every row, but the gaps
  between the rows fill, and an `E` is a block.
- **A smallest window size.** ADR-0036 §6 refused it.

## 4. The cost

In a small window, or at a low render scale, small text takes more room than `measure_text` says. It
can run past a box that was drawn for it, or into the text beside it. A thin stroke is wider than the
program wrote, by less than a pixel.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

ADR-0031 §3 and ADR-0036 §6 are amended: their dropped texels are an image's, and not the default
font's.
