---
status: accepted
---

> **Absorbed by [spec ch6 §4.8.6](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# monogram is the default font, and text is drawn in whole pixels

[#404](https://github.com/ludo-lang/ludo/issues/404) and [#405](https://github.com/ludo-lang/ludo/issues/405).
The driving dev tried the animation editor of nekomata on 2027-01-02, in a window of 1.5 times the canvas
and in one of 0.86 times, and found its text uneven and barely readable.

[ADR-0079](0079-small-text-and-thin-strokes-are-drawn-whole.md) had mended text under eight pixels to a
character. Above eight the font still followed the window's scale, so some rows and columns of a letter were
one pixel thick and others two. The program cannot know: the window is the player's.

## 1. The font

**monogram, by datagoblin, is the default font**, in every ludo program. It is CC0, and it is the font of
nekomata's own tools. The source is its extended version, as nekomata places it in a line. It has every
character that `ludo-8x8` had but the soft hyphen, which draws as the hyphen.

**`font_size` is the height of a line.** The font has 12 pixels to a line and 6 from one character to the
next. So a character advances by half of `font_size`, and a pixel of the font is one of the canvas at 12.

## 2. Whole pixels at every size

**Each pixel of the font is `n` by `n` device pixels**, with the same whole `n` for all of a text. `n` is
the whole number nearest to the size that was asked for, if the five columns of a letter, and half of
the column after them, then still fit in what the character advances, and at least 1. **Each character stays where `measure_text` has it**, to the
nearest device pixel.

**Under five device pixels to a character, `n` is 1**, and text grows from its `anchor`.

The two smaller drawings of ADR-0079 are gone: one drawing is whole at every size.

## 3. Rejected

- **The nearest whole number alone.** In a window of 1.5 times the canvas, letters ran into each other at
  some sizes.
- **The nearest that a letter's five columns alone fit**, with no room kept after them. It was built. In a
  window of 1100 by 734 the letters of invaders touched, and the driving dev asked for more space. Keeping
  half a column costs the larger size where a character advances by 10 to 11, 15 to 16.5, 21 to 22 or
  27 to 27.5 device pixels: text at 24 in that window has an `n` of 1, and not 2.
- **The largest whole number that fits**, which the tickets asked for. It was built. At 60 on an unscaled
  canvas a letter then takes all of its room, the letters of a word join, and they stand a fifth higher than
  their line. It and the rule of §2 part from 10 device pixels to a character: on an unscaled canvas
  at 20, 21, 30 to 32, 40 to 43, 50 to 54, and from 60 on at most sizes. Below 10 they agree. The
  driving dev saw both on 2027-01-02, and chose the nearest.
- **Another drawing of `ludo-8x8` for about 12 pixels.** It would have to be drawn for each size between.
- **A font that the program brings.** It is a larger piece of work, and would have left ludo's own as it was.
- **Letting a program see the window.** [ADR-0036](0036-the-window-opens-maximal-and-belongs-to-the-player.md)
  refused it.
- **`font_size` as a letter's width**, so that programs could stay as they were. Every other font is named by
  its height.

## 4. The cost

- **Every program's text changes.** At the same `font_size` it is half as wide.
- **Text that grows slowly goes from one size to the next in steps**, as under a camera's `zoom`.
- **Between two whole numbers the letters keep their size and the space between them grows.** Text at 12 is
  small and widely spaced in a window of 1.5 times the canvas.
- Under 5.5 device pixels to a character letters may touch. `Ð` and `ð` are wider than five columns, so they
  may touch a neighbour sooner.
- At an angle other than a quarter turn a row of a letter may still be left out, as before.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

- **[ADR-0079](0079-small-text-and-thin-strokes-are-drawn-whole.md)** §1: the smaller drawings go, and the rule
  holds at every size. Its rule for strokes stands.
- **[ADR-0031](0031-integer-scaling-loses-to-the-priority-ordering.md)** §3 and
  **[ADR-0036](0036-the-window-opens-maximal-and-belongs-to-the-player.md)** §6: why the default font drops no
  texel is now that each of its pixels is a whole number of device pixels.
