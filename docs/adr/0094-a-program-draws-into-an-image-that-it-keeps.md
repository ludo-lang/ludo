---
status: accepted
---

> **Absorbed by [spec ch6 §4.12](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A program draws into an image that it keeps

[#346](https://github.com/ludo-lang/ludo/issues/346). Everything was drawn at the window's own size, so in a
game of small sprites the pixels had two sizes: Rooftops' cat was a picture of 16 by 16, enlarged, among
roofs drawn as finely as the screen. The original draws the whole game small and enlarges it once. The
driving dev compared the two and chose on 2026-12-29: *"for fidelity reasons let's keep the pixel size
even"*. The rules below were settled in two rounds on 2026-12-29 and 2026-12-30. What §5 to §7 say was
found while it was built.

## 1. Two calls

```ludo
persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))

frame(screen: !Target, scratch: !Scratch)
  page: !Target = $.graphics.draw_into(small!)
  page!.fill_rect({ position = $.vec2(10.0, 10.0), size = $.vec2(4.0, 4.0), paint = $.rgb8(255, 0, 77) })
  screen!.fill_sprite({ image = small, position = $.vec2(640.0, 360.0), size = $.vec2(1280.0, 720.0) })
end
```

[ADR-0005](0005-the-drawing-facade-surface.md) kept a place for this, and
[ADR-0013](0013-the-drawing-entry-takes-the-screen-target.md) §3 expected a `Target` that the program makes
and keeps in a `persist`. **What is kept is the `Image`, and the `Target` is asked for in each frame.** So
the rule that no `Target` outlives its frame (ch5 §3.7) has no exception, and a camera or a half-drawn
picture cannot leak from one frame into the next. The parameter list of the frame entry does not grow:
the program can get this target itself.

It is one general thing and no mode. A minimap, a mirror and a picture for a shader to read are the same
two calls.

## 2. When it is empty

**The first `draw_into` of a frame empties it, and another goes on with the same picture.** A forgotten
background then shows as a hole and not as a smear of old frames, and a renderer on a phone need not read
the old picture back. A frame that does not draw into it leaves it as it was, so a picture that seldom
changes is drawn seldom.

## 3. When it is made

**Before the first frame only, and it stays until the program ends.** There is no call to free one, so a
program that made one in each frame would run out of memory after a minute, on the player's machine and not
on the author's. It is a bug that stops the program at the first one. A `persist` keeps it through a
reload, and new code may ask for another.

## 4. Why this does not reopen ADR-0031

[ADR-0031](0031-integer-scaling-loses-to-the-priority-ordering.md) deleted scaling by whole numbers for every
`crisp` program, because the border cost a third of the screen at 1080p. Nothing of that comes back. The
canvas is 1280 by 720, the fit is the same one, and there is no border. A program that wants a small picture
asks for it and enlarges it itself, over the whole canvas if it likes. Where the scale is no whole number
some of its pixels are one device pixel wider than others, which is that program's choice and what nekomata
does too.

It does not reopen *the canvas is a coordinate mapping and not a framebuffer* either (ch5 §9.14). That rule
is about what the runner puts between a program and the screen.

## 5. The camera's default is the middle of the picture

A camera left alone shows a picture as it is, on the screen and in an image. For the screen `position`'s
default is the centre of the canvas, and in a picture of 320 by 180 that would show the wrong corner. So the
default is the middle of what the camera is set on.

A field's default is a value, though, and a `CameraDesc` that a program keeps for later was made without a
target. **So the middle of the picture is what a literal written in the call itself means**, as in
`page!.set_camera({ zoom = 2.0 })`. One that stands on its own has the centre of the canvas, as it always had.
The other ways were worse: `position: ?Vec2` changes the type of a field that programs read, and no default
at all breaks each `set_camera({})`.

## 6. Colours over a see-through part

**They come out as if the same things had been drawn on the screen, one over the other.** The usual way to
draw a half-clear colour into an empty picture, and that picture on the screen, uses the alpha twice and
gives dark edges. An implementation has to keep the picture's colours multiplied by their alpha, or
something that comes to the same. There are 256 steps to a channel, and each thing that is laid down
rounds to one, so a few layers come out within two of them. Forty faint ones over one pixel were seen to be
off by seven. A picture with more bits to a channel would not be, and would take twice the memory and
bandwidth of every game for a case that none has shown.

## 7. What it costs

- **An outline of such an image, or its shape in one colour, needs the picture's pixels**, and only the
  renderer has them. The bootstrap reads them back, once for each time that the picture changed.
- **Below a render scale of 1 the small pixels are blurred with all else**: the player gave up that much of
  the picture, and the scale applies to the screen it is drawn on.
- **Each reload runs top level again**, so an image that a plain top-level binding holds is made again and
  the old one stays. A `persist` is the place for it.

## 8. Rejected

- **A setting for the frame's resolution.** It is smaller for a game that wants just this, and it gives
  nothing else. It also makes the canvas of one program another than that of the next, which
  [ADR-0032](0032-the-canvas-is-fixed-at-1280x720.md) ended.
- **A camera of `zoom = 4.0`**, which stage 1 of nekomata in ludo tried. The sprites are enlarged and the
  shapes are not.
- **Shapes that snap to a grid.** Each call would need the size of the grid, and a turned sprite has no grid
  to snap to.
- **Making and freeing at run time.** It needs an owner and an answer to a slice of a picture that is gone.
  No program has asked for it.

## 9. #24 delta

**Zero.** There is no new token, keyword, production or root name: both calls are under `$.graphics`, whose
functions go from 20 to 22 (ch8 §9.3.1).

## 10. Amendments this ADR makes

- **[ADR-0005](0005-the-drawing-facade-surface.md)**: the shape it reserved for offscreen targets is filled.
- **[ADR-0013](0013-the-drawing-entry-takes-the-screen-target.md)** §3 and §7: a program keeps the image and
  not the target, and a frame may ask for more targets than the one it is given.
- **[ADR-0074](0074-a-camera-is-the-one-way-to-set-a-targets-transform.md)** §1: a camera set on an image has
  the middle of that image as its default position.
