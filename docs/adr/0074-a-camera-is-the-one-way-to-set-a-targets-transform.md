---
status: accepted
---

> **Absorbed by [spec ch6 §4.2](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.
>
> **Amended by [ADR-0094](0094-a-program-draws-into-an-image-that-it-keeps.md):** §1 — set on an
> image's target, a camera has the middle of that image as its default position.

# A camera is the one way to set a target's transform

[ADR-0005](0005-the-drawing-facade-surface.md) gives a draw target a 2D transform, and
[ADR-0013](0013-the-drawing-entry-takes-the-screen-target.md) resets it each frame and names the two
calls that map a point through it. Neither says how a program sets it, and neither does the spec.
Planning the third game, a port of mypong, found this: its screen shake moves the whole picture. The
driving dev chose the rule below on 2026-12-28.

## 1. The rule

```ludo
screen!.set_camera({ position = ship, zoom = 2.0 })   -- the world, around the ship
screen!.set_camera({})                                -- the canvas as it is, for the score
```

`position` is the world point at the centre of the screen, `zoom` is uniform and positive, and
`angle` turns the camera. All three have defaults, and together they are the identity. A call
replaces the camera and never adds to the one before, so there is nothing to undo.

`to_world` and `to_logical` read the camera that is set when they are called.

The exact mapping is ch6 §4.2.9.1. A zoom of zero has no inverse, and a negative one mirrors the
picture, which ch6 §4.1.3 already says buys nothing. Both are bugs, like a NaN.

## 2. Rejected

- **`set_transform({ offset, scale, angle })`.** It is closer to ADR-0005's words, but every game
  that follows something would work out the same offset from the canvas size, the zoom and the point.
- **`translate`, `scale` and `rotate` that add up**, as in LÖVE. Their order matters and is easy to
  get wrong, and each needs undoing before the score is drawn.

## 3. The cost

A scale that differs between x and y, and one that mirrors, cannot be reached. A sprite can still be
stretched by its `size` and mirrored by its two flips.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name: the call is under `$.graphics`.

## 5. Amendments this ADR makes

- **[ADR-0005](0005-the-drawing-facade-surface.md)**: the transform is set by `set_camera`, and its
  scale is uniform and positive.
- **[ADR-0013](0013-the-drawing-entry-takes-the-screen-target.md)** §6 and §8: the camera and the
  two mappings get the call that sets the transform.
