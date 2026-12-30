---
status: accepted
---

> **Absorbed by [spec ch6 §4.9.12](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A program asks how large an image is

[#340](https://github.com/ludo-lang/ludo/issues/340). A program could declare an image, draw it and slice
it, and not read its size. nekomata's `Sheet` therefore had a `size` that the game wrote beside the file's
name, and counted the sheet's cells from it. When the file was edited and the number was not, a sprite's
number meant another cell, and nothing said so. The host knew the size all along: `slice_image` checks its
region against it. The driving dev agreed to the call below on 2026-12-30.

## 1. One call

```ludo
size := $.graphics.image_size(sheet)
columns := (size.x / 16.0) as usize
```

`$.graphics.image_size(image: Image) -> Vec2`, in the image's own pixels, whatever it is drawn at. It is a
noun, as every call that only reads is ([ADR-0007](0007-the-audio-facade-surface.md) rule 2), and it returns
a `Vec2` because that is what `slice_image`'s region and `create_target_image` take.

## 2. Every image has one

A slice gives its region's size, because it is drawn as an image of that size would be (ch6 §4.9.8.2), and
what takes an image need not know that it was handed a part. An empty slice gives 0 on the side that is
empty. A target image gives the size it was made with. There is no image without a size: a declared one
whose file cannot be read stops the program before it starts (ch5 §8.4).

## 3. An edited file gives the new size

A declared image is the same handle after its file was edited, with another picture behind it (ch5 §8.6).
**The size changes with the picture, at the same frame boundary**, so within one frame the two agree. A slice
keeps its region's size, as it keeps its region. What a program worked out from a size before the edit is
an ordinary number and stays. So nekomata asks at each sprite, and a sheet that grew a row while the game runs
has the new cells at once.

## 4. Rejected

- **A field, `image.size`.** It is shorter. But an `Image` is a handle, no handle has fields, and this one
  would change between frames without anyone writing to it.
- **No call, and the game writes the number.** That is what went wrong.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name. `$.graphics`' functions go from 22 to 23
(ch8 §9.3.1). The total that ch8 gives for the five modules had missed ADR-0094's two, and is put right.

## 6. Amendments this ADR makes

- **[ADR-0009](0009-the-drawing-facades-call-spellings.md)**, *the mandated set*: it gains `image_size`.
