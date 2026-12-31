---
status: accepted
---

> **Absorbed by [spec ch6 §4.9](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument. §2 and §3 are not in it yet: they land with #363 and #364.

# A program reads any image's pixels, and keeps its own pixel images

A palette that the sprites follow ([#358](https://github.com/ludo-lang/ludo/issues/358)) needs the pixels
of a sheet, and a second picture with other colours. `create_pixel_image` and `get_pixels` have been in the
spec since [ADR-0009](0009-the-drawing-facades-call-spellings.md), unbuilt, and they only reach an image
that the program computed. The driving dev chose general calls over a call that recolours on 2026-12-30.
The details of §2 to §4 were chosen in writing this. **Nothing here is built yet**, and chapters 5, 6 and 8
take it in with the change that builds it.

## 1. The calls

```
$.graphics.create_pixel_image(size: Vec2) -> Image        -- in the spec, not built
$.graphics.get_pixels(image: !Image) -> []u32             -- in the spec, not built
$.graphics.read_pixels(image: Image) -> []u32
$.graphics.resize_image(image: !Image, size: Vec2)
$.graphics.decode_image(image: !Image, bytes: []u8) -> !
$.graphics.image_version(image: Image) -> u32
```

**`read_pixels` gives the pixels to look at**, of a declared image, a pixel image, `debug_image`, or a slice of
one. They are the runner's memory, valid until the frame entry returns. It uploads nothing, unlike
`get_pixels`. A target image is a **bug** there, because only the renderer has its pixels.

**`image_version` goes up each time a declared image's file was edited** and the new picture shows (ch5
§8.6). A program that made something of the pixels learns from it that they are old.

## 2. A pixel image is made before the first frame, and changes its size later

It is made and kept as a target image is
([ADR-0094](0094-a-program-draws-into-an-image-that-it-keeps.md) §3): before the first frame only, until the
program ends, with no call to free it. Nothing said how long one lived before.

A sheet can grow a row while the game runs, and a tool looks at one picture after another. So
**`resize_image` gives a pixel image another size**, and leaves it see-through. One image then holds many
pictures over time, and nothing has to be freed. A slice of a pixel image may be kept, as one of a declared
image may, and draws nothing while the picture is too small for it.

## 3. Decoding goes into an image that is there

`decode_image` reads a PNG from bytes **into a pixel image, which takes its size**. If the bytes are no
picture, the image stays as it was and the error is a `DecodeError`.

[ADR-0015](0015-assets-are-declared-not-loaded.md) §5 had it take an allocator and return a new `Image`.
Where that image lives and who frees it was never answered. With §2 the question goes away.

## 4. A pixel is `0xAARRGGBB`

The number has the alpha in its highest byte and is straight, not multiplied. `pixel & 0xffffff` is then the
colour as people write it, `0x1d2b53`. No clause had given an order.

## 5. Rejected

- **One call that recolours an image.** It would be faster where ludo is interpreted, and follow an edited
  file by itself. It does one thing, and the editor would still need to read pixels to find the colours in
  a picture. If starting in a browser turns out too slow, it can still be added.
- **`get_pixels` on a declared image.** It is writable, and a declared image is the file's.
- **A new image at any time.** See ADR-0094 §3.

## 6. The cost

A library that recolours goes through every pixel in ludo. Interpreted, 256 by 256 pixels against 16 colours
took about a quarter of a second on the machine that this was written on. It happens at the start and when a
colour changes, and not in each frame.

## 7. #24 delta

**Zero** grammar tokens and root names. `$.graphics` gains `read_pixels`, `resize_image`, `decode_image` and
`image_version`, and the type `DecodeError`.

## 8. Amendments this ADR makes

- **[ADR-0009](0009-the-drawing-facades-call-spellings.md)**, *images*: a pixel image is made before the
  first frame, can change its size, and its pixels are `0xAARRGGBB`.
- **[ADR-0015](0015-assets-are-declared-not-loaded.md)** §5: `decode_image` decodes into a pixel image and
  takes no allocator.
