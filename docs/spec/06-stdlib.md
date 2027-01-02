# Chapter 6 — The standard library

## 0. About this chapter

**0.1** This chapter is **normative**. It states the rules a conforming
implementation MUST follow, and nothing else. Rationale lives in the ADR or
issue each clause cites; where a reader wants to know *why*, the citation is the
answer and this chapter does not repeat it. (ADR-0044 §5.)

**0.2** The key words MUST, MUST NOT, SHALL, SHOULD and MAY are used in their
RFC 2119 sense. Where this chapter says a construct is a **compile error**, a
conforming implementation MUST reject the program and MUST report the error
under chapter 7's envelope (ADR-0018).

**0.3** This chapter owns **every name under `$.`** ([#99](https://github.com/ludo-lang/ludo/issues/99)):
the five facade modules `$.graphics`, `$.audio`, `$.input`, `$.video` and
`$.storage`; the blessed math set and the shipped quantity types; the naming
rules and case conventions the whole reserved root obeys; the
forwarding-function guarantee; the shader-ludo dialect and the `extern shader`
declaration; and the platform-layer shapes that reach back into the mandated
contract.

**0.4** This chapter does not own the **spelling** of any form named here
(chapter 1, with [`grammar.ebnf`](grammar.ebnf) the authority on syntax); the
**typing** of the operators §3.6 admits (chapter 2 §16.1); `#align(n)` **as a
mechanism** (chapter 3 §8.3) — §3.8 states only which blessed types carry which
alignment; **`$.` as a module root**, its two privileges and its resolution path
(chapter 4 §9); the **entry file, the frame entry, `persist`, reload, the fixed
canvas and the fit** (chapter 5); the **diagnostic envelope** (chapter 7); or
**conformance rungs, claimant obligations and the #24 count** (chapter 8). Where
a clause reaches one of them, it names the routing.

**0.5** Every clause cites its source. A clause with no citation is a defect.

**0.6 Two clauses of ADR-0016 are transcribed elsewhere and cited, not restated
here** ([#99](https://github.com/ludo-lang/ludo/issues/99)). ADR-0016 §3's
operator rule is a typing rule and lives at **chapter 2 §16.1**; §6's SIMD and
float-evaluation halves are conformance obligations and live in **chapter 8**,
with the language-level float rule at **chapter 2 §2.5**. §3.6 and §3.9 below
name them and point.

**0.7 The reserved root is `$.`, and this chapter is its whole contents.**
Chapter 4 §9 establishes that `$.` is an ordinary module set privileged in
exactly two ways — the root name is reserved, and it is in scope with no `use`.
Nothing in this chapter re-privileges it. (ADR-0014 §4; ch4 §9.1–§9.2.)

**0.7.1 The claim of §0.7 is discharged by §12, which enumerates the root.**
Until [#119](https://github.com/ludo-lang/ludo/issues/119) this chapter asserted
completeness and did not deliver it: `$.assert` and `$.panic` were placed in the
root by chapter 2 §8.5 and spelled nowhere, §3.2's integer vectors had no
constructor spellings, and whether a blessed type is itself a root name was
unstated. §12 spells all three and closes chapter 8 §11.1's marked gap. A reader
checking §0.7 reads §12, not this chapter's facade sections alone.
([#119](https://github.com/ludo-lang/ludo/issues/119).)

---

## 1. How everything under `$.` is named

**1.1** The following six rules bind **every** name under `$.`, in this chapter
and in any future addition to the root. (ADR-0007, *the naming rules*.)

**1.1.1** **One module per facade area** under the reserved `$.` root.
(ADR-0007 rule 1.)

**1.1.2** **Verb-first for actions, bare noun for values**: `play`, `stop`,
`push`, `cursor`, `sample_rate`. (ADR-0007 rule 2.)

**1.1.3** **`snake_case`** for functions. (ADR-0007 rule 3.)

**1.1.4** **No abbreviations at all** — `frequency`, `amplitude`, `resonance`,
never `freq`, `amp`, `res`. (ADR-0007 rule 4; #4.)

**1.1.5** **A descriptor struct is the single argument** for any call with more
than two parameters, written as a named-field literal with field defaults
(ch3 §5.6). (ADR-0007 rule 5.)

**1.1.6** **No overloads.** An operation with a variant gets a second name,
never an optional argument that changes meaning. (ADR-0007 rule 6; #5
criterion 3.)

**1.2** Rule §1.1.6 is what makes `stop` two calls: `$.audio.stop(v)` and
`$.audio.stop_all()`. (ADR-0007, *the naming rules*.)

**1.3** **Types are `PascalCase`** (`SpriteDesc`, `TextMetrics`). **Enum members
are `snake_case`** — they are values, so rule §1.1.2's bare-noun half governs
them. `SCREAMING_CASE` does not appear anywhere under `$.`. (ADR-0009, *case
conventions*.)

**1.4 Root names are constructors for blessed types; modules are facade areas.**
`$.rgb8`, `$.rgba8`, `$.rgbf` and `$.vec3` sit at the root and are not violations of
§1.1.1, because a `Color` or a `Vec3` is used by code that never draws.
(ADR-0009, *the module is `$.graphics`*; ADR-0004; #15.)

**1.5** A facade area is named by an **area noun**, never a verb: the module is
`$.graphics`, not `$.draw`, because a verb module stutters against §1.1.2's
verb-first calls. (ADR-0009, *the module is `$.graphics`*.)

**1.6** Enum types belong to the module of their area rather than to the root:
`Style` and `Blend` live in `$.graphics`, because §1.1.1's one-module-per-area
covers types as well as functions. (ADR-0009, *case conventions*.)

**1.7** UFCS (ch2) applies to every `$.` free function whose first parameter is
the value being operated on, so `target.fill_rect({...})` and
`save1.write(bytes)` are the same functions as their qualified spellings. There
is no second name and no overload. The spec teaches the qualified spelling.
(ADR-0009, *the target arrives at the frame entry*; ADR-0026 §4.)

**1.8 `int` in a signature of this chapter is `i32`.** Chapter 2 has no type of
that name (ch2 §2.1). It stands in `player: int = 0` (§6.3, §6.4.4), in the
sample rate (§5.2.1) and wherever else a block prints it. A parameter a block
prints with `= value` may be left out of a call, last ones first. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

---

## 2. The forwarding-function guarantee

**2.1** The mandated facades are verbose by construction (§1.1.4, §1.1.5,
§1.1.6), and **the user is expected to wrap them**. That intent is rationale and
binds no implementation. (ADR-0012 §1.)

**2.2** A **forwarding function** is a function whose body is a single call
expression, with no captures. This is a structural predicate, decidable by
inspection. (ADR-0012 §2.)

**2.3** A conforming implementation **MUST NOT emit a call to a forwarding
function**. (ADR-0012 §2.)

**2.4** §2.3 is stated structurally — *no call to a forwarding function appears
in the emitted program* — and is checked by inspecting the emitted program, never
by timing. (ADR-0012 §3.)

**2.5** §2.3 is a property of **functions**, not of facades, and applies
identically to `$.graphics`, `$.audio`, `$.input`, `$.video` and `$.storage`.
(ADR-0012 §8.)

**2.6** §2.3 is **the spec's one constraint on how an implementation compiles**.
No other clause of this specification prescribes a compilation strategy.
(ADR-0012 §2; restored by ADR-0034 §5 after ADR-0022 §4's withdrawal.)

**2.7** There is **no inline marker**. (ADR-0012 §2.)

**2.8** A wrapper is **never blessed into the reserved root**. An implementation
MUST NOT add a second spelling for an entity `$.` already names. Where a wrapper
turns out to be universal, the repair is to change the facade call and record
the delta against #24, not to add an alias. (ADR-0012 §4; #5.)

**2.9** This project publishes **no wrapper library**, not even blessed by
reference, and **forbids no one else's**. A third-party wrapper package is an
opt-in dependency and is not shared vocabulary; #24's companion count is
unaffected by wrappers of either kind, because the count measures the reserved
root. (ADR-0012 §5.)

---

## 3. The blessed math set

**3.1** The blessed math types are **concrete `f32` types**. There is no element
type parameter: no `Vec2[T]`, no `Vec2[Radians]`. (ADR-0016 §1.)

**3.2** The set ships at **2, 3 and 4 components; matrices square; float and
integer vectors**:

```
$.vec2  $.vec3  $.vec4        f32 components
$.mat2  $.mat3  $.mat4        square, f32
$.ivec2 $.ivec3 $.ivec4       i32 components (§12.3)
```

(ADR-0016 §2.) ADR-0016 §2 ships the integer widths and never spelled them;
**§12.3 authors the three spellings and fixes the component type as `i32`**
([#119](https://github.com/ludo-lang/ludo/issues/119)).

**3.3** **`mat2` ships** even though `mat3` subsumes it, because *2/3/4 across
the board* is one rule with no exception. (ADR-0016 §2.)

**3.4** **Non-square matrices and quaternions are not in the set.** (ADR-0016
§2.)

**3.5** Each math type has a **positional constructor** — `$.vec3(1, 2, 0)` —
because struct literals are named-field only (ch3 §5.6). (ADR-0016 §7; #15.)

**3.6 The arithmetic operators on the blessed math types are chapter 2's rule.**
`a + b`, `a - b`, `v * 2.0` and `m * v` are admitted on the blessed types and on
no user type; `+` and `-` are elementwise on matching types; `*` is
vector-scalar, matrix-scalar, matrix-vector and matrix-matrix; **there is no `/`
between two vectors and no elementwise `*` between two vectors**, both of which
are spelled as named functions. The rule is transcribed at **chapter 2 §16.1**
and is not restated here. (ADR-0016 §3; #99.)

**3.7 The shipped quantity types are `Radians`, `Seconds` and `SampleFrames`.**
`Color` is a `distinct` type from #28, whose channels can be read (§4.3.7.3). Each shipped quantity
appears in a `$.` return type; a quantity the stdlib would define and never use
does not ship. **`PxPerSec`, `PxPerTick` and `Ticks` are not in the set.**
(ADR-0016 §4.) **Each shipped quantity is a root name in its own right**, and so
is `Color`; their spellings and the rule that governs a type's spelling under
`$.` are §12.4's ([#119](https://github.com/ludo-lang/ludo/issues/119); ADR-0016
§9, which counts them).

**3.7.1 `Seconds` is a `distinct` `f64`, `Radians` a `distinct` `f32` and
`SampleFrames` a `distinct` `u64`.** ADR-0016 names the three and gives none a
width, and a `distinct` type has a base (ch2 §3.1). `Seconds` is wide because
`$.time.now` counts from the program's start: an `f32` of seconds steps by 4 ms
after nine hours and by 8 ms after eighteen, half a frame, and no error reports
it. `Radians` is what the `f32` math set takes, and wraps. `SampleFrames` counts
up from zero and is never negative. A program that wants an `f32` of seconds
casts twice, `t as f64 as f32`, and the loss is visible. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**3.8 Alignment is specified on the blessed types**, by the type-level
`#align(n)` mechanism chapter 3 §8.3 owns. `vec4` is **16-byte aligned by
declaration**, not by an implementation's good luck. An implementation MUST NOT
give a blessed math type an alignment other than the one its declaration states.
(ADR-0016 §6 clause 1; #25.)

**3.9 The remaining two halves of ADR-0016 §6 are chapter 8's.** A conforming
implementation is **not required to lower operations on the blessed math types
to SIMD instructions**; and **float evaluation is exactly as written** — no
reassociation, no implicit FMA contraction, no fast-math, in any mode. The first
is a conformance non-obligation and the second a determinism obligation; both are
transcribed in chapter 8, with the language-level statement of the float rule at
chapter 2 §2.5. The batch shape they rely on is `[]T` views (ch3 §6.1) and needs
no clause here. (ADR-0016 §6 clauses 2–3; #99.)

**3.10** The standard library ships **no batch functions** — no
`$.math.add_all`-shaped surface. The batch shape is ordinary functions over
`[]T`. (ADR-0016 §7.)

**3.11** The `distinct numeric` unit discipline **stops at scalars**: a `vec2`
carries no unit, so a velocity is unprotected. This is a stated forfeit, not an
omission. (ADR-0016 §1.)

---

## 4. `$.graphics`

### 4.1 Coordinates, colour and alpha

**4.1.1** The coordinate system is **top-left origin, Y-down**, and is **not
configurable**. There is no origin mode. (ADR-0005, *coordinate system*.)

**4.1.2** Centre-origin is reached by the target's transform (§4.2.4) —
mathematically `translate(w/2, h/2)`, which is
`screen!.set_camera({ position = $.vec2(0, 0) })` (§4.2.9). An implementation MUST NOT provide a global
origin mode of any kind. (ADR-0005, *coordinate system*.)

**4.1.3** A transform does not buy Y-up: a negative Y scale flips a sprite's
texture coordinates with the quad. Handedness is frozen by §4.1.1. (ADR-0005,
*coordinate system*.)

**4.1.4** Colour is **straight (non-premultiplied) alpha, in sRGB**. (ADR-0005,
*colour and alpha*.)

**4.1.5** A web backend MUST configure an **opaque presentation surface**, so the
page never composites the program's alpha. (ADR-0005, *colour and alpha*.)

**4.1.6** A web backend MUST **decode images itself and upload raw bytes**, and
MUST NOT route image upload through the browser's image pipeline. (ADR-0005,
*colour and alpha*.)

**4.1.7** **`copyExternalImageToTexture` is forbidden.** It is the only WebGPU
upload path whose output bytes are not a function of its input bytes alone.
(ADR-0022 §5.)

### 4.2 The draw target

**4.2.1** `Target` is an **opaque value, passed and never ambient**. The type is
named `Target` — not `Canvas`, not `Screen`. (ADR-0005, *the draw target*;
ADR-0009, *the target arrives at the frame entry*.)

**4.2.2** A `Target` carries a **`style:` token** with the closed enum
`Style { crisp, smooth }`. `crisp` is **no anti-aliasing, nearest sampling**;
`smooth` is **anti-aliasing, linear sampling**. `crisp` is the default. It is
**one token, not two independent fields**. (ADR-0005, *the draw target*.)

**4.2.3** `crisp` means nearest sampling at **every scale**, not only integer
ones. Its meaning MUST NOT depend on a window size the program cannot observe.
(ADR-0031, amending ADR-0005.) The default font has a rule of its own
(§4.8.6.2, §4.8.6.3).

**4.2.4** A `Target` carries a **2D transform** — offset, scale, rotation —
applied to every call made against it. (ADR-0005, *the draw target*.)

**4.2.5** **A `Target` draws on the screen or into an image.** The screen's is delivered
(§4.2.6), and an image's is asked for with `draw_into` (§4.12). It is one type, and every call
that takes a `Target` takes both. (ADR-0005, *the draw target*;
[ADR-0094](../adr/0094-a-program-draws-into-an-image-that-it-keeps.md) §1.)

**4.2.6 A program does not construct or fetch the screen target.** The runner
delivers it at the frame entry, and there is no `$.graphics.screen()`. The entry
parameter, its spelling and its per-frame freshness are **chapter 5's**
(ADR-0013). (ADR-0009, *the target arrives at the frame entry*; ADR-0005 as
amended by ADR-0013.)

**4.2.7 The logical canvas is not a field of the target and is not
caller-declared.** ADR-0005's caller-declared logical canvas is **overturned**:
the canvas is a language constant, and the fit is a coordinate mapping rather
than an intermediate framebuffer. Both are **chapter 5's** (ADR-0030, ADR-0032).
This chapter records only that no `$.graphics` call takes or returns a canvas
size. (ADR-0005 as amended by ADR-0030 and ADR-0032.)

**4.2.8** `$.graphics` additionally carries the two coordinate-mapping calls the
fit and the pointer rule require — mapping window coordinates to canvas
coordinates, and inverting a `Target`'s transform. **`to_world` lives in
`$.graphics`, not in `$.input`**, because inverting a `Target`'s transform is a
`Target` operation and giving it two owners would give one computation two
spellings. Their semantics are **chapter 5's** (ADR-0013 §8, ADR-0030 §4).
(ADR-0011, *the mandated set*; ADR-0033 §9.)

**4.2.9 One call sets the transform, and it is a camera.**

```
$.graphics.set_camera(target: !Target, desc: CameraDesc)
$.graphics.to_world(target: Target, point: Vec2) -> Vec2
$.graphics.to_logical(target: Target, point: Vec2) -> Vec2

CameraDesc { position: Vec2, zoom: f32, angle: Radians }
```

Every field has a default: `position` is the centre of the logical canvas,
`zoom` is 1 and `angle` is zero. `set_camera({})` is therefore the identity,
which is also what a frame starts with (ch5 §3.8). (ADR-0074 §1.)

**4.2.9.0** **On an image's target the picture stands for the canvas**: `centre` below is the
middle of the picture, and `to_logical` answers in its pixels. It is also `position`'s default in
a `CameraDesc` that is **written as the argument of `set_camera`**, so `set_camera({})` is the
identity there too. **Named cost: a `CameraDesc` made anywhere else knows of no target, and its
`position` defaults to the centre of the logical canvas**, so one that is kept for a picture
writes its `position`. (ADR-0094 §5.)

**4.2.9.1** With `centre` the centre of the logical canvas, a world point `p` is
drawn at the canvas point

```
centre + zoom * rotate(p - position, -angle)
```

where `rotate` by a positive angle turns the way a sprite's `angle` does.
`position` is thus the world point at the centre of the screen, a `zoom` of 2
shows things twice as large, and a positive `angle` turns the **camera**, so
the world appears to turn the other way. (ADR-0074 §1.)

**4.2.9.2 A call replaces the camera and never adds to it.** It applies to every
drawing call that follows it in the frame, text and stroke thickness included,
and changes nothing already drawn. (ADR-0074 §1.)

**4.2.9.3** `to_logical` maps a world point to the canvas by §4.2.9.1, under the
camera set at that moment, and `to_world` is its inverse.
`$.input.pointer_position()` is a canvas point (§6.4.9), so
`screen.to_world($.input.pointer_position())` is what the pointer points at.
(ADR-0074 §1; ADR-0013 §8.)

**4.2.9.4** A `zoom` that is not greater than zero, and a NaN or an infinity in
any field, is a **bug** and faults as `$.assert` does. (ADR-0074 §1.)

**4.2.9.5** `measure_text` does not see the camera: it answers in world units.
(ADR-0074 §1.)

**4.2.9.6** **What §4.6.1.1, §4.8.6.2 and §4.8.6.3 say of device pixels counts them
under the camera**, its `zoom` included. Text under a turned camera has the same size as
under a level one, each character turned about its own corner, which is on a whole pixel.
At a quarter turn it is still whole. **Named cost: at any other angle a row of a glyph may
be left out**, because none of its pixels lies on one of the device's. (Authored by
repair — [#269](https://github.com/ludo-lang/ludo/issues/269).)

### 4.3 `Paint`

**4.3.1**

```
Paint     = Color | Texture
Texture   { image: Image, mapping: Mapping, offset: Vec2 }
Mapping   { stretch, tile }
```

`Paint` is a **sum of exactly two variants**. (ADR-0010, *`Paint`*.)

**4.3.2** A **pattern is not a third variant**: it is the same pixels under a
different mapping, and is spelled `Mapping.tile`. (ADR-0010, *`Paint`*.)

**4.3.3** Both mappings are stated against the shape's **bounding box**, Y-down,
in logical units:

- **`stretch`** — the image's full extent maps onto the bounding box, corner to
  corner.
- **`tile`** — the image is placed at native size with its top-left at the
  bounding box's top-left, repeated in both axes, clipped to the shape.

(ADR-0010, *`Paint`*.)

**4.3.4** **The tile origin is the shape's, not the target's.** (ADR-0010,
*`Paint`*.)

**4.3.5** `offset: Vec2` (default zero) shifts the mapping within the bounding
box. There is **no `scale` field** on `Texture`. (ADR-0010, *`Paint`*.)

**4.3.6** The facade exposes **no texture matrix, no sampler object, no address
mode and no UV set**. The mapping is a field of the paint and nothing more.
(ADR-0010, *`Paint`*.)

**4.3.7** **Every descriptor carries `paint: Paint`** — fills, strokes and text
alike. `Color` is **not a descriptor field type anywhere**, while remaining a
`Paint` variant and the return type of `$.rgb8`, `$.rgba8` and `$.rgbf`. (ADR-0010,
*`Paint` replaces `Color`*.)

**4.3.7.1** The byte constructor is `$.rgb8(r: u8, g: u8, b: u8) -> Color`, and its
alpha is opaque. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**4.3.7.2** The byte constructor with an alpha is
`$.rgba8(r: u8, g: u8, b: u8, a: u8) -> Color`. The alpha is straight (§4.1.4): under
every `Blend`, a colour whose `a` is 0 leaves what is under it as it was, and one whose
`a` is 255 is `$.rgb8(r, g, b)`. Between them, `Blend.alpha` gives
`(color * a + under * (255 - a)) / 255` for each channel, and `Blend.additive` gives
`under + color * a / 255`, at most 255. **One call blends each pixel it covers once**, so a stroke has no
darker corners. (ADR-0081 §1.)

**4.3.7.3 A `Color` has four fields, `r`, `g`, `b` and `a`, each a `u8`, and they are only
read.** They are the straight sRGB bytes (§4.1.4) that `$.rgba8` took; a colour from `$.rgb8`
has an `a` of 255. One from `$.rgbf` gives the bytes that are drawn. To assign to one of them,
or to pass one to a `!` parameter, is a compile error. A changed colour is made anew:

```ludo
fn faint(c: $.Color, alpha: u8) -> $.Color
  $.rgba8(c.r, c.g, c.b, alpha)
end
```

(ADR-0098 §1.)

**4.3.8** There is **no implicit `Color`-to-`Paint` conversion**. (ADR-0010,
*`Paint` replaces `Color`*.)

**4.3.8.1** **`Paint`'s two variants are the types themselves**, with no
constructor to name: a `Color` where a `Paint` is expected **is** one, by the rule
chapter 2 §10.6.1 has for a value and an error. This is construction of a sum by
the value's static type, and not the conversion §4.3.8 refuses: a `Color` is not
turned into anything, and nothing goes the other way. A `Paint` read back is
matched, never used as a `Color`. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

### 4.4 The mandated call set

**4.4.1** Ten drawing calls:

```
$.graphics.fill_rect(target: !Target, desc: RectDesc)
$.graphics.stroke_rect(target: !Target, desc: RectStrokeDesc)
$.graphics.fill_ellipse(target: !Target, desc: EllipseDesc)
$.graphics.stroke_ellipse(target: !Target, desc: EllipseStrokeDesc)
$.graphics.fill_triangle(target: !Target, desc: TriangleDesc)
$.graphics.stroke_triangle(target: !Target, desc: TriangleStrokeDesc)
$.graphics.stroke_line(target: !Target, desc: LineDesc)
$.graphics.fill_sprite(target: !Target, desc: SpriteDesc)
$.graphics.stroke_sprite(target: !Target, desc: SpriteStrokeDesc)
$.graphics.fill_text(target: !Target, desc: TextDesc)
```

(ADR-0010, *the mandated set*; the mark on `target` by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148): drawing writes to the
target, and ADR-0013 §2 marks the frame entry's for that reason.)

**4.4.2** Thirteen further names:

```
$.graphics.measure_text(desc: TextDesc) -> TextMetrics
$.graphics.image_size(image: Image) -> Vec2
$.graphics.read_pixels(image: Image) -> []u32
$.graphics.image_version(image: Image) -> u32
$.graphics.slice_image(image: Image, region: Rect) -> Image
$.graphics.create_pixel_image(size: Vec2) -> Image
$.graphics.get_pixels(image: !Image) -> []u32
$.graphics.resize_image(image: !Image, size: Vec2)
$.graphics.decode_image(image: !Image, bytes: []u8) -> !
$.graphics.create_target_image(size: Vec2) -> Image
$.graphics.draw_into(image: !Image) -> Target

$.graphics.default_font -> Font
$.graphics.debug_image  -> Image
```

(ADR-0009, *the mandated set*; ADR-0010, *the mandated set*; ADR-0047 §5 for
`get_pixels`'s mark; ADR-0033 for `debug_image`'s name; ADR-0094 for the two of §4.12; ADR-0095 for `image_size`;
ADR-0100 for `read_pixels`, `image_version`, `resize_image` and `decode_image`.)

**4.4.3 There are exactly two verbs, `fill_` and `stroke_`.** `draw_` does not
exist, and there is no rule adjudicating between verbs — every call is a fill or
a stroke. (ADR-0010, *`stroke_` generalises*; amending ADR-0009's three verbs.)

**4.4.4** **`fill_line` does not exist**, because a line has no area. This is not
an exception to §4.4.3: the set is *every call is a fill or a stroke*, not *every
shape has both*. (ADR-0010, *`stroke_` generalises*.)

**4.4.5** **`circle` is not a name.** A circle is an ellipse with equal extents.
(ADR-0009, *what this ADR deliberately does not do*; #5.)

**4.4.6** **There is no point primitive.** A pixel is `fill_rect` with
`size = $.vec2(1, 1)`; a dot is `fill_ellipse`. (ADR-0009, *what this ADR
deliberately does not do*; ADR-0004.)

**4.4.7** **No polyline is in the facade.** A path with an interior vertex needs
a join policy, which is a deleted policy class. (ADR-0010, *`stroke_`
generalises*; ADR-0004.)

**4.4.8** **Blend is a closed enum of three modes**, `Blend { alpha, additive,
multiply }`, with no `none` and no `opaque` member. Composable blend factors are
not in the facade. (ADR-0005, *blend spelling*; ADR-0004; ADR-0034 §1 records
the closed set's consequence.)

### 4.5 Descriptors

**4.5.1** Every drawing call takes a **descriptor struct**, one type per call.
A shared descriptor whose live fields depend on the receiving call is forbidden
by §1.1.6. (ADR-0009, *descriptors*.)

**4.5.2** Descriptor fields are **math types, not scalars**: `position: Vec2`,
never `x, y`. (ADR-0009, *descriptors*.)

**4.5.3**

```
RectDesc            { position: Vec2, size: Vec2 }
RectStrokeDesc      { position: Vec2, size: Vec2, thickness: f32 }
EllipseDesc         { position: Vec2, size: Vec2 }
EllipseStrokeDesc   { position: Vec2, size: Vec2, thickness: f32 }
TriangleDesc        { point_a: Vec2, point_b: Vec2, point_c: Vec2 }
TriangleStrokeDesc  { point_a: Vec2, point_b: Vec2, point_c: Vec2, thickness: f32 }
LineDesc            { point_a: Vec2, point_b: Vec2, thickness: f32 }
SpriteDesc          { image: Image, position: Vec2, size: Vec2,
                      anchor: Vec2, rotation_anchor: Vec2, angle: Radians,
                      flip_horizontal: bool, flip_vertical: bool }
SpriteStrokeDesc    { image: Image, position: Vec2, size: Vec2,
                      anchor: Vec2, rotation_anchor: Vec2, angle: Radians,
                      flip_horizontal: bool, flip_vertical: bool,
                      thickness: f32 }
TextDesc            { text: []u8, font: Font, font_size: f32,
                      position: Vec2, anchor: Vec2 }
```

Every descriptor additionally carries **`paint: Paint`** (§4.3.7) and
**`blend: Blend`, defaulting to `alpha`**. (ADR-0010, *the mandated set*;
ADR-0043 §11 for `TextDesc.text`; ADR-0063 for `LineDesc`.)

**4.5.4** **`blend` is per-call, not on the target**, because mixing blend modes
within one frame is ordinary and correct. Neither `blend` nor `style` may be
set-and-draw ambient state. (ADR-0009, *descriptors*.)

**4.5.5** **Stroke descriptors repeat their fill descriptor's fields flat**
rather than nesting one inside the other. This holds for `SpriteStrokeDesc`'s
nine repeated fields as well. (ADR-0009, *descriptors*; ADR-0010, *the mandated
set*.)

**4.5.6** A single descriptor whose `thickness` value selects between fill and
stroke is forbidden by §1.1.6. (ADR-0010, *the mandated set*.)

**4.5.7** Two field names are fixed against collisions: **`thickness`, not
`width`** (a `width` is the x component of a `size`), and **`font_size`, not
`size`** (a `size` is a `Vec2` extent everywhere else). (ADR-0009,
*descriptors*.)

**4.5.8** **A descriptor field has a default only where this chapter gives one.**
Those are every field of `CameraDesc` (§4.2.9), `blend` (§4.5.3), and in the two sprite descriptors `anchor` and
`rotation_anchor` (§4.7.1), `paint` (§4.7.3), `angle`, which is zero, and the two
flips, which are `false`. A literal that leaves out any other field is a compile
error naming it (ch2 §9.6), `paint` on the other descriptors included. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

### 4.6 Shapes and strokes

**4.6.1 A stroke is a path with thickness.** For a **closed** shape it is the
shape grown by `thickness / 2` minus the shape shrunk by `thickness / 2`. For an
**open** path the ends are **round caps**. (ADR-0010, *`stroke_` generalises*;
demoting ADR-0009's shape-minus-inset-shape definition to a consequence.)

**4.6.1.1** **A stroke is at least one device pixel thick**, on either style. Where
`thickness` comes to less, the stroke is drawn as one that is one device pixel
thick on the same path. A `thickness` that is not above zero draws nothing.
([ADR-0079](../adr/0079-small-text-and-thin-strokes-are-drawn-whole.md).)

**4.6.2** Where the inner shape degenerates — a negative radius, an inverted
inset — the result is the filled shape. (ADR-0009, *stroke for every shape*.)

**4.6.3** A triangle's corner behaviour under §4.6.1 is the **miter, stated
rather than selected**, and there is **no miter limit**. (ADR-0009, *stroke for
every shape*.)

**4.6.3.1** **A triangle whose three points are on one line has no inside, and draws nothing**,
stroked too: its miters would have no end. (Authored by repair —
[#297](https://github.com/ludo-lang/ludo/issues/297).)

**4.6.4** **A stroked ellipse's band is not constant width.** It is thicker near
the ends of the major axis and thinner at the flat parts, and the discrepancy
grows with eccentricity. (ADR-0009, *stroke for every shape*.)

**4.6.4.1** Where that band is thinner than one device pixel, it is drawn one pixel thick, as
§4.6.1.1 has it for a whole stroke, so an outline has no gap. (Authored by repair —
[#297](https://github.com/ludo-lang/ludo/issues/297).)

**4.6.5** Two overlapping draws composite twice. An implementation that merged
them is non-conforming. (ADR-0009, *stroke for every shape*.)

**4.6.6 An ellipse is inscribed in its bounding box.** `EllipseDesc` is
field-for-field identical to `RectDesc`, top-left anchored. An ellipse's `width`
and `height` are the **full axis lengths**, never the semi-axes. (ADR-0009, *the
ellipse is inscribed*.)

**4.6.7 Shapes are axis-aligned; sprites rotate.** No shape descriptor carries an
`angle` or a rotation pivot; `SpriteDesc` and `SpriteStrokeDesc` do. (ADR-0009,
*shapes are axis-aligned*.)

**4.6.8** `stroke_line` does not collapse into `fill_rect`: without a per-call
angle a rect is axis-aligned in logical space, and a thick line is a capsule with
round ends (§4.6.1). (ADR-0009, *shapes are axis-aligned*.)

### 4.7 Sprites

**4.7.1** A sprite carries **two normalized anchors** — a position `anchor` and a
`rotation_anchor` — independent, both defaulting to centre, both in normalized
rather than pixel units. (ADR-0005, *sprites*.)

**4.7.2** Flipping is the two booleans `flip_horizontal` and `flip_vertical`. A
negative `size` component MUST NOT mean a flip. (ADR-0009, *images*.)

**4.7.3 `fill_sprite` fills the region where `image`'s alpha is non-zero, with
`paint`, modulating by that alpha.** With `paint` left at its default — the
descriptor's own image, `stretch`, zero offset — this draws the ordinary sprite.
(ADR-0010, *the sprite gains the pair*.)

**4.7.4** A **colour** paint on `fill_sprite` yields `rgb = color.rgb` and
`alpha = sprite_alpha * color.a`, with no threshold. This case carries **no
byte-exactness guarantee**; §4.11 is the whole of what is promised. (ADR-0010,
*the sprite gains the pair*; the exactness claim withdrawn by ADR-0022 §4 and
ADR-0034 §1.)

**4.7.5** A paint naming a **different** image is a masked fill and is **legal
and defined**, not forbidden. (ADR-0010, *the sprite gains the pair*.)

**4.7.6** `SpriteDesc` keeps **both** `image` and `paint`: `image` is the
silhouette, `paint` is what fills it. (ADR-0010, *the sprite gains the pair*.)

**4.7.7** There is **no `color_mode` field** on any descriptor. (ADR-0010, *the
sprite gains the pair*; §1.1.6.)

**4.7.8 `stroke_sprite`'s edge threshold is fixed at `alpha >= 0.5`** and is not
exposed as a field. (ADR-0010, *`stroke_sprite` is mandated*.)

**4.7.9** `stroke_sprite`'s `thickness` is in **logical units**, like every other
stroke, so an outlined sprite and an outlined box at the same `thickness` match.
(ADR-0010, *`stroke_sprite` is mandated*.)

**4.7.9.1** The outline is **every point within `thickness / 2` of the silhouette's edge**, and
the edge is the sides that a pixel of `image` at or over the threshold shares with one under it or
with the outside of the image. Holes are therefore outlined too, and a corner is **round** on its outer
side, where a box's is a miter. The distance is in logical units also where the image is
stretched. (Authored by repair — [#297](https://github.com/ludo-lang/ludo/issues/297).)

**4.7.9.2** The bounding box of its `paint` (§4.3.3) is **the sprite's box grown by
`thickness / 2` on each side**, turned and flipped with the sprite. The alpha of `image`
decides where the outline is and does not modulate it. (Authored by repair —
[#297](https://github.com/ludo-lang/ludo/issues/297).)

**4.7.10** Artwork authored with premultiplied or feathered edges outlines
slightly fat under §4.7.8. This is a stated consequence. (ADR-0010,
*`stroke_sprite` is mandated*.)

### 4.8 Text

**4.8.1** `measure_text(desc: TextDesc) -> TextMetrics` takes **no target** and
is a **pure function**. (ADR-0009, *`measure_text` is pure*.)

**4.8.2** `measure_text` and `fill_text` take the **same descriptor type**, so
what is measured is what is drawn. (ADR-0009, *`measure_text` is pure*.)

**4.8.3** `TextMetrics { advance: f32, bounds: Rect }` — two quantities.
`measure_text` reports **logical units**. (ADR-0009, *`measure_text` is pure*;
ADR-0005, *text*.)

**4.8.3.1** **`bounds` is where `fill_text` would draw the same descriptor**: canvas
coordinates, with `position` and `anchor` applied. It is the box of the line, from the
font's metrics, and not the box of the pixels that are set. (Authored by repair —
[#172](https://github.com/ludo-lang/ludo/issues/172).)

**4.8.4** Measurement **accounts for kerning**. (ADR-0005, *text*.)

**4.8.5** **Per-glyph positions are not exposed.** A caller needing cursors or
selection measures substrings. (ADR-0005, *text*.)

**4.8.6** The default font is identified by **name, version and content hash**,
and is reached as `$.graphics.default_font`. A bare name is not sufficient
identification. (ADR-0005, *text*; ADR-0009, *`measure_text` is pure*.)

**4.8.6.1** **The default font is `monogram`, version 1**, by datagoblin, which is CC0. It is a
bitmap font of 190 glyphs: `U+0021` to `U+007E`, `U+00A1` to `U+00FF`, then the box that
stands for any other character. The space and `U+00A0` have no pixels, and `U+00AD` draws as
the hyphen. Bytes that are not UTF-8 draw as the box. **`font_size` is the height of a line.**
The font has 12 pixels to a line and 6 from one character to the next, so every character
advances by half of `font_size`, and the font has no kerning. A letter has the first five of its
six columns. Written in the order above, one byte for each of the 12 rows from the top, with the
column to the left of the character in the lowest bit and its first in the next, the glyphs have
the SHA-256 `94f05b76c5722df386117b230415fcedede4ebbdd9af49e4a58f58503b766afd`. Only `U+00D0` has a
pixel in that column to the left. ([ADR-0102](../adr/0102-monogram-is-the-default-font-and-text-is-drawn-in-whole-pixels.md)
§1; what draws as the box, by repair — [#171](https://github.com/ludo-lang/ludo/issues/171),
[#172](https://github.com/ludo-lang/ludo/issues/172).)

**4.8.6.2** **Each pixel of the font is drawn `n` by `n` device pixels**, with one whole `n`
for all of a text, on either style. With `w` what a character advances in device pixels, `n` is
the whole number nearest to `w / 6`, a half going down, but no more than `w / 5.5` has room for, and
at least 1. So letters do not touch: half a pixel of the font at least is left after each, unless `n`
is 1 and `w` under 5.5. No row or column of a glyph is left out, none is thicker than another, and none is
blurred. **Each character stays where `measure_text` has it**, to the nearest device pixel: its
12 rows are in the middle of the line, and its 6 columns in the middle of its advance, or from
where that begins if they are wider. **Named costs**: text that grows slowly goes from one size
to the next in steps; between two of them the space between the letters grows and not the letters; and
where `n` is nearly more than fits, the 12 rows stand a little out of the line. (ADR-0102 §2, §4.)

**4.8.6.3** **Text that comes to fewer than five device pixels to a character is drawn
at five**, with an `n` of 1, and grows from its `anchor`. **Named cost: it takes more room than
`measure_text` says**, and can overlap what is beside it. (ADR-0079; ADR-0102 §2.)

**4.8.7** `TextDesc.text` is **`[]u8`**, not `string`: text drawn by a program is
not necessarily a literal, and `string` is a view into the runner's constant blob
(ch2 §17.1). (ADR-0043 §11.)

**4.8.8** There is **no `stroke_text` in the mandated set**, and the name is
reserved coherently by §4.6.1. `fill_text` is the spelling, never `draw_text`.
(ADR-0009, *verb-first*.)

### 4.9 Images and pixel arrays

**4.9.1** The type is **`Image`** — not `Texture` as a content type, not
`Sprite`. (ADR-0009, *images*.)

**4.9.2** **No call loads an image from a path.** A program declares an image that is
a file (ch5 §8), and decodes one that it has the bytes of (§4.9.16). (ADR-0009,
*images*; ADR-0015 §5.)

**4.9.3** `create_pixel_image(size: Vec2) -> Image` produces a **pixel image**, whose pixels
the program writes, and `get_pixels(image: !Image) -> []u32` returns a **mutable `[]u32`
view into it**. It is the **same `Image` type** the rest of the facade draws, so
a pixel image is an ordinary sprite. The view has every pixel, in the order of §4.9.13 and in the
format of §4.9.13.1, and each is `0` at first, which is see-through. (ADR-0009, *images*; ADR-0004;
ADR-0047 §5 for the mark; ADR-0100 §4.)

**4.9.3.1 `create_pixel_image` is for before the first frame, and the image stays until the program
ends**, as `create_target_image`'s does (§4.12.2): a call that is reached inside a frame is a **bug**,
and so is a `size` that §4.12.2 would refuse. There is no call to free one. A `persist` keeps the image
and its pixels through a reload (ch5 §4.5). **Named cost: a plain top-level binding makes another at
each reload.** (ADR-0100 §2.)

**4.9.3.2 To call `get_pixels` for an image that `create_pixel_image` did not make, or for a slice of
one, is a bug**, and faults as `$.assert` does. (Authored by repair — [#363](https://github.com/ludo-lang/ludo/issues/363).)

**4.9.4** There is **no pixel-array draw call**. A pixel array is drawn with
`fill_sprite`. (ADR-0009, *images*.)

**4.9.5 Taking the view is the upload signal.** A frame in which the program does
not call `get_pixels` for an image causes **no upload** of that image. A frame in
which it does causes **at most one**. (ADR-0022 §1, restating ADR-0004's
upload-cost guarantee; §4.9.5.1 has one exception.) A `decode_image` that succeeds is such a signal
too. (§4.9.16; ADR-0100 §3.)

**4.9.5.1 What a pixel image shows in a frame is settled at its first drawing call there**, a slice's too,
and the upload is then; or at the end of the frame if it is not drawn. So a program writes the pixels first
and draws then. **What it writes after that shows in the next frame**, which then has the upload that this
needs, even if it does not call `get_pixels`: the one exception to §4.9.5, and only where such a pixel did
change. What top level writes shows in the first frame. `read_pixels` gives what is written, whether it
shows yet or not. After a `resize_image` or a `decode_image` in a frame that drew the image already, it
draws nothing more in that frame, and a decoded picture has its upload in the next. (Authored by repair —
[#363](https://github.com/ludo-lang/ludo/issues/363), [#364](https://github.com/ludo-lang/ludo/issues/364).)

**4.9.6** `get_pixels` takes **no region parameter**, and MUST NOT be given one.
(ADR-0022 §1; §1.1.6.)

**4.9.7** Backends MUST be able to upload from a **strided host array without
repacking**. (ADR-0022 §1.) An implementation whose renderer cannot satisfy this
cannot serve a conforming implementation above the core rung; the rung wording is
chapter 8's. (ADR-0037, restating ADR-0022 §1's final sentence.)

**4.9.8** `slice_image(image: Image, region: Rect) -> Image` returns **a view
into another image**. Sprite sheets are handled this way; there is **no `source:
Rect` field** on any sprite descriptor. (ADR-0009, *images*.)

**4.9.8.1** `region` is **in pixels of `image`**, from its top-left corner. It MUST be of
whole pixels and all inside the image, and its `size` MUST NOT be negative. Any other region
is a **bug** and faults as `$.assert` does, with a message that gives the region. A region
of no width or no height is legal, as an empty view is (ch3 §6.11.1), and draws
nothing. (Authored by repair — [#268](https://github.com/ludo-lang/ludo/issues/268).)

**4.9.8.2** **A slice is drawn as an image of the region's size would be**, turned, flipped and
under a colour too, and no pixel of its parent from outside the region ever shows. A slice
of a slice is a slice of the first one's parent, and its region counts from the corner of the
slice it is taken from. (Authored by repair — [#268](https://github.com/ludo-lang/ludo/issues/268).)

**4.9.8.3** **A slice reads its parent as it is now**, so an edited file (ch5 §8.6), or what a
program writes (§4.9.3), shows in slices that were taken before. While the parent is too small to have
the region, the slice draws nothing. (Authored by repair — [#268](https://github.com/ludo-lang/ludo/issues/268).)

**4.9.9** **A slice MUST NOT outlive its parent image.** (ADR-0009, *images*;
#15's view lifetime rule, ch3 §6.)

**4.9.9.1** **A slice of any image may be kept wherever an `Image` may**: in a field, an array, a
container or a `persist`. The parent is there for the whole run, whether the program declared it or made
it (ch5 §8.8, §4.9.3.1, §4.12.2), and so is `$.graphics.debug_image`. So no program can break §4.9.9.
(Authored by repair — [#268](https://github.com/ludo-lang/ludo/issues/268); ADR-0094 §3; ADR-0100 §2.)

**4.9.10** `$.graphics.debug_image` is an **`Image` value**, mandated and reached
explicitly. It is not an error-only behaviour, not a fallback an implementation
substitutes, and not a drawing call. (ADR-0009, *the checkerboard is a value*, as
amended by ADR-0015 and renamed by ADR-0033.)

**4.9.11** There is **no screen readback**: `get_pixels` takes an `Image` and
never the screen. (ADR-0038 §11; ADR-0036 §7.)

**4.9.12** `image_size(image: Image) -> Vec2` gives **the size of the image in its own pixels**,
whatever it is drawn at. A slice has its region's size (§4.9.8.1), so one of no width or no height
gives 0 there, a target image has the size it was made with (§4.12.2), and a pixel image the last that
it was given (§4.9.15, §4.9.16). It may be called at top
level and in a frame. It is a call and not a field, because an `Image` is a handle and no handle has
fields. (ADR-0095 §1, §2.)

**4.9.12.1** **After an edit of a declared image's file (ch5 §8.6), the call gives the new size from
the frame boundary at which the new picture shows**, and an edit that fails (ch5 §8.7) leaves the
size as it was. A slice keeps its region's size, also while the new picture is too small to have the
region (§4.9.8.3). A size that the program kept is a number and does not change, so a program that
is to follow an edit asks again. (ADR-0095 §3.)

**4.9.13** `read_pixels(image: Image) -> []u32` gives **the pixels of an image to look at**: of a
declared image, of a pixel image as they are now, of `debug_image`, or of a slice of one. They are row after row from the top, each
row from the left, as many as `image_size` says (§4.9.12), and a slice gives its region's. It may be
called at top level and in a frame, and causes **no upload**. (ADR-0100 §1.)

**4.9.13.1** **A pixel is `0xAARRGGBB`**: the alpha is in the highest byte, and `pixel & 0xffffff` is
the colour as people write it. The alpha is **straight** (§4.1.4). A pixel that is wholly see-through
still has a colour, the one that its file gives it. (ADR-0100 §4.)

**4.9.13.2** The view shows the image as it was when it was read. It is **runner-owned memory valid
until the frame entry returns**, as `storage.read`'s is (§8.6.1), or for the life of the process where
top level takes it (ch5 §2.6). No binding of the program is its origin, so nothing the program marks or
moves ends it (ch3 §7), and it is never writable (ch3 §6.8), whatever is marked in the call. A function that
returns it is held to its own parameters, as every function is (ch3 §6.5). (ADR-0100 §1.)

**4.9.13.3** **To read a target image (§4.12), or a slice of one, is a bug**, and faults as `$.assert` does:
only the graphics device has its pixels. (ADR-0100 §1.) While an image is too small to have the region of a
slice (§4.9.8.3), what is missing of it reads as `0`. (Authored by repair —
[#362](https://github.com/ludo-lang/ludo/issues/362).)

**4.9.14** `image_version(image: Image) -> u32` says **which picture of a declared image shows**. It is
`1` at first, and one more from each frame boundary at which the new picture of an edited file shows (ch5
§8.6). An edit that fails (ch5 §8.7) leaves it as it was. A slice gives its parent's, and an image with no file
gives `1` always. So a program that made something of the pixels compares the version with the one it had,
and `0` is free to mean that it has made nothing yet. (ADR-0100 §1; that it starts at `1` is authored by
repair — [#362](https://github.com/ludo-lang/ludo/issues/362).)

**4.9.15** `resize_image(image: !Image, size: Vec2)` **gives a pixel image another size**, at top level and
in a frame, and leaves it wholly see-through, also where the size is the one it had. It causes no upload.
The call ends every view of the pixels, by its mark (ch3 §7). A slice keeps its region, and draws nothing
while the image is too small to have it (§4.9.8.3). A `size` that §4.12.2 would refuse is a **bug**, and so
is an image that `create_pixel_image` did not make, or a slice of one. (ADR-0100 §2; what each bug is, by
repair — [#363](https://github.com/ludo-lang/ludo/issues/363).)

**4.9.16** `decode_image(image: !Image, bytes: []u8) -> !` **turns the bytes of a PNG into the picture of a
pixel image, which takes its size**, at top level and in a frame. The pixels are the ones that the same file
has as a declared image. So one image can show one picture after another. The program may read and write
them as any other pixels of the image (§4.9.3), and they show as those do (§4.9.5.1). A slice keeps its
region, and the call ends every view of the pixels by its mark (ch3 §7), whether it succeeds or not. The
image keeps nothing of `bytes`. (ADR-0100 §3.)

**4.9.16.1 If it fails, the image stays as it was**, in its size and in every pixel. (ADR-0100 §3.)

**4.9.16.2** `$.graphics.DecodeError` is its error set. The variants are `malformed`, the bytes are no PNG or
a damaged one; `oversize`, the picture has a side that §4.12.2 would refuse as too large, or more
pixels in all than the implementation can decode; and the
`OutOfMemory` that every mandated facade error set absorbs (ch3 §9.6.1). A PNG is damaged if a part is
missing, if the check value of one of its chunks is wrong, or if it has fewer pixels than its size says. What
comes after its last chunk is no part of it. (ADR-0100 §3; the variants and what is damaged authored by
repair — [#364](https://github.com/ludo-lang/ludo/issues/364).)

**4.9.16.3 To decode into an image that `create_pixel_image` did not make, or into a slice of one, is a
bug**, and faults as `$.assert` does, whatever the bytes are. (Authored by repair —
[#364](https://github.com/ludo-lang/ludo/issues/364).)

### 4.10 Reserved and refused surface

**4.10.1** Resolution-dependent asset substitution — a `@150`-style sprite
variant selected by the runner — is **not in the facade**. (ADR-0005,
*consequences*; #12.)

**4.10.2** The following are **refused by name** and do not return as natural
extensions: composable blend factors (§4.4.8), a point primitive (§4.4.6), a
`circle` alias (§4.4.5), a polyline (§4.4.7), a `color_mode` field (§4.7.7), a
`source: Rect` sprite field (§4.9.8), a `region` parameter on `get_pixels`
(§4.9.6), and a global origin mode (§4.1.2). (ADR-0005; ADR-0009; ADR-0010;
ADR-0022 §1.)

### 4.11 What the spec promises about exactness

**4.11.1 The spec promises only what is derivable** from the specifications a
backend is built on. Where a property cannot be derived, this specification says
plainly that it is not guaranteed rather than weakening it into a promise that
sounds kept. (ADR-0022 §0.)

**4.11.2** There is **no claim that a `crisp` target is bit-exact**. That
sentence is deleted, not caveated. `crisp` is what §4.2.2 says it is: no
anti-aliasing, nearest sampling. (ADR-0022 §2.)

**4.11.3 Geometry coverage.** On a `crisp` target, **interior and exterior pixels
are exact everywhere**. **Boundary pixels are exact for axis-aligned geometry
whose edges lie on integer framebuffer coordinates**, because no pixel centre
lies on such an edge. For geometry with an edge passing through a pixel centre,
coverage is **implementation-defined**. Bit-exactness across backends
additionally requires that all transform arithmetic be exactly representable in
`f32`; identity and integer translation satisfy this, arbitrary scale and
rotation do not. (ADR-0022 §2.)

**4.11.4 Texel selection.** Under `crisp`'s nearest sampling, where a sample
point lies **strictly inside** a texel, that texel is selected. Where a sample
point lies **on a texel boundary**, selection is **implementation-defined**.
(ADR-0034 §3, added to ADR-0022 §2.)

**4.11.5** §4.11.4 promises **which texel, never what byte**. (ADR-0034 §3.)

**4.11.6 `smooth` coverage.** On a `smooth` target, **fully-covered pixels are
exact and fully-uncovered pixels are untouched**. The value of a
**partially-covered boundary pixel is implementation-defined**. There is **no
numeric coverage tolerance**, and none may be invented. (ADR-0022 §3.)

**4.11.7 There is no byte-exact blit clause**, and no implementation condition
requiring any draw to be compiled as a texture-to-texture copy. Both are
withdrawn. §4.11.3 and §4.11.4 are the whole of what this specification promises
about graphics exactness, on both the coverage and the sampling axis. (ADR-0034
§1; ADR-0022 §4, deleted.)

**4.11.8 There is no texel-centre or tie-break convention.** The fractional and
rotated cases are covered by §4.11.3 and §4.11.4 — interior determined, boundary
implementation-defined — and a conforming implementation MUST NOT be held to a
convention this specification does not state. (ADR-0034 §4.)

**4.11.9** An implementation MUST NOT satisfy any exactness clause by publishing
a measured figure. (ADR-0022 §0.)

### 4.12 Images that a program draws into

**4.12.1** A **target image** is an `Image` that the program draws into with the calls of this
section, and draws as it does any other:

```ludo
persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))

frame(screen: !Target, scratch: !Scratch)
  page: !Target = $.graphics.draw_into(small!)
  page!.fill_rect({ position = $.vec2(10.0, 10.0), size = $.vec2(4.0, 4.0), paint = $.rgb8(255, 0, 77) })
  screen!.fill_sprite({ image = small, position = $.vec2(640.0, 360.0), size = $.vec2(1280.0, 720.0) })
end
```

It is the same `Image` type, so what takes an image takes it, `slice_image` included. The
**image** is what a program keeps. Its `Target` lasts for one frame, as the screen's does (ch5
§3.7, §3.8). (ADR-0094 §1.)

**4.12.2 `create_target_image` is for before the first frame, and the image stays until the
program ends.** A call that is reached inside a frame is a **bug**. Each side of `size` is in
pixels, and MUST be a whole number from 1 to the largest that the renderer can hold. Any other
size is a **bug** too, with a message that gives the size and that largest number. There is no
call to free one. A `persist` keeps it through a reload (ch5 §4.5), and code that a reload
brings in may make another. **Named cost: a plain top-level binding makes another at each
reload**, because top level runs again. (ADR-0094 §3, §7.)

**4.12.3 `draw_into` gives the target that draws into the image**, for this frame. **The first
in a frame empties the picture**: every pixel is see-through, and the camera is the identity
(§4.2.9.0). Another in the same frame goes on with the same picture and the same camera. **A
frame that asks for none leaves the picture as it was**, and a picture that was never drawn into
is see-through. An `image` that `create_target_image` did not make, and a slice of one, is a
**bug**. Top level cannot call it, by §6.8.2.1's rule and with the same error. (ADR-0094 §2.)

**4.12.4 The picture has pixels of its own.** Its coordinates are those pixels, from its
top-left corner, y down (§4.1.1). The fit and the render scale do not reach into it. What this
chapter says of device pixels (§4.6.1.1, §4.6.4.1, §4.8.6.2, §4.8.6.3) and of framebuffer
coordinates (§4.11.3) is said of the picture's own. Nothing is drawn outside it. Its style is the
program's (ch5 §9.3), and so is the sampling when it is drawn. (ADR-0094 §1, §4.)

**4.12.5 To draw a target image into itself is a bug**: as a sprite, as the texture of a paint,
whole or a slice of it. (ADR-0094 §1.)

**4.12.6 See-through parts come out as if there were no picture between.** Things drawn into a
target image, and the image then drawn on something, give the colours that the same things give when
they are drawn there directly, one over the other with `Blend.alpha`. An implementation MAY round
to 1 of 255 for each thing that is laid down and once more for the picture, so dozens of faint
layers over one pixel can differ by several. (ADR-0094 §6.)

**4.12.7** Each bug of this section faults as `$.assert` does. (ADR-0094 §3.)

---

## 5. `$.audio`

### 5.1 The model

**5.1.1 A mandated voice plays; it does not render.** The facade owns the active
voice set, sums it, and fills the ring itself. It MUST NOT hand the caller a
generator to render into a buffer. (ADR-0007, *voices play*.)

**5.1.2** **The sum into one device is not routing.** ADR-0006's ban on a route
between voices forbids voice A's output becoming voice B's input; every voice
reaching one output is not that. (ADR-0007, *voices play*.)

**5.1.3 There is no voice cap.** The `O(1)` clause bounds each voice, not how
many exist. An implementation MUST NOT mandate a maximum voice count, MUST NOT
implement a stealing policy, and MUST NOT report exhaustion. (ADR-0007, *there is
no voice cap*; correcting ADR-0006.)

**5.1.4** The voice set is **runner-owned** and grows with the runner's
allocator. The **facade** still allocates nothing: no mandated call takes a size
and no DSP parameter implies a buffer. (ADR-0007, *there is no voice cap*;
ADR-0006, *the line*.)

**5.1.5** The real limit on voice count is **frame budget**, not a cap: a
thousand voices runs late, it does not fail. Unbounded growth from a program that
never stops a voice is that program's bug. (ADR-0007, *there is no voice cap*;
#8; #19 P7.)

**5.1.6 A mandated voice is mono and carries a continuous `pan` parameter.**
Output is fixed at **two channels, f32 interleaved, at the device rate**.
(ADR-0007, *mono voices*; ADR-0006 R6.)

**5.1.7 Pan law is constant power, −3 dB at centre:**

```
theta      = (pan + 1) * PI / 4        # pan in [-1, 1]
gain_left  = cos(theta)
gain_right = sin(theta)
```

(ADR-0007, *mono voices*.)

**5.1.8** A **stereo clip** plays to both channels, and `pan` acts as a
**balance** — attenuating the opposite channel by the same gains — rather than as
a position. (ADR-0007, *mono voices*.)

### 5.2 The mandated set

**5.2.1**

```
# Voice path
$.audio.play(desc: VoiceDesc) -> Voice
$.audio.stop(v: Voice)
$.audio.stop_all()
$.audio.get(v: Voice) -> ?Voice
$.audio.set(v: Voice, patch: VoicePatch)

# Device access for a library with its own mixer
$.audio.push(samples: []f32)
$.audio.free_space() -> int

# Device facts
$.audio.cursor() -> SampleFrames
$.audio.sample_rate() -> int
$.audio.underruns() -> int

# Conversion
$.audio.seconds(frames: SampleFrames, rate: int) -> Seconds
```

(ADR-0007, *the naming rules*; `cursor`'s return type and `seconds` from
ADR-0016 §5.)

**5.2.2** The types are `Voice`, `VoiceDesc`, `VoicePatch`, `Waveform`,
`FilterType` and **`Clip`**. (ADR-0007, *the naming rules*, as corrected by
ADR-0033: `Clip` is a root type and the count is six, not five.)

**5.2.3** `play` returns a **`Voice` handle, not `?Voice`**, because exhaustion is
not a state (§5.1.3). (ADR-0007, *there is no voice cap*.)

**5.2.4** `get(v) -> ?Voice` reports absence because a finished one-shot frees its
slot and the handle goes gone. This is the ordinary generational-handle behaviour
(ch3 §10.2), never a capacity signal. (ADR-0007, *there is no voice cap*.) A voice
that waits (§5.4.9) is there, and one past its note-off is not, though its release may still be heard
(§5.3.6).

**5.2.5** `set(v, patch)` is **one call**. `VoicePatch` has `?T` fields, and an
absent field means **unchanged**. Per-parameter setters MUST NOT be added.
(ADR-0007, *re-parameterising a live voice*.)

**5.2.5.1 So `filter = none` in a patch leaves the filter as it is.** A `FilterType` there gives the
voice that filter in place of its own, or its first one. **No patch takes a filter off**: play
another voice without one. (ADR-0088 §2.)

**5.2.6 `$.audio.cursor()` returns `SampleFrames`, not `int`.** (ADR-0016 §5,
superseding ADR-0007's signature.)

**5.2.7 Conversion from frames to seconds takes the rate as an argument and never
as a constant**: `$.audio.seconds(frames, rate)`. (ADR-0016 §5.)

**5.2.8** The fields of `VoiceDesc` that every oscillator voice writes are
`waveform: Waveform`, `frequency: f32`, `amplitude: f32` and `pan: f32`, and
none of the four has a default. What §5.4 adds to a voice is defaulted to what
leaves the four alone: an amplitude envelope with no attack, no decay, a sustain
of 1.0 and no release, no pitch offset, one-shot, no filter, no delay and no hold. `VoicePatch` has
`frequency`, `amplitude`, `pan`, `cutoff` and `resonance` as `?f32`, and `filter` as
`?FilterType`, each defaulting to `none`. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**5.2.8.1 The envelopes, the loop flag, the filter, the delay and the hold are fields of `VoiceDesc`
itself**, not structs inside it:

| Field | Type | Default | What it is |
|---|---|---|---|
| `attack` | `f32` | `0.0` | seconds from silence to full level |
| `decay` | `f32` | `0.0` | seconds from full level to `sustain` |
| `sustain` | `f32` | `1.0` | the level held after the decay, a factor on `amplitude` |
| `release` | `f32` | `0.0` | seconds from the level at the note-off to silence (§5.3.7) |
| `pitch_offset` | `f32` | `0.0` | Hz added to `frequency` at note-on (§5.4.2) |
| `pitch_time` | `f32` | `0.0` | seconds over which `pitch_offset` decays to zero |
| `looping` | `bool` | `false` | whether a voice whose `sustain` is 0 lives on (§5.4.3.1) |
| `filter` | `?FilterType` | `none` | which filter the voice has, or none (§5.10) |
| `cutoff` | `f32` | `1000.0` | Hz; without a filter it is not heard |
| `resonance` | `f32` | `0.70710677` | the filter's `Q`. The default, 1/√2, has no peak |
| `delay` | `f32` | `0.0` | seconds of silence before the attack (§5.4.9) |
| `hold` | `?f32` | `none` | seconds from the end of the attack to the note-off, or none (§5.4.10) |

The two envelopes, the delay and the hold are fixed at note-on: `VoicePatch` has none of their fields. The
names of a clip's fields, and of the other discrete fields of `VoicePatch`, are not fixed
here. (Authored by repair —
[#200](https://github.com/ludo-lang/ludo/issues/200); the filter's three are ADR-0088 §1, and `delay` and `hold`
ADR-0093 §1.)

### 5.3 Ramping and stopping

**5.3.1 Continuous parameters ramp linearly over exactly one frame** — the fixed
1/60 s step — for `frequency`, `amplitude`, `pan`, `cutoff` and `resonance`.
(ADR-0007, *ramping*; ADR-0006, *two clauses the addition drags in*; #26.)

**5.3.2** **Amplitude ramps linearly in amplitude, not in dB**, and **frequency
ramps linearly in Hz, not in cents**. (ADR-0007, *ramping*.)

**5.3.3** **Discrete parameters do not ramp** — waveform, filter type, loop flag
and direction switch at the next frame boundary. (ADR-0007, *ramping*.)

**5.3.4** Per-frame modulation from ordinary program code **is** the modulation
mechanism. There is no routing matrix and no second control language; an LFO is a
sine computed in the frame entry. (ADR-0006, *two clauses the addition drags
in*; excluded from the facade by the routing clause, §5.6.2.) **Nothing under `$.`
computes a sine**: a program writes its own or uses a library that has one. This
project's `math` library is one such, and no implementation is required to supply
it. (ADR-0066.)

**5.3.5 `stop` and `stop_all` ramp amplitude to zero over one frame**, then free
the slot. (ADR-0007, *`stop` is the interrupt*.)

**5.3.5.1 `stop_all` reaches every voice that sounds**, and brings each to silence over that one
frame: also one that is already in its release after a `stop`, whose handle is gone, and one that has
a release segment, which it does not run. A voice played after the call, in the same frame too, is
not reached. (ADR-0088 §3.)

**5.3.6** The **handle goes gone immediately**; the slot frees a frame later.
(ADR-0007, *`stop` is the interrupt*.)

**5.3.7** On `stop`, a voice **with a release segment** runs its release instead of §5.3.5's
ramp. On `stop_all` it does not (§5.3.5.1). `stop` is the interrupt; the release is the note-off. (ADR-0007, *`stop` is
the interrupt*.)

### 5.4 Envelopes, waveforms and clips

**5.4.1** The **amplitude envelope is ADSR** — attack time, decay time, sustain
level, release time. (ADR-0007, *envelopes*.)

**5.4.2** The **pitch envelope is a two-number decay-to-target** — a start
offset in Hz, added to `frequency` at note-on, and a time in seconds over which
it decays to zero — and is **not** a second ADSR. **The curve is linear by
mandate and is not a parameter**: there is no shape field, no exponent and no
curve enum. (ADR-0007, *envelopes*, whose *"three-number … start offset, time,
linear curve"* counted the mandated shape as though it were a third number;
corrected here, in the normative text, rather than by adding a parameter nothing
asked for — #133.)

**5.4.3** The **waveform enum is closed**: `sine`, `square`, `triangle`, `saw`,
`noise`. A voice carries frequency, amplitude, an amplitude envelope, a pitch
envelope, and one-shot or loop. (ADR-0006, *the mandated addition*.)

**5.4.3.1 A one-shot oscillator voice ends** on `stop`, or once it has decayed to
silence: its attack and decay are over and its sustain is 0. With the default
envelope (§5.2.8) it holds until it is stopped. A looping one ends only on `stop`. Either ends at its
note-off too, where it has a `hold` (§5.4.10).
(Authored by repair — [#171](https://github.com/ludo-lang/ludo/issues/171),
[#173](https://github.com/ludo-lang/ludo/issues/173).)

**5.4.3.2 Every periodic waveform starts at phase 0, where a sine does, and its first
half is positive.** At phase `p`, in `[0, 1)`:

```
sine      sin(2 * PI * p)
square    1 while p < 0.5, then -1
triangle  4p while p < 0.25, then 2 - 4p while p < 0.75, then 4p - 4
saw       2p while p < 0.5, then 2p - 2
```

The phase advances by `frequency / sample_rate` a sample. (Authored by repair —
[#173](https://github.com/ludo-lang/ludo/issues/173).)

**5.4.4 A clip is a caller-owned decoded buffer** — a `[]f32` plus a channel
count and a source sample rate — **never a path**. The facade does **no loading
and no decoding**. (ADR-0007, *clips*; ADR-0006 R7.)

**5.4.5** A clip has **one loop region** (start, end) in sample frames.
(ADR-0007, *clips*.)

**5.4.6** Clip playback direction is **forward or reverse**. (ADR-0007, *clips*;
ADR-0006.)

**5.4.7** **Resampling a clip to the device rate is the facade's job**, and falls
in the toleranced bucket (§5.8.2). (ADR-0007, *clips*.)

**5.4.8 The caller-authored clip is the procedural path.** A program that wants
to synthesise a sound fills a `[]f32` and plays it through a voice, gaining the
envelope, pitch, loop, filter and ramp. **`push` is not the procedural path** and
a program MUST NOT be directed to it for that purpose. (ADR-0007, *the clip is
the procedural path*, correcting ADR-0006's stated justification.)

**5.4.9 A voice with a `delay` is silent for that time, and then starts.** Its attack, its pitch
envelope, its waveform's phase or noise and its filter all begin there: what is heard is the voice
without the delay, later. (ADR-0093 §1, §3.)

**5.4.9.1 It starts at the sample nearest to `delay * sample_rate`**, a half rounding up, counted from
where a voice of the same frame without a delay starts. (ADR-0093 §3.)

**5.4.9.2 A voice that waits is a live voice.** `get` returns it. A `set` reaches it, and its ramp
(§5.3.1) goes on during the wait. `stop` and `stop_all` end it at once and it is never heard: it runs no
ramp and no release. (ADR-0093 §4.)

**5.4.10 A voice with a `hold` has its note-off by itself**, that long after its attack is over. The
decay is inside the hold, and one that is not over ends at the level it has reached. An earlier `stop`
ends the voice there, and a voice that ends by §5.4.3.1 before its note-off has ended.
(ADR-0093 §2.)

**5.4.10.1 At its note-off the voice does what `stop` does**: its handle goes gone (§5.3.6), and it runs
its release (§5.3.7) or, without one, ramps to zero over one frame (§5.3.5). (ADR-0093 §2.)

**5.4.10.2 The note-off is at the sample nearest to `(delay + attack + hold) * sample_rate`**, a half
rounding up, counted as in §5.4.9.1. That sample still has the level that the voice had reached, and the
ones after it fall. So a voice whose `delay` is that sum starts at the sample where this one begins to
end. (ADR-0093 §3.)

### 5.5 The escape hatch

**5.5.1** `push(samples: []f32)` **bypasses the voice system to reach the
device**. Its audience is a library that owns its own mixer. (ADR-0007, *the clip
is the procedural path*; *the escape hatch*.)

**5.5.2** `free_space()` describes **the ring, not the voices**. A program that
only plays voices never calls it, and the facade fills the ring itself.
(ADR-0007, *the escape hatch*; ADR-0006 R6.)

**5.5.3** **`push` returns nothing.** It MUST NOT block, MUST NOT silently drop
excess, and MUST NOT return a frames-accepted count. (ADR-0007, *the escape
hatch*.)

**5.5.4** Pushing more than `free_space()` frames is a **`$.assert` bug**, not a
truncation. (ADR-0007, *the escape hatch*.)

**5.5.5** **Push is a copy**, never a handoff of a mapped region. There is no
`map`, `lock_buffer` or `get_write_pointer` anywhere in the audio path.
(ADR-0006 R6.)

**5.5.6** **The device reports its sample rate; the caller never demands one.**
The push format is fixed at **f32 interleaved**, and backends convert where the
platform wants another format. (ADR-0006 R6.)

### 5.6 The mandated/engine-tier line

**5.6.1** A mandated voice carries **fixed, `O(1)`, spec-sized state and
allocates nothing**, and applies to **one voice with no routing to another**.
(ADR-0006, *the line*.)

**5.6.2** Anything needing a caller-sized buffer, or a route between voices, is
**engine tier and unmandated**. Reverb, and delay as an effect (§5.4.9's is a wait), are out on the memory
clause; a mix bus is out on the routing clause; an LFO is out on the routing clause alone.
Oscillator, envelope, filter and clip playback are in. (ADR-0006, *the line*.)

**5.6.3** **Caller-supplied memory is fine.** A clip and a pushed buffer are the
caller's. It is **allocation by the facade** that is forbidden, not the presence
of a large buffer. (ADR-0006, *the line*.)

**5.6.4** A synthesizer, an effects chain, MML, a mixer and a streamer are the
**engine tier**: unmandated, and conformance MUST NOT depend on them. (ADR-0006,
*the audio engine is engine tier*.)

### 5.7 The cursor, underruns and faults

**5.7.1** The play cursor is **monotonic, in sample frames, never resets, for the
process lifetime**. (ADR-0007, *the play cursor*; ADR-0006 R6.)

**5.7.2** On **underrun** the cursor **advances through the silence**: it counts
frames the device consumed, silence included. (ADR-0007, *the play cursor*.)

**5.7.3** On a **device change** the cursor **continues** and MUST NOT reset. The
cursor is in frames **at the current device rate**, and a discontinuity in
wall-clock-per-frame is permitted exactly at a device change. `sample_rate()`
must be re-read. (ADR-0007, *the play cursor*.)

**5.7.4** **Reload leaves the cursor untouched.** *Reload* is the in-process swap
of game code, not a restart of the host process or document. (ADR-0007, *the play
cursor*; the definition from ADR-0022 §5.)

**5.7.5 Ring underrun outputs silence for the missing frames**, and
`$.audio.underruns() -> int` returns a **monotonic count since process start**.
It is a number, never an error return. (ADR-0007, *underruns are counted*.)

**5.7.6** **File-stream underrun** is one tier up and unmandated: an underrunning
stream outputs silence and reports, and MUST NOT stall the frame. (ADR-0006 R7.)

**5.7.7** `play` **cannot receive an absent clip**: a clip is a `[]f32` the caller
holds, and an empty slice plays as a zero-length one-shot that finishes
immediately. (ADR-0007, *the error affordance*.)

**5.7.8** **NaN, infinite or negative frequency; negative amplitude; NaN pan** are
each a **`$.assert` bug** — always on, faults, attributable. (ADR-0007, *the error
affordance*; #10.)

**5.7.8.1** **A NaN amplitude is one too.** (Authored by repair —
[#171](https://github.com/ludo-lang/ludo/issues/171), [#173](https://github.com/ludo-lang/ludo/issues/173).)

**5.7.8.2** **So is a NaN, infinite or negative `attack`, `decay`, `sustain`,
`release`, `pitch_time`, `delay` or `hold`, and a NaN or infinite `pitch_offset`.** A negative
`pitch_offset` is legal, and where it takes the pitch below zero the phase runs
backwards. (Authored by repair —
[#200](https://github.com/ludo-lang/ludo/issues/200); `delay` and `hold` are ADR-0093 §5.)

**5.7.8.3** **So is a NaN `cutoff`, one of zero or less, and one at or past half the sample rate
(§5.10.6), and a `resonance` that is NaN, infinite, or zero or less**, whether or not the voice has a
filter. (ADR-0088 §1.)

**5.7.9** **Amplitude above 1.0 is legal and is clamped at the output**, never a
bug. (ADR-0007, *the error affordance*.)

**5.7.10** **There is no mandated audio debug tone.** The drawing facade's
visible-failure affordance (§4.9.10) has **no audio equivalent**, because silence
is indistinguishable from success and a debug tone is hostile to ship. (ADR-0007,
*the error affordance*.)

### 5.8 What is exact and what is toleranced

**5.8.1 Sample-exact:** **square, saw and triangle** waveforms; **clip playback
at unity rate**; **linear envelope segments**; **the start after a `delay` and the note-off of a
`hold`**; and **noise**, given §5.9's
generator. (ADR-0007, *conformance*; ADR-0006; ADR-0093 §3.)

**5.8.2 Toleranced at ±1/32768** — one 16-bit LSB — **per sample of amplitude at
unity gain:** **sine**, **any filtered signal**, and **resampled clip playback**.
(ADR-0007, *conformance*.)

### 5.9 The mandated noise generator

**5.9.1** Noise is **xorshift32**:

```
x ^= x << 13
x ^= x >> 17
x ^= x << 5
sample = (x as i32) / 2147483648.0    # in [-1, 1)
```

(ADR-0007, *the mandated noise generator*.)

**5.9.2** Each voice **seeds its own generator** from a value in `VoiceDesc`,
defaulting to a spec-stated constant. Two noise voices with the same seed are
identical. (ADR-0007, *the mandated noise generator*.)

**5.9.3** **That constant is 2463534242**, and the generator steps once a sample, before
the sample is read. A noise voice's `frequency` has no effect. (Authored by repair —
[#173](https://github.com/ludo-lang/ludo/issues/173).)

### 5.10 The filter

**5.10.1** The **filter-type enum is closed**: `lowpass`, `highpass`, `bandpass`,
with **cutoff** and **resonance** as voice parameters. (ADR-0006, *the mandated
addition*.)

**5.10.2** The filter is the **RBJ Audio-EQ-Cookbook biquad**, for all three
members, with **resonance expressed as `Q`**. (ADR-0007, *the filter's
coefficient formulas*.)

**5.10.2.1** The cookbook prints two bandpasses. **This one is its *constant 0 dB peak gain***: what
is at the cutoff comes out as loud as it went in, and a higher `Q` narrows the band without raising
it. (ADR-0088 §4.)

**5.10.3** The realisation is **direct form I**. (ADR-0007, *the filter's
coefficient formulas*.)

**5.10.4** **Coefficients are computed in `f64`**, at the ramp rate (once per
frame), and applied per-sample. (ADR-0007, *the filter's coefficient formulas*.)

**5.10.4.1 The ramp of §5.3.1 is the coefficients'.** When `cutoff` or `resonance` changes, the
coefficients of the new values are computed once, each divided by its own `a0`, and each of the five
goes in a straight line from what it is to what it will be, over the one frame. A new filter type is
there at once (§5.3.3), at the cutoff and the resonance that the voice had, and what else the same
patch changes ramps from there. (ADR-0088 §4.)

**5.10.5** Coefficients follow the cookbook's `alpha = sin(w0) / (2 * Q)` form,
with `w0 = 2 * PI * cutoff / sample_rate`. (ADR-0007, *the filter's coefficient
formulas*.) With `c = cos(w0)`, `a0 = 1 + alpha`, `a1 = -2c` and `a2 = 1 - alpha` for all three, and:

| Type | `b0` | `b1` | `b2` |
|---|---|---|---|
| `lowpass` | `(1 - c) / 2` | `1 - c` | `(1 - c) / 2` |
| `highpass` | `(1 + c) / 2` | `-(1 + c)` | `(1 + c) / 2` |
| `bandpass` | `alpha` | `0` | `-alpha` |

**5.10.6** **Cutoff lies in the open interval `(0, sample_rate / 2)`**, and one outside it
is a **`$.assert` bug, not a clamp**, at either end. (ADR-0007,
*the filter's coefficient formulas*; the lower end is ADR-0088 §4.)

**5.10.7** **The filter comes before the amplitude**: it is given the waveform's samples, and the
envelope and `amplitude` are applied to what comes out. So a voice is silent when its level is, with no
tail of the filter's own. Its two samples of history, in and out, are zero at note-on. A filter given to
a voice that sounds without one starts from the last two samples of the waveform, for both. (ADR-0088 §4.)

---

## 6. `$.input`

### 6.1 The model

**6.1.1** The primary surface is a **virtual controller** which the
implementation maps onto real hardware. The raw keyboard, mouse and pointer
queries are the **escape hatch**. (ADR-0011, *the mandated surface*.)

**6.1.2** **A game written against the virtual controller never names a key.**
(ADR-0011, *the mandated surface*.)

**6.1.3** **A rebindable action layer is not in the facade.** (ADR-0011, *the
mandated surface*.)

**6.1.4** The default binding table (§6.7) is **normative, not advisory**.
(ADR-0011, *the normative default binding table*.)

### 6.2 Buttons are ordinals

**6.2.1**

```
Button = one | two | three | four | five | six
       | seven | eight | nine | ten | eleven | twelve
```

Hardware nouns MUST NOT appear as member names. (ADR-0011, *buttons are
ordinals*.)

**6.2.2** A control is in the set **if and only if every conforming platform's
pad has it**. (ADR-0011, *buttons are ordinals*.)

**6.2.3** The ordinals are fixed normatively by prominence:

| Ordinal | Pad control |
|---|---|
| `one` … `four` | Face buttons, in south, east, west, north order |
| `five`, `six` | Left and right shoulders |
| `seven`, `eight` | Left and right triggers |
| `nine`, `ten` | Start, select |
| `eleven`, `twelve` | Left and right stick clicks |

(ADR-0011, *buttons are ordinals*.)

**6.2.4** **`one` is always the physically-south button.** No platform-specific
confirm/cancel remap is applied, on any target. (ADR-0011, *what this deletes*.)

**6.2.5** **Integer button indices and bitmasks are not in the facade.**
(ADR-0011, *buttons are ordinals*.)

**6.2.6** **Analog trigger values are not exposed.** Triggers are ordinals
`seven` and `eight`, and are booleans. (ADR-0011, *analog triggers*.)

### 6.3 Direction

**6.3.1**

```
$.input.direction(side: Side = .left, player: int = 0) -> Vec2
Side = left | right
```

Direction is a `Vec2`, not four buttons. (ADR-0011, *direction is a `Vec2`*.)

**6.3.1.1** **Its `y` points down, as the canvas's does (§4.1.1)**: up is negative, on
the keys, the d-pad and the stick alike. Its `x` points right. (Authored by repair —
[#173](https://github.com/ludo-lang/ludo/issues/173).)

**6.3.2** **Keys synthesise magnitude 1.0**, and a keyboard diagonal is **unit
length**. (ADR-0011, *direction is a `Vec2`*.)

**6.3.3** **A stick's true magnitude passes through, clamped to 1.0.**
(ADR-0011, *direction is a `Vec2`*.)

**6.3.4 The dead zone is fixed by this specification and is already applied**:
the returned vector is zero inside the zone and **rescaled so it reaches 1.0 at
the rim**. It is not a parameter, and an implementation MUST NOT expose one.
(ADR-0011, *direction is a `Vec2`*; *why the dead zone is not a knob*.)

**6.3.4.1** **The zone is a circle of radius 0.25**, where 1.0 is the rim. A stick at
distance `d` from its centre, `d` clamped to 1.0, gives a vector of length 0 where `d` is
at most 0.25 and `(d - 0.25) / 0.75` otherwise, in the stick's direction. (Authored by repair —
[#172](https://github.com/ludo-lang/ludo/issues/172).)

**6.3.5** `direction(.left)` **unions** the d-pad, the left stick and the
keyboard's bound direction keys. (ADR-0011, *direction is a `Vec2`*.)

**6.3.6** `direction(.right)` **falls back to the face buttons** where no right
stick exists. (ADR-0011, *direction is a `Vec2`*.)

**6.3.7** No scalar axis, percentage or angle query ships beside `direction`.
(ADR-0011, *one number, not three*.)

### 6.4 Edges, players and the pointer

**6.4.1** `_down` (level), `_pressed` and `_released` (edge, exactly this frame)
are the triple, for buttons, keys and pointer buttons alike. (ADR-0011, *edge
queries*.)

**6.4.1.1** **A press that is over before the next frame is still seen.** It is down, and
pressed, in the frame that follows it, and released in the one after. (Authored by repair —
[#266](https://github.com/ludo-lang/ludo/issues/266).)

**6.4.2** **The edge state is the runner's**, computed against the previous
frame's snapshot. A program MUST NOT need a hand-rolled previous-frame latch.
(ADR-0011, *edge queries*; *conformance*.)

**6.4.3** **Auto-repeat is not mandated**, and MUST NOT be added as a flag on
`pressed`. (ADR-0011, *edge queries*.)

**6.4.4** Players are **slots, not devices**, with a **fixed maximum of four**.
Every controller query takes `player: int = 0`. There is no `Controller` handle.
(ADR-0011, *players are slots*.)

**6.4.5** **An absent device is present and idle** — no buttons down, zero
direction — never an error and never a missing symbol. (ADR-0011, *players are
slots*.)

**6.4.6** **Unplugging a pad leaves its slot present and idle**; higher-numbered
players MUST NOT renumber downward. (ADR-0011, *players are slots*.)

**6.4.6.1** **`gamepad_present(player)` is whether a gamepad is in that slot at this frame's
latch** (§6.8.2). It is false from the frame after the gamepad is unplugged, and true again once
one is in the slot (§6.4.7.1). The keyboard never counts, and a number that is no slot has none.
A browser shows a page no gamepad before its first press, so there it is false until then.
([ADR-0084](../adr/0084-a-program-can-ask-whether-a-slot-has-a-gamepad.md) §1.)

**6.4.7** **The keyboard is player 0 until the program says otherwise** (§6.4.7.2). The
runner never moves it by itself. Two players on one keyboard is not covered by the
default table. (ADR-0011, *players are slots*, as amended by ADR-0080 §1.)

**6.4.7.1** **A pad that is connected takes the lowest slot with no pad in it.** The first
is therefore player 0, which it shares with the keyboard until the program says otherwise,
and a program that never names a player works with either. Unplugging a pad frees its slot
and no other, so the pad that is plugged back in gets it again. (Authored by repair —
[#172](https://github.com/ludo-lang/ludo/issues/172).)

**6.4.7.2** **`set_keyboard_player(player)` says whose controller the keyboard is.** The
keyboard's column of §6.7.1 counts for that player alone, beside a pad in the same slot,
and with `none` for no player: every query that takes a player then reads pads only. A slot
outside 0 to 3 is a **bug**, as a failed `$.assert` is. The change counts **from the next
frame on**. `key_down`, `key_pressed`, `key_released` and `last_source()` do not depend on
it, and a slot that the keyboard leaves stays `connected` if it was (§6.4.8).
([ADR-0080](../adr/0080-a-program-says-which-player-the-keyboard-is.md) §1.)

**6.4.7.3** **A key that is held as the keyboard moves is no press and no release, for
either player.** `_pressed` and `_released` of the first frame after the change are found as
if the keyboard had been its new player's in the frame before as well. The button is down
for the new player at once, and letting go of the key is that player's release. (ADR-0080 §2.)

**6.4.7.4** **A reload keeps the keyboard's player**, and runs top level again (ch5 §5.5), so
a call there counts again. **A program that starts again from its beginning finds the
keyboard at player 0**, before its top level runs. (ADR-0080 §2.)

**6.4.8** `connected(player)` means **"has produced input"**, not "is physically
attached". It is false until the player does, and then true, also once their gamepad is
unplugged, until the program starts anew. (ADR-0011, *conformance*; ADR-0084 §1.)

**6.4.9 Pointer position is reported in logical-canvas space** — the fit removed,
the `Target`'s camera transform **not** applied. (ADR-0011, *the pointer*;
ADR-0030 §4.)

**6.4.10** **A pointer in the letterbox bars reports a position outside the
canvas rect.** It MUST NOT be clamped. `pointer_over()` is what asks the
question. (ADR-0011, *the pointer*, with ADR-0030 supplying the precondition that
bars exist.)

**6.4.10.1** `pointer_over()` is true while the pointer is over the canvas, and false in a
bar, outside the window, and before a pointer was first seen. **A pointer that left the
window keeps the last position it had there.** (Authored by repair —
[#266](https://github.com/ludo-lang/ludo/issues/266).)

**6.4.11** **Pointer lock is a request that can fail**, never a setter.
(ADR-0011, *the pointer*.)

**6.4.11.1** `pointer_motion()` is how far the pointer moved since the frame before, in canvas
points, locked or not. Under a lock it goes on where a screen's edge would have stopped the
pointer. The first place a pointer is seen at, and the way back from a lock, are no motion.
(Authored by repair —
[#267](https://github.com/ludo-lang/ludo/issues/267).)

**6.4.11.2** **`pointer_locked()` is what is true at the latch**, never what was asked for: a
request is granted at a later frame than the one that made it, or not at all, and nothing else
reports it. A window without the keyboard MUST refuse, and a browser grants a lock only after the
player's own click or key. A program that was refused MAY ask again, in every frame if it likes.
**While the pointer is locked, `pointer_position()` and `pointer_over()` stay as they were**, and
the pointer is back there when the lock ends. (Authored by repair —
[#267](https://github.com/ludo-lang/ludo/issues/267).)

**6.4.11.3** `set_cursor_visible` is a setting of the program's, which `cursor_visible()` gives
from the next frame on; it is `true` at first. The cursor is not drawn under a lock either, and
that does not change the setting. (Authored by repair —
[#267](https://github.com/ludo-lang/ludo/issues/267).)

**6.4.11.4** **The lock ends when the program releases it, when the window loses the keyboard, when
the player takes the pointer back, as with Esc in a browser, when a fault pauses the program, when
it starts again from its beginning, and when it ends.** Only another request brings it
back. In a browser, the window is the browser's: where the page around a game's frame takes the
keyboard, the lock stays. The cursor is also shown while a program is paused, and once it has
ended. (Authored by repair —
[#267](https://github.com/ludo-lang/ludo/issues/267).)

**6.4.12** `scroll()` is a `Vec2` delta, and horizontal scroll exists.
(ADR-0011, *the pointer*.)

**6.4.12.1** It is how far the wheel turned since the frame before, and 1.0 is one notch; a
trackpad gives fractions. **Its `y` points down, as the canvas's does (§4.1.1)**: rolling
towards the player is positive. Its `x` points right. A player's own setting that turns
scrolling around is applied. (Authored by repair —
[#266](https://github.com/ludo-lang/ludo/issues/266).)

### 6.5 The raw layer

**6.5.1 Keys are identified by what they print. Keys that print nothing are
identified by position.** This is one rule. (ADR-0011, *the raw layer*.)

**6.5.2** `Key` is a **closed enum**, and a key it does not name is **dropped**
— invisible to the program. (ADR-0011, *the raw layer*.)

**6.5.2.1** Its 108 members are:

| Keys | Members |
|---|---|
| Letters | `a` to `z` |
| Number row | `digit_0` to `digit_9` |
| Symbols | `space`, `minus`, `equals`, `plus`, `left_bracket`, `right_bracket`, `backslash`, `semicolon`, `apostrophe`, `backtick`, `comma`, `period`, `slash` |
| Editing and moving | `escape`, `enter`, `tab`, `backspace`, `insert`, `delete`, `home`, `end_key`, `page_up`, `page_down`, `up`, `down`, `left`, `right` |
| Modifiers | `left_shift`, `right_shift`, `left_control`, `right_control`, `left_alt`, `right_alt`, `left_super`, `right_super` |
| Function and lock keys | `f1` to `f12`, `caps_lock`, `num_lock`, `scroll_lock`, `print_screen`, `pause`, `menu` |
| Number pad | `keypad_0` to `keypad_9`, `keypad_add`, `keypad_subtract`, `keypad_multiply`, `keypad_divide`, `keypad_decimal`, `keypad_enter` |
| International | `intl_backslash`, `intl_ro`, `intl_yen` |

A digit is `digit_1` and not `one`, which is a `Button` (§6.2.1). The End key is
`end_key` because `end` is reserved in every position (ch1 §2.3). (Authored by
repair — [#200](https://github.com/ludo-lang/ludo/issues/200).)

`plus` is the key that prints `+` with no modifier held, as on a German or an Italian
board. A US board has none: there `+` is Shift and `equals`. The number pad's is
`keypad_add`. (ADR-0090 §1.)

**6.5.2.2** The letters, the number row and the symbols are the keys that §6.5.1
identifies by what they print. **Every other member is identified by its position**,
the number pad and the three international keys included. `intl_backslash` is the key
between the left Shift and the bottom letter row, `intl_ro` the one beside the right
Shift on a Japanese board, and `intl_yen` the one beside its Backspace. Each is that
member whatever it prints, or two keys of one board could be one `Key`. (Authored by
repair — [#200](https://github.com/ludo-lang/ludo/issues/200).)

**6.5.2.3 What a key prints is what it prints with no modifier held**, with two
exceptions. A number-row key that needs Shift for its digit, as on a French board, is
that digit. A letter key of a layout with no Latin letters is the letter at its place
on a US board. A key held while the layout changes stays the `Key` it was. (Authored
by repair — [#200](https://github.com/ludo-lang/ludo/issues/200).)

**6.5.3** The international keys are **named in**. F13–F24, media and vendor keys
are **out**. (ADR-0011, *the raw layer*.)

**6.5.4** There is **no `unknown(u32)` key variant**. (ADR-0011, *the raw
layer*.)

**6.5.5** **Modifiers are ordinary `Key` members, with left and right
distinguished.** There is **no modifier bitset**. (ADR-0011, *the raw layer*.)

**6.5.6** `$.input.text()` returns **the text composed this frame**, as
**`[]u8`** — not `string`, because composed text is not a literal — and the view
is **runner-owned memory valid until the frame entry returns**. (ADR-0011,
*`text()` is not an escape hatch*, as stamped by ADR-0043 §11.)

**6.5.6.1** It is UTF-8, in the order it was typed, with dead keys, input methods and
auto-repeat applied. **What was typed since the frame before is in this frame and in no
other**, however often it is read, and it is empty when nothing was. A program cannot write
to the view (ch3 §6.8), and keeps the text by copying it. (ADR-0011, *`text()` is not an escape
hatch*; ADR-0090.)

**6.5.6.2** **It holds no control characters**: none below U+0020, and not U+007F. Enter, Tab
and Backspace are therefore never in it, on any host. A program reads them as `Key`s. (ADR-0090 §2.)

**6.5.6.3** **Text is composed only for a program that calls `text()` somewhere in its source.**
In such a program an input method or a dead key MAY keep a key for itself, and that press is
then no `Key`'s and no `Button`'s. Any other program is told of every key. (ADR-0090 §3.)

**6.5.7** **There is no general event queue.** Polling is the whole input model,
and `text()` is the one sequence, scoped to one frame. (ADR-0011, *`text()` is
not an escape hatch*.)

**6.5.8** **`key_label` is refused by name** and MUST NOT be added: it is
unimplementable in a conforming browser. The mandated idiom for a rebind screen
is to read `key_pressed` for the binding and `text()` for the label **in the same
frame**. (ADR-0011, *`key_label` is rejected by name*; ADR-0006's negative web
obligation.)

**6.5.9** **`mapping_for(action)` is not mandated.** A game renders its own glyphs
from `last_source()` plus a `Button` value. (ADR-0011, *`key_label` is rejected by
name*.)

**6.5.10** **A controller name is not exposed.** (ADR-0011, *the mandated set*.)

### 6.6 The mandated set

**6.6.1**

```
# Virtual controller
$.input.direction(side: Side = .left, player: int = 0) -> Vec2
$.input.button_down(b: Button, player: int = 0) -> bool
$.input.button_pressed(b: Button, player: int = 0) -> bool
$.input.button_released(b: Button, player: int = 0) -> bool
$.input.connected(player: int = 0) -> bool
$.input.set_keyboard_player(player: ?int)
$.input.gamepad_present(player: int = 0) -> bool
$.input.last_source() -> Source

# Any device
$.input.any_pressed() -> bool

# Pointer
$.input.pointer_position() -> Vec2
$.input.pointer_motion() -> Vec2
$.input.pointer_over() -> bool
$.input.pointer_down(b: PointerButton) -> bool
$.input.pointer_pressed(b: PointerButton) -> bool
$.input.pointer_released(b: PointerButton) -> bool
$.input.scroll() -> Vec2
$.input.set_cursor_visible(visible: bool)
$.input.cursor_visible() -> bool
$.input.request_pointer_lock()
$.input.release_pointer_lock()
$.input.pointer_locked() -> bool

# Raw keyboard, plus text
$.input.key_down(k: Key) -> bool
$.input.key_pressed(k: Key) -> bool
$.input.key_released(k: Key) -> bool
$.input.text() -> []u8
```

Five types: `Key`, `Button`, `Side`, `PointerButton`, `Source`.

```
Side           = left | right
PointerButton  = left | middle | right
Source         = keyboard | mouse | gamepad
```

(ADR-0011, *the mandated set*; `text()`'s return type from ADR-0043 §11; `gamepad_present` from
ADR-0084.)

**6.6.2** **No `$.input` call takes a descriptor struct**: every call takes two
parameters or fewer, so §1.1.5 does not fire. (ADR-0011, *the mandated set*.)

**6.6.3** `last_source()` is what a game reads to switch glyph art the instant the
player switches devices. (ADR-0011, *the mandated set*.)

**6.6.3.1 What counts as used** is a key that has a `Key` member (§6.5.2) going down, a
pointer button going down, the wheel turning, the pointer moving, a pad's button going down,
a stick outside its dead zone (§6.3.4.1) and a trigger that is down. Letting go of something
is not using it. Before any of these it is `keyboard`. (Authored by repair —
[#266](https://github.com/ludo-lang/ludo/issues/266).)

**6.6.4** **`to_world` is not in `$.input`** — see §4.2.8. (ADR-0011, *the
mandated set*.)

**6.6.5** **`any_pressed()` is true in a frame where any of these goes down**: a key that has a `Key`
member (§6.5.2), a pointer button, or, on a gamepad in any slot, one of the twelve `Button`s, the
triggers included, or a way of the d-pad. It is an edge as §6.4.1 has it: holding does not keep it
true, a second press while something else is held is one more, and §6.4.1.1 holds for it. (ADR-0085
§1, §2.)

**6.6.5.1** **Movement is no press**: not the pointer's, the wheel's or a stick's. This is therefore
narrower than what §6.6.3.1 counts as used. A key that has no `Key` member does not count even where
§6.7.1 makes it a `Button`, nor does a gamepad's button that is none of the twelve. (ADR-0085 §1, §2.)

### 6.7 The normative default binding table

**6.7.1** The table names keyboard keys by **physical position** (US legend),
while the `Key` enum is layout-mapped (§6.5.1). This is deliberate: a binding is a
fact about where a control sits, and the physical addressing never surfaces as a
`Key` value.

| Control | Pad | Keyboard (its player's, §6.4.7) |
|---|---|---|
| `direction(.left)` | D-pad + left stick | `WASD` + arrow keys |
| `direction(.right)` | Right stick | Face-button keys, per §6.3.6 |
| `one` | South | `Space`, `K`, `Z` |
| `two` | East | `L`, `X` |
| `three` | West | `J`, `C` |
| `four` | North | `I`, `V` |
| `five`, `six` | Left, right shoulder | `Q`, `E` |
| `seven`, `eight` | Left, right trigger | `1`, `3` |
| `nine`, `ten` | Start, select | `Enter`, `Tab` |
| `eleven`, `twelve` | Left, right stick click | `Left Shift`, `Right Shift` |

(ADR-0011, *the normative default binding table*;
[ADR-0070](../adr/0070-every-face-button-has-a-key-under-each-hand.md) §1.)

**6.7.1.1** **A button is down while any of its keys is.** Pressing a second key of a
button that is down is no press, and letting go of one while another is held is no
release. (ADR-0070 §1.)

**6.7.2** **The keyboard's bindings are one player's**: player 0's until the program
names another, or none (§6.4.7.2). The other players have no keyboard bindings.
(ADR-0011, *the normative default binding table*, as amended by ADR-0080 §1.)

### 6.8 How input reaches the frame

**6.8.1** Input is read by **ambient calls**, not delivered as a value at the
frame entry. (ADR-0011, *how input reaches the frame*.)

**6.8.2 Input is latched once per frame, before the frame entry runs.** Every
query within one frame observes the same snapshot, so two calls cannot disagree.
There is no ambient *state*, only an ambient *constant*. (ADR-0011, *how input
reaches the frame*; *conformance*.)

**6.8.2.1** **Top level reads no input.** It runs before the first frame, so
nothing is latched. A query under `$.input` that top level reaches is a **compile
error**, which names the call, and where the call is in a function also the place at
top level that leads to it. **Top level reaches each function that it names, called
or not**, each that those name in turn, and each constant and field default that it
uses. **Named cost: a top-level binding cannot hold a function that reads input.**
([ADR-0078](../adr/0078-top-level-reads-no-input-and-no-render-scale.md).)

**6.8.3** §6.8.1 does not extend to the screen's `Target`, which is delivered at the
entry (§4.2.6). (ADR-0011, *how input reaches the frame*; the conflict it raised
resolved by ADR-0013.)

---

## 7. `$.video`

**7.1**

```
$.video.render_scale()             -> f32
$.video.set_render_scale(s: f32)
$.video.fullscreen()               -> bool
$.video.set_fullscreen(on: bool)
```

Four functions, no types, no values. (ADR-0038 §10, §13.)

**7.2 Render scale is the spec's only performance escape hatch**, for the player
or the program. (ADR-0038, opening.)

**7.3** The arithmetic, given chapter 5's fit factor `k`:

```
render scale  s ∈ [0.25, 1.0], quantised to sixteenths
rasterise at  s · k
present at    k
```

At `s = 1` nothing whatsoever changes. Below 1, the frame is rasterised into an
offscreen target at `s · k` and resampled up to `k` for presentation. (ADR-0038
§1.)

**7.4** **The world a program draws is identical at every scale.** `s` changes
only the number of device pixels shaded. (ADR-0038 §1.)

**7.5** **`s > 1` is not legal.** The ceiling is `1.0`. (ADR-0038 §2.)

**7.6** The hatch **covers all rendering**, at every conformance rung, and is not
confined to the shader rung. (ADR-0038 §3.)

**7.7** An implementation **MUST NOT require an intermediate render target at
`s = 1`**, and **MAY** use one only below it. Where it does, it allocates at most
one, never larger than the window. (ADR-0038 §4.) A target image (§4.12) is the program's own
and is not one of these.

**7.8** **The runner MUST provide an affordance** for setting the render scale,
and **the program may set it** through its own menu. (ADR-0038 §5; ADR-0025 §3.)

**7.9 The scale is not the program's to cache.** The runner may change it without
telling the program; a program reads it when it needs it. The same discipline
binds the fullscreen pair. (ADR-0038 §5, §10; ADR-0025 §3.)

**7.9.1** **Top level does not read the scale.** `$.video.render_scale()` is under
§6.8.2.1's rule, with the same error. Setting the scale there is legal. (ADR-0078.)

**7.10** **Runner-adaptive scaling is refused.** A conforming runner MUST NOT
lower the render scale on its own initiative. Adaptive behaviour is expressible in
program code and belongs there. (ADR-0038 §5.)

**7.11** The argument is `f32` and is **quantised to the nearest sixteenth in
`[0.25, 1.0]` — thirteen legal values**. The getter returns the **quantised
value**, never the argument. (ADR-0038 §8.)

**7.12** **Out-of-range input is clamped silently**, never faulted. (ADR-0038
§8.)

**7.13** **No new quantity type is minted** for the scale: it is a unitless ratio.
(ADR-0038 §8; ADR-0016 §4.)

**7.14** The upscale resample from `s · k` to `k` is **linear, fixed, on both
style tokens**. (ADR-0038 §7.)

**7.15** §7.14 **does not touch content sampling**: `crisp` stays nearest and
`smooth` stays linear for how draws sample their textures, at whatever rate the
frame is rasterised (§4.11.4). The linear rule governs one whole-image resample at
the end. (ADR-0038 §7.)

**7.16** The render scale is **runner-owned state that survives relaunch**. This
specification names no file, no format and no location. (ADR-0038 §9; ADR-0025
§6.)

**7.17** **Who set the scale is not recorded**, and a program's adaptive
controller therefore persists whatever it converged to. (ADR-0038 §9.)

**7.18** **A program cannot observe §7.3's offscreen target, its size, or the
resample.** The scale is visible through its own getter and nowhere else (§4.9.11).
(ADR-0038 §11.)

**7.19** **The render scale has no effect on input mapping.** `s` is applied after
the coordinate transform, so aiming is unaffected at every scale. (ADR-0038 §11;
§6.4.9.)

**7.20 `$.video` is not a precedent.** `$.video.resolution()`, `$.video.size()`
and `$.video.dpi()` remain refused: they return hardware magnitudes and no
mandated facility needs them. The existence of the root does not admit them, and a
future proposal to add one runs the full admission test with no head start.
(ADR-0038 §10; ADR-0028 §6.)

**7.21** Neither pair belongs in `$.graphics`: every `$.graphics` call takes a
`Target` or an `Image`, and these take neither. (ADR-0038 §10.)

**7.22** The roots `$.screen`, `$.view`, `$.settings`, `$.prefs` and `$.window`
are **refused by name**, as are bare root-level spellings of these four calls.
(ADR-0038 §10.)

---

## 8. `$.storage`

**8.1** A storage slot is declared in the same form as an asset, minus the source
string:

```ludo
extern storage save1
extern storage save2
```

`storage` occupies the kind-noun slot, and the **core grammar gains nothing**
(ch1). (ADR-0026 §3.)

**8.2** **Slot names are fixed at compile time.** There is **no runtime key
construction, no path, no directory and no string lookup**. (ADR-0026 §3.)

**8.2.1** **Only the entry file declares a slot.** A slot is mutable state that
outlives the program, so chapter 5 §4.2.1's rule for `persist` is its rule too,
and chapter 5 §8.2's licence for assets, which are immutable content, is not. An
`extern storage` in an imported module is a **compile error**; a module or a
library takes the slot as a parameter (§8.2.2). (Authored by repair, Band 5 —
[#147](https://github.com/ludo-lang/ludo/issues/147).)

**8.2.2 The type of a declared slot is `$.storage.Slot`.** Any function of any
module may take one, and `read` and `write` it:

```ludo
pub fn load(slot: $.storage.Slot) -> ?[]u8
  slot.read()
end
```

A `Slot` is a name for the slot and not its contents, so a copy of one is the
same slot, and two slots stay two wherever they are passed. Writing changes what
is in the slot and not the `Slot`, so `write` takes no mark. (ADR-0086 §1.)

**8.2.3 A `Slot` comes from an `extern storage` declaration and from nowhere
else.** It has no literal, no default, no cast from a number or a name, and no
call returns a new one. The entry file's declarations are therefore all the slots
a program has. (ADR-0086 §1.)

**8.2.4** **A `Slot` may be kept wherever an `Image` may**: in a field, an array,
a container or a `persist`. The slot is the runner's for the life of the process
(§8.12), so nothing outlives it. It is no constant, so a `const` MUST NOT hold
one. (ADR-0086 §2.)

**8.2.5** **A `Slot` has no operator.** Comparing two, with `==`, `!=` or an
ordering, is a **compile error**, and so it is for a `distinct` type over
`Slot`. (ADR-0086 §3.)

**8.3** A program declares as many slots as it wants. (ADR-0026 §3.)

**8.4**

```
$.storage.write(slot: Slot, bytes: []u8) -> !
$.storage.read(slot: Slot)               -> ?[]u8
```

A slot has these two functions, and a folder has its own (§8.22, §8.23, §8.26 to §8.29). (ADR-0026 §4.)

**8.4.1** `write`'s error set is `$.storage.WriteError`, whose variants are
`oversize`, §8.10's refusal, and the `OutOfMemory` every mandated facade error set
absorbs (ch3 §9.6.1; ADR-0042 §3). The call allocates nothing from the program, so
no implementation makes the second today and §8.10's refusal is the only failure a
program sees (§8.11); a `match` over the set names both. (Authored by repair,
Band 6 — [#148](https://github.com/ludo-lang/ludo/issues/148); corrected by
[#129](https://github.com/ludo-lang/ludo/issues/129)'s spec review, because it
said the set does not absorb.)

**8.5** **The payload is `[]u8`, and this specification blesses no serializer.**
Serialization is a library's job. (ADR-0026 §4; ADR-0014.)

**8.6** `?[]u8` carries first-launch: **a slot never written reads absent**, and
the check is the bind. There is **no `exists` predicate**. (ADR-0026 §4; ch2 §9.)

**8.6.1 The view shows what the slot held when it was read.** A later `write` does
not change it, and the next `read` gives what was written (§8.13). It is
**runner-owned memory valid until the frame entry returns**, as `text()`'s is
(§6.5.6), or for the life of the process where top level takes it (ch5 §2.6). No
binding of the program is its origin, so nothing the program marks or moves ends
it (ch3 §7), and it is never writable (ch3 §6.8). A slot written with no bytes
reads present and empty, not absent. (Authored by repair —
[#200](https://github.com/ludo-lang/ludo/issues/200).)

**8.7 The read resolves before top level runs.** There is no loading state and
nothing to poll. (ADR-0026 §5.)

**8.8 The write is submit-and-forget.** It never blocks and returns no
completion. The runner flushes it — at the latest, at the last moment the host
guarantees it can run code. (ADR-0026 §5, as restated by ADR-0041.)

**8.9** An implementation **MUST accept a write of at least 1 MiB per slot**. A
larger write **MAY** be refused, **MUST** be reported as an error value, and
**MUST NOT** be silently truncated. (ADR-0026 §6.)

**8.10** **Oversize is knowable at the call** and is returned as an error value at
the call site. (ADR-0026 §7; #10.)

**8.11** **IO failure — disk full, quota denied, storage evicted — happens after
the call returns, and the program never learns of it.** The runner reports it on
chapter 7's diagnostic stream. There is **no status channel and no
did-my-write-land query**. (ADR-0026 §7.)

**8.12 Slots resolve once per process and are never re-resolved.** (ADR-0026 §8.)

**8.13** Read-after-write within a process returns what was written. (ADR-0026
§8.)

**8.14** A reload **preserves resolved contents** exactly as it preserves
`persist`. The runner's only reload obligation is to **flush pending writes before
the swap**. (ADR-0026 §8; #17.)

**8.14.1** A `Slot` that a `persist` holds is the same slot after a reload,
wherever its declaration is now. If the new version no longer declares it, it
stays readable and writable until the process ends. (ADR-0086 §2.)

**8.15** **Live state for the quiescence predicate is `persist`, plus declared
assets, plus resolved storage contents.** The predicate itself is chapter 5's.
(ADR-0026 §8, amending ADR-0024.)

**8.16** **A fault does not discard a submitted write**, including one submitted
in the faulting frame. (ADR-0026 §8; #18.)

**8.17 No settings concept ships.** There is no `$.settings`. Volume and key
bindings are program-defined and belong in a declared slot; fullscreen and render
scale are runner-owned because the runner implements them (§7). (ADR-0026 §9;
ADR-0038 §10.)

**8.18** The 1 MiB round-trip — write, relaunch, read back identical — is a
**core, headless** conformance test. The rung wording is chapter 8's. (ADR-0026
§6.)

**8.19 A tool declares the folder it works in**, in a slot's form:

```ludo
extern folder project
```

**Only the entry file declares a folder, and it declares one.** An
`extern folder` in an imported module, a second one, and one with a path are
each a **compile error**. The person who starts the tool says which folder it is
(ch5 §1.8). A program that declares none can name no file. (ADR-0099 §1.)

**8.20 The type of a declared folder is `$.storage.Folder`.** Like a `Slot`
(§8.2.3), it comes from its declaration and from nowhere else, so **a library
reaches the folder that it is handed and no other**. It is a name and not the
files, so a call that takes one takes no mark. (ADR-0099 §1.)

**8.20.1** It may be kept wherever a `Slot` may (§8.2.4), and it is no constant.
It stays the same folder until the process ends, through a reload too. (ADR-0099
§1; authored by repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.20.2** **It has no operator**, as a `Slot` has none (§8.2.5). (Authored by
repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.21 A file is named by its path from the folder**, as UTF-8 bytes with `/`
between two names, on every system. There is one spelling for each file. A path
that starts at a root, that has a part `..`, or that a link leads out of the
folder by, is **`outside`** (§8.23.1), and an implementation MUST NOT read or change
what is there. An empty path, and one with an empty part or a part `.`, names nothing and
is `missing`. (ADR-0099 §2, §4; one spelling authored by repair —
[#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.21.1** A `..` is refused also where the path would come back. What else a
system reads as more than a name is `outside` too: on Windows, a `\` and a `:`.
(Authored by repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.22**

```
$.storage.list_files(folder: Folder)                -> usize rescue FileError
$.storage.listed_file(folder: Folder, index: usize) -> []u8
```

**`list_files` takes a listing, and gives how many files are in it. `listed_file`
gives the path of one**, from 0. A listing has the files in the folder and in the
folders inside it, in the order of their paths' bytes. Folders themselves are not
in it. Where the system does not let the tool list one of them, the call fails. (ADR-0099 §4; the last rule authored by repair —
[#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.22.1 A listing stays as it is until the next one**, whatever becomes of the
files, so a loop over it is not disturbed. A `list_files` that fails leaves the one
before it. An index outside the listing is a **fault**, as it is for a view (ch3
§6.11), and before the first `list_files` every index is. (ADR-0099 §4; the fault
authored by repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.22.2 A name that begins with a dot is left out**, with everything in a folder
that has one. So is a link: what it leads to is outside the folder, or in the
listing by its own path. Either may still be read. (ADR-0099 §4; links authored by
repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.23**

```
$.storage.read_file(folder: Folder, path: []u8) -> []u8 rescue FileError
```

**It gives what the file holds now**, after a change by another program too. An
empty file reads present and empty. (ADR-0099 §4.)

**8.23.1** `$.storage.FileError` is the error set of a folder's calls. Its variants
are `missing`, no file at the path, or none that the system lets the tool see;
`outside` (§8.21); `failed`, the system did not do it; and the `OutOfMemory` every
mandated facade error set absorbs (ch3 §9.6.1). A folder is no file, so reading one
is `missing`, and so is a link that leads to nothing. (ADR-0099 §4; what is
`missing` authored by repair — [#360](https://github.com/ludo-lang/ludo/issues/360).)

**8.24 What `listed_file` and `read_file` give is runner-owned memory**, valid as
long as a slot's bytes are and with §8.6.1's other rules: no later call and no
change to the file shows in it. (ADR-0099 §4.)

**8.25 Each of these calls finishes before it returns, and says how it went.**
There is nothing to poll. This is an exception to R1 and R7 (§10.2, §10.11), which
exist because a browser cannot wait for a file. A tool does not run in one (ch5
§1.8.1), and a slow disk holds up the tool's own frame and nobody's game.
(ADR-0099 §3.)

**8.26**

```
$.storage.write_file(folder: Folder, path: []u8, bytes: []u8) -> !
```

**The file then holds these bytes and no others.** The file, and the folders of its
path, are made where there are none. The error set is `FileError`.
(ADR-0099 §2, §4.)

**8.26.1 A write that fails leaves the old file whole**, and makes none where there
was none. The bytes go to a new file beside the old one, which takes its place once
the disk has them, so that a full disk or a crash loses nothing. Folders that the
write had made may stay. (ADR-0099 §3; the folders authored by repair —
[#361](https://github.com/ludo-lang/ludo/issues/361).)

**8.26.2** What is `outside` or `missing` by §8.21 is so here, and nothing is
written. Where a folder has the path, or a file has the path of one of its folders,
the write is `failed`, and so is one to a file that the system lets the tool only read. Through a
link that stays inside, the file that it leads to is written, and the link stays. A
link that leads to nothing is `missing`, as it is for reading, and so is every path
once the tool's folder itself is gone. (Authored by repair —
[#361](https://github.com/ludo-lang/ludo/issues/361).)

**8.27**

```
$.storage.file_version(folder: Folder, path: []u8) -> u64 rescue FileError
```

**It is another number once the file was changed**, by this program or by any other,
and the same number otherwise. A tool asks it instead of reading each file again. It
is never `0`, which is free to mean that the tool has not read the file yet, and it
reads `missing` where `read_file` would. (ADR-0099 §4; `0` authored by repair —
[#361](https://github.com/ludo-lang/ludo/issues/361).)

**8.27.1** A change gives a number greater than every one before it for that path.
Every `write_file` that succeeds is a change, with the same bytes too. So is a link
that leads to another file, and a file that is back after the call found it `missing`, or after
`delete_file` or `rename_file` took it from the path.
A change by another program is known by what the system says of the file, its size and
its times, so a write that leaves the bytes as they were may count, and two within one
tick of the system's clock may count as one. A version means something only until the
process ends, through a reload and a restart. (Authored by repair —
[#361](https://github.com/ludo-lang/ludo/issues/361).)

**8.28**

```
$.storage.delete_file(folder: Folder, path: []u8) -> !
```

**There is then no file at the path**, and a listing that is taken right after does not
have it. The folders of the path stay. The error set is `FileError`, and a call that
fails leaves the file as it was. (ADR-0099 §2, §3.)

**8.28.1** It is `outside` or `missing` where `read_file` would be, so a folder is not
deleted. A file that the system lets the tool only read is `failed`, as it is for
writing. Through a link that stays inside, the file that it leads to is deleted, and the
link stays and leads to nothing. (Authored by repair —
[#396](https://github.com/ludo-lang/ludo/issues/396).)

**8.29**

```
$.storage.rename_file(folder: Folder, path: []u8, to: []u8) -> !
```

**The file is then at `to`, with the bytes that it had, and no longer at `path`.** Both
are paths from the folder (§8.21), so a rename may move the file to another folder in
it, and the folders of `to` are made where there are none. The error set is `FileError`.
**It never writes over another file**: where a file or a folder has the path `to`, the
call is `failed`. So it is where `to` is `path`. (ADR-0099 §2, §3; the folders and the
same path authored by repair — [#396](https://github.com/ludo-lang/ludo/issues/396).)

**8.29.1** For `path` it is `outside` or `missing` where `read_file` would be, and for
`to` where `write_file` would be. A call that fails leaves every file as it was, and
folders that it had made may stay. Through a link that stays inside, the file that it
leads to is renamed, and the link stays; a link at `to` has that path. Where the system
finds a file by its name in any case, another case of the file's own name is not taken,
and the file gets it. (Authored by repair —
[#396](https://github.com/ludo-lang/ludo/issues/396).)

---

## 9. Shader ludo and the `extern shader` declaration

**9.1 Shaders are opt-in.** A conforming implementation may support none, and a
program may ship without touching one. (ADR-0008, opening.)

**9.2** There are **two authoring paths**: shader ludo, and a `.wgsl` file named
by an `extern shader` declaration. Together they define the **shader conformance
rung**; the rung itself is chapter 8's. (ADR-0008 §1, §8; ADR-0037.)

**9.3** An `extern shader` declaration or shader-ludo source, built against an
implementation that does not claim the shader rung, is a **compile error naming
the declaration** under chapter 7's envelope — never a runtime fault. (ADR-0037,
amending ADR-0008.)

**9.4** The **shader IR and its emitters are not specified here** and are not
mandated. What is specified is the dialect's rules and the checker obligation.
(ADR-0008 §1.)

**9.5** The dialect **may not exceed what the shared IR expresses**, which is
fixed at the intersection the renderer targets. (ADR-0008 §1; ADR-0002.)

**9.6 Shader ludo is a strict subset of ludo.** Everything it accepts means what
it means on the CPU. (ADR-0008 §2.)

**9.7** **Removals are free**: no allocators, no pools, no handles, no `List` or
`Map`, no `defer`, no `unsafe`, no FFI, no recursion. (ADR-0008 §2.)

**9.8 Additions are excluded rather than granted new syntax.** Anything that
cannot be expressed with existing language machinery is **excluded from the
dialect**. (ADR-0008 §2.)

**9.9** Consequently: texture and sampler handles are **`distinct` opaque types in
the `$.` root**; stage builtins and sampling are **ordinary free functions** in a
shader-only stdlib module; **address spaces ride on the binding declaration**, not
on the type; and **uniformity is a checker rule with a named diagnostic**, never a
type-system feature. (ADR-0008 §2.)

**9.10 Shader ludo covers the vertex and fragment stages. Compute shaders are
authored as `.wgsl` only.** (ADR-0008 §3.)

**9.11** Within shader ludo, indexing into a fixed-size array is **provably in
range**, so the out-of-bounds guarantee is **vacuous rather than violated**.
Dynamic indexing into a variable-length storage buffer is what §9.10 deletes.
(ADR-0008 §3.)

**9.12** Texture **sampling is not indexing**: clamp-versus-repeat is a **declared
parameter of the sampler**, so the behaviour is in the signature. (ADR-0008 §3.)

**9.13 Integer overflow is the one enumerated semantic difference** between CPU
ludo and shader ludo: GPU integer arithmetic wraps, and the difference is written
here rather than discovered. An implementation MUST NOT emit in-shader overflow
checks with a readback to report them. (ADR-0008 §3.)

**9.14** A shader function is a **marked declaration, never a magic name**. The
markers are the **`#vertex` and `#fragment` attributes**, reusing the attribute
mechanism; **no new keyword is spent**. (ADR-0008 §4.)

**9.15** The marker is what puts the checker into shader mode: a function is
checked as CPU ludo or as shader ludo, never ambiguously. (ADR-0008 §4.)

**9.16 An unmarked function that stays inside the subset is callable from both CPU
and shader code.** (ADR-0008 §5.)

**9.17** **Calling a `#vertex` or `#fragment` function from CPU code is a compile
error.** (ADR-0008 §5.)

**9.18** The blessed math types (§3) stay **library types in the `$.` root**, and
the shader emitter **recognises them by name**, mapping them to GPU primitives.
They are not built-in types. (ADR-0008 §6.)

**9.19** §9.18 is what fixes the blessed set at what the GPU can express — the
veto §3.2 satisfies. (ADR-0008 §6; ADR-0016 §2.)

**9.20 Sampling is two calls:**

- **`sample(tex, uv)`** — automatic detail level, legal **only in straight-line
  fragment code**.
- **`sample_level(tex, uv, level)`** — caller-stated level, **legal anywhere**.

The restriction on the first is a **checker rule with a named diagnostic**.
(ADR-0008 §7.)

**9.21 A `.wgsl` file is named by an `extern shader` declaration in ludo source**,
in the same shape as an `extern` C declaration. The compiler reads the file when it
reads the declaration. There is **no build configuration and no intermediate
compilation step**. (ADR-0008 §8.)

**9.22** A `.wgsl` file is **not an asset** and does not pass through an asset
pipeline. (ADR-0008 §8; #12.)

**9.23** An `extern shader` declaration **carries no `unsafe`**, because §9.24
checks the shader side. (ADR-0008 §8; contrast #29.)

**9.24 The interface check compares three things and nothing more:**

1. the **parameter block's layout** — field order, types, sizes;
2. the **resource list** — how many textures and buffers, in which slots, of which
   kind;
3. the **vertex input list**.

The toolchain parses the **declaration surface only**, never expression semantics
and never codegen. (ADR-0008 §9; ADR-0003.)

**9.25** Item 1 is decidable because every struct's byte layout is computable from
its declaration text alone (ch3 §8.2). (ADR-0008 §9; #25.)

**9.26** **A WGSL type ludo cannot name is a compile error naming the type and the
field** — never accepted-and-skipped. (ADR-0008 §9.)

**9.27** **The mismatch is reported at the `extern shader` declaration in ludo
source**, with the `.wgsl` file and its declaration named as the counterparty.
(ADR-0008 §9.)

**9.28** **A failed shader recompile retains the last-good pipeline, reports an
error value, and does not fault.** This is a full-conformance obligation; the rung
wording is chapter 8's. (ADR-0008 §10.)

---

## 10. The platform layer

**10.1** The following eight rules constrain the **platform-layer API**, which is
not specified here. They appear in this chapter because each either binds the
mandated surface above it or is observable through it. (ADR-0006, *scope*.)

**10.2 R1 — Nothing in the platform-layer API may block.** Every wait is a poll or
a host-driven callback. A blocking read is not permitted in loading either.
The files of a tool are the one exception (§8.25). (ADR-0006 R1; ADR-0099 §3.)

**10.3** R1's asset case is resolved by the entry file's top level running to
completion **before any frame** (chapter 5). In-frame streaming is the deferred
case, not the default. (ADR-0006 R1; #26.)

**10.4 R2 — The backend seam is one struct of non-capturing function pointers.** A
loaded backend and a linked backend MUST be the same interface. (ADR-0006 R2.) The
language consequence — function pointers exist as a type, with no capture and no
closure — is chapter 2 §7. (ADR-0017.)

**10.5 R3 — There is no conditional compilation; a backend is a module.** Target
selection happens **at build**, by which modules the build includes, never inside a
function body. (ADR-0006 R3.) The module-set consequence is chapter 4 §10, where the
backend is a **build input the toolchain supplies**, claiming no name and keyed in no
mapping (ch4 §10.2; ADR-0054).

**10.6 R4 — The unavailable-backend error has the same signature on every
target.** A signature that differs by target is forbidden; a build whose path never
returns the error still declares it. A backend satisfies a declared nominal
interface, so a divergent signature is a **type error**, not reviewer discipline.
(ADR-0006 R4, as amended by ADR-0014.)

**10.7 R5 — Audio is pushed from the frame entry; nothing calls program code
back.** Mixing happens in the frame entry, on the main thread, in ordinary ludo
code, and the platform layer's audio API is push-only. **No ludo-visible
off-thread callback exists.** (ADR-0006 R5, confirmed and generalised by
ADR-0024.)

**10.8** Audio DSP spends frame budget: audio load and frame overrun are the same
budget. (ADR-0006 R5; #19 P7.)

**10.9 R6 — The audio API copies, reports, and never demands.** Its four clauses
are transcribed at §5.5.5 (copy, not a mapped region), §5.5.6 (the device reports
its rate; f32 interleaved), §5.7.1 (a monotonic play cursor in sample frames) and
§5.5.2 (the caller polls free space and fills it). (ADR-0006 R6.)

**10.10** Audio latency is a **ring depth the program chooses**, and is therefore a
visible number rather than a hidden backend property. (ADR-0006 R6.)

**10.11 R7 — File IO is request-and-poll, never a blocking read.** Compressed audio
is decoded by the implementation, not by the host's decoder, and an underrunning
stream outputs silence and reports (§5.7.6). The files of a tool are read at the
call (§8.25). (ADR-0006 R7; ADR-0099 §3.)

**10.12 R8 — Two runner guarantees.** **The ring buffer is runner-owned and
survives reload**, so **reload is click-free**. **After a fault the backend drains
what is queued, then outputs silence, never a loop.** Both are observable at the
**full** conformance rung, attaching to existing properties rather than creating
new ones; the rung and property wording are chapter 8's. (ADR-0006 R8; #19 P1,
P2.)

**10.13** R8 is the one place the unmandated audio tier reaches back into the
mandated contract, and it does so through the runner, which is mandated. Core
conformance is headless, so nothing here is imposed on an implementation that never
has a device. (ADR-0006 R8.)

---

## 11. Routed, dropped and authored

**11.1 Routed out of this chapter.** The following are named by this chapter's
sources and decided elsewhere: the frame entry and the delivery of `screen: !Target`
(chapter 5, ADR-0013); the fixed canvas and the fit (chapter 5, ADR-0030,
ADR-0032); asset declaration and resolution (chapter 5, ADR-0015); `#align(n)` as
a mechanism (chapter 3 §8.3); the operators on the blessed math types (chapter 2
§16.1); SIMD non-lowering and the float-evaluation rule (chapter 8, with chapter 2
§2.5); the conformance rungs, the property list and the #24 count (chapter 8);
function-pointer types (chapter 2 §7); and the target-selected module set (chapter
4 §10).

**11.2 Explicitly dropped.** This chapter transcribes no clause of its sources that
is **rationale about a rejected alternative** — the `fill_rect`-plus-image-paint
collapse (ADR-0010), the noun-first call set and the `{center, radius}` ellipse
(ADR-0009), the physical-key and layout-mapped key enums (ADR-0011), the
`render(v!, out:)` voice shape and the five per-parameter setters (ADR-0007), the
global voice cap and its `voice_capacity()` call (ADR-0007), the widened tolerance
and the published-measurement escapes (ADR-0022), the `opaque`/`none` `Blend`
variant (ADR-0034), the runner-adaptive scale (ADR-0038, whose *outcome* is §7.10),
the settings concept (ADR-0026, whose *outcome* is §8.17), the map-owns-the-IR and
map-owns-none forks (ADR-0008), and the comparative and cost-model statements of the
forwarding guarantee (ADR-0012, whose *outcome* is §2.4). Where a rejection produces
a rule a program can violate, that rule **is** transcribed — §4.10.2, §6.5.8,
§7.22, §2.7 and §2.8 are the cases.

**11.3 Authored here.** §12, and nothing else. Every other clause above was
located in a source. §12 authors what chapter 2 §8.5 and ADR-0016 §2 and §9
*assert into existence and never spell* — the two bug-declaring calls, the three
integer vector constructors, and the rule that a type under `$.` is a root name
with a qualified spelling — because §0.7 claims this chapter is the root's whole
contents and, until [#119](https://github.com/ludo-lang/ludo/issues/119), it was
not. The two spellings this chapter's sources leave to others — the loader that
produces an `Image` (§4.9.2) and the frame entry's parameter (§4.2.6) — are
routed, not authored.

**11.3.1** The original text of §11.3 read *Authored here. Nothing.* and the
chapter shipped as the first to close with no authored clause and no marked gap.
That claim was false in the direction the corpus keeps failing in — a rule that
exists with no surface — and it is recorded rather than quietly overwritten,
because *chapter 6 authored nothing* was cited as evidence that the standard
library was the best-specified region of the corpus.

**11.4 Marked gaps.** None. Where a source's clause was found to have been
withdrawn (§4.7.4, §4.11.7, §4.11.8), the withdrawal is transcribed as the rule,
which is what a reader needs.

**11.5** The source-by-source checklist discharging the closing test is
[`coverage/06-stdlib.md`](coverage/06-stdlib.md).

---

## 12. The reserved root, enumerated

**12.1** This section discharges §0.7. The reserved root holds names of **five
kinds**, and this section is the list:

1. the **five facade modules** — `$.graphics`, `$.audio`, `$.input`, `$.video`,
   `$.storage` (§4–§8);
2. the **blessed constructors** — §3.5's positional math constructors, including
   §12.3's integer widths, and `Color`'s, which are `$.rgb8`, `$.rgba8` and `$.rgbf`
   (§4.3.7);
3. the **blessed types**, which are root names under §12.4;
4. the **two bug-declaring calls**, `$.assert` and `$.panic` (§12.2);
5. the **output call**, `$.print` (§12.6).

Nothing else is in the root. A future addition is a #24 delta against chapter 8
§9.3 and obeys §1.1's naming rules like every name above.
([#119](https://github.com/ludo-lang/ludo/issues/119); ch1 §13.11.)

### 12.2 `$.assert` and `$.panic`

**12.2.1** Chapter 2 §8.5 places both in the standard-library root and makes
them **always on**. Their spellings are:

```
$.assert(condition: bool, message: []u8)
$.panic(message: []u8)
```

A literal is a `message` as it stands, because a `string` widens there (ch2 §17.2).
(ch2 §8.5; [#119](https://github.com/ludo-lang/ludo/issues/119);
[ADR-0087](../adr/0087-a-bug-is-declared-with-any-bytes-as-its-message.md) §1.)

**12.2.2** A `$.assert` whose `condition` is `false` **is a bug** — a member of
chapter 2 §8.3's closed class — and raises the fault kind **assert** (ch5 §6.5.1
member 2). A `$.assert` whose condition is `true` evaluates to nothing and the
program continues. There is no value to inspect and no result to discard.

**12.2.3 An implementation MUST NOT make either call conditional on a build
mode.** There is no `debug_assert`, no compile-time switch that removes an
assertion, and no flag that turns a fault into a return. (ch2 §8.5, *always on*;
#8's rule for checked overflow, applied to the calls that share its class.)

**12.2.4 `message` is a required parameter and not an optional one.** Two
clauses force it: §1.1.6 admits no optional argument that changes meaning, and
chapter 5 §6.5.1 requires a fault report to carry **both** the asserted
expression's source text **and** its message, which a message-less call cannot
supply. A program with nothing to say writes the empty string, visibly, at the
call site.

**12.2.5** The **source text of `condition`** is captured by the implementation
at the call site and reaches the fault report (ch5 §6.5.1). This is the only
call in the language whose argument's source text is a normative observable, and
it is why `$.assert` is a root name rather than a library function a user could
write: a user function cannot see its argument's text.

**12.2.6 `$.panic` diverges: it never returns.** It raises the fault kind
**explicit panic** (ch5 §6.5.1 member 5). It is **the** call that panics for the
purposes of chapter 1 §6.14, and it is the only one: there is no `never` type,
no `noreturn` marker, and **no user function can be declared diverging**.
Divergence is a property of this one name, checked by name. A program that needs
a diverging call of its own calls `$.panic` in tail position.
([#119](https://github.com/ludo-lang/ludo/issues/119); ch1 §6.14.)

**12.2.7 Neither call is in a module**, and this is not an exception to §1.1.1.
§1.1.1 governs **facade areas**, and the bug line is not one — it is chapter 2's
language rule, reached from every area and belonging to none. §1.4's statement
that root names are constructors for blessed types is **widened here**
accordingly: the root also carries the two calls chapter 2 §8.5 put there.

**12.2.8** No variant of either name ships: no `$.assert_equal`, no
`$.assert_near`, no `$.panic_with`. §1.1.6 makes a variant a second name and
§2.8 forbids a second spelling for an entity the root already names; a
comparison an author wants to see is written into `message`, with `format`:

```ludo
room: ![80]u8 = { [_] = 0 }
$.assert(got == wanted, format(room!, "expected {}, got {}", wanted, got))
```

**12.2.9 The bytes of `message` are copied into the fault report when the fault is
raised**, so the report is right after their buffer is gone or written over. The
report's text is what `format` writes for a `{}` that holds `message`, into a buffer
of **512 bytes**: a longer one is cut at a whole character, and each invalid sequence
becomes U+FFFD (ch2 §17.5, §17.5.1). A zero byte ends the text, so what follows one is
not in it. The copy allocates nothing and cannot fail.
([ADR-0087](../adr/0087-a-bug-is-declared-with-any-bytes-as-its-message.md) §2.)

**12.2.10 `message` is an ordinary argument**: it is evaluated before the condition
is looked at, also when that is `true`. **Named cost: an assert that holds still
builds its message**, each time it is reached. Where that is too much, the condition
goes in an `if` around a `$.panic`.
([ADR-0087](../adr/0087-a-bug-is-declared-with-any-bytes-as-its-message.md) §3.)

### 12.3 The integer vector constructors

**12.3.1** The three spellings are `$.ivec2`, `$.ivec3` and `$.ivec4`, with
**`i32` components**, positional like every other blessed constructor (§3.5).
Their types are `IVec2`, `IVec3` and `IVec4` (§12.4). (ADR-0016 §2, which ships
the widths and spells none of them;
[#119](https://github.com/ludo-lang/ludo/issues/119).)

**12.3.2 The component type is `i32` and there is no other integer width**, on
§3.1's rule: the blessed set is concrete, so `IVec2` no more carries an element
parameter than `Vec2` does. A program needing `i16` or `u32` components declares
its own struct.

**12.3.3 The `i` prefix is the one place this chapter admits an abbreviation**,
against §1.1.4, and it is recorded as a conflict rather than resolved silently.
ADR-0016 §8 rests the whole blessed set on **shader knowledge transferring
unmodified** — the operators match GLSL exactly and the set exists so an agent
finds the name it already knows in the oracle's name table (#4). `ivec2` *is*
that name; `integer_vector2` and `vec2i` are not, and either would spend the
transfer to satisfy a rule whose own subject — `frequency`, not `freq` — is
about abbreviations the reader must decode. The reader does not decode this one.
**The precedent is bounded to the blessed math set** and licenses no further
abbreviation under `$.`. (§1.1.4; ADR-0016 §8; #4.)

### 12.4 A type under `$.` is a root name, and its spelling is qualified

**12.4.1** The blessed types are root names: `Vec2`, `Vec3`, `Vec4`, `Mat2`,
`Mat3`, `Mat4`, `IVec2`, `IVec3`, `IVec4`, the three quantity types `Radians`,
`Seconds` and `SampleFrames` (§3.7), and `Color` (#28). **Thirteen names**, and
they are counted as root names by chapter 8 §9.3.1. (ADR-0016 §9, which counts
nine types and three quantities as a #24 delta;
[#119](https://github.com/ludo-lang/ludo/issues/119).)

**12.4.2 A program spells them qualified**, like every other name under the
root: `$.Color`, `$.Vec2`, `$.Radians`. A type owned by a facade module carries
that module's qualifier — `$.graphics.TextMetrics`, `$.audio.Voice` — by
§1.6.

**12.4.3 The bare spellings in this chapter's signature blocks are a
presentation convention of this document, not a second name.** `size: Vec2` at
§4.4.2 and `-> TextMetrics` at §4.4.2 elide the qualifier for legibility inside
a block whose subject is already the module. §2.8 forbids a second spelling for
an entity the root names, and this clause states that no second spelling exists:
there is one name, written qualified, and this document sometimes prints it
short. A conforming implementation MUST NOT accept the bare form in program
text on the strength of these blocks.

**12.4.4 Chapter 4 §9.2's *in scope with no `use`* privileges the root name, not
its members.** `$.` needs no import; its members are still reached through it.
This is stated because §12.4.3's convention makes the opposite reading
available, and a reader who takes it would expect `Vec2` to resolve bare.
(ch4 §9.1–§9.2.)

### 12.5 What §12 costs

**12.5.1 #24: `+18` root names, and no grammar delta.** Two calls, three
constructors and thirteen types, against chapter 8 §9.3.1's previous 13. No
production, token or keyword is added — every spelling above is an ordinary
qualified call or type name in the existing grammar — so chapter 1 §13's budget
and its §13.9.1 register are untouched. (ch1 §13.11; ch8 §9.3.)

**12.5.2 The three lenses.** *Simplicity*: `$.assert` is the first call a
beginner meets after a draw call and it now has a written form; the required
`message` is the one place this section asks more of a beginner than Lua's
`assert` does, and it buys the fault report chapter 5 already promised.
*Robustness*: three normative rules that named a surface the spec did not spell
now have one, which is the phantom-clause shape arriving from the opposite
direction and closed. *Agent-friendliness*: #4 measures naming things that do not
exist as the largest agent failure class, and `ivec2` and `$.assert` are the two
names an agent is most likely to reach for from prior corpora — both now resolve
to what the agent expects.

### 12.6 `$.print`

**12.6.1** The signature is:

```
$.print(text: []u8)
```

It writes the bytes of `text` and then one line end to the **program's output**.
A string literal is an argument like any other `[]u8` (ch2 §17.2). ADR-0013 §7
and ADR-0033 §9 both name the call, and no clause gave it a signature. (Authored by repair, Band 5 —
[#147](https://github.com/ludo-lang/ludo/issues/147).)

**12.6.2 Where the output goes is the runner's**: standard output for a process,
the console for a browser (ch5 §1.7). The program cannot choose it or read it
back, and a write the host loses is not reported to the program, so the call
returns nothing and has no error to handle. (Authored by repair, Band 5 —
[#147](https://github.com/ludo-lang/ludo/issues/147).)

**12.6.3 It prints text and nothing else.** A number is written into a buffer
with `format` (ch2 §17.5) and the view is printed. A `$.print` that took any
value would be a second formatter with its own rules for every type. (Authored by repair, Band 5 —
[#147](https://github.com/ludo-lang/ludo/issues/147).)

**12.6.4** It costs `+1` root name and no grammar delta (ch8 §9.3.1.2). (Authored by repair, Band 5 —
[#147](https://github.com/ludo-lang/ludo/issues/147).)
