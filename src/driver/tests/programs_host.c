/* What reaches the host (ch6): drawing, sound, input, video and storage. */
#include "compiled.h"

#define VOICE(frequency, amplitude, pan)                                                           \
    "waveform = $.audio.Waveform.saw, frequency = " frequency ", amplitude = " amplitude           \
    ", pan = " pan

/* A voice that is a bug, two calls down (ch6 5.7.8). ZERO is there to divide by. */
#define FAULTY(call)                                                                               \
    "fn sound(zero: f32) -> f32\n  " call "\n  zero\nend\n"                                        \
    "fn louder(zero: f32) -> f32\n  sound(zero)\nend\n" FRAME("  _ = louder(0.0)\n")
#define PLAYS(fields) FAULTY("_ = $.audio.play({ " fields " })")
#define SETS(fields)                                                                               \
    FAULTY("$.audio.set($.audio.play({ " VOICE("1.0", "1.0", "0.0") " }), { " fields " })")

/* A part of an image that is a bug, a call down (ch6 4.9.8.1). The stub's images are 64 by 64. */
#define SLICED(position, size, number)                                                             \
    "extern image sheet = \"art/sheet.png\"\n"                                                     \
    "fn cut(x: f32) -> $.graphics.Image\n"                                                         \
    "  sheet.slice_image({ position = " position ", size = " size                                  \
    " })\nend\n" FRAME("  _ = cut(" number ")\n")

#define OWN "persist own: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(8.0, 8.0))\n"

/* Another size that cannot be, a call down (ch6 4.9.15). */
#define RESIZED(size, number)                                                                      \
    OWN "fn sized(image: !$.graphics.Image, x: f32)\n  image!.resize_image(" size                  \
        ")\nend\n" FRAME("  sized(own!, " number ")\n")

/* A target image that cannot be made, a call down (ch6 4.12.2). */
#define PICTURED(size, number)                                                                     \
    "fn made(x: f32) -> $.graphics.Image\n  $.graphics.create_target_image(" size                  \
    ")\nend\npersist small: !$.graphics.Image = made(" number ")\n" FRAME("  _ = small\n")

#define PART_OF_SMALL                                                                              \
    "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n"        \
    "persist part: !$.graphics.Image = small.slice_image({ position = $.vec2(0.0, 0.0),\n"         \
    "  size = $.vec2(4.0, 4.0) })\n"

/* A camera that is a bug, a call down (ch6 4.2.9.4). */
#define LOOKED(fields)                                                                             \
    "fn look(screen: !Target, zero: f32)\n  screen!.set_camera({ " fields                          \
    " })\nend\n" FRAME("  look(screen!, 0.0)\n")

static const compiled_program items[] = {
    {.name = "a camera: each field left out, replaced, kept, and asked both ways",
     .source =
         "type Scene = struct\n  view: $.graphics.CameraDesc = {}\n  shakes: i32 = 0\nend\n"
         "persist scene: !Scene = {}\n"
         "persist view: !$.graphics.CameraDesc = { zoom = 0.5 }\n"
         "fn told(at: $.vec2)\n"
         "  text: ![64]u8 = { [_] = 0 }\n  $.print(format(text!, \"{} {}\", at.x, at.y))\nend\n"
         "fn both(screen: Target, at: $.vec2) -> $.vec2\n"
         "  told(screen.to_world(at))\n  told($.graphics.to_logical(screen, at))\n"
         "  screen.to_world(screen.to_logical(at))\nend\n"
         "fn turned(by: f32) -> $.graphics.CameraDesc\n"
         "  { angle = by as $.Radians, position = $.vec2(by * 8.0, -by) }\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  told(both(screen, $.vec2(0.1, -7.25)))\n"
         "  screen!.set_camera(view)\n  told(both(screen, $.input.pointer_position()))\n"
         "  screen!.set_camera(turned(0.7 + view.zoom))\n  told(both(screen, $.vec2(3.0, 900.5)))\n"
         "  screen!.fill_rect({ position = view.position, size = $.vec2(1.0, 2.0),\n"
         "    paint = $.rgb8(1, 2, 3) })\n"
         "  screen!.set_camera(scene.view)\n  told(both(screen, $.vec2(5.5, 6.5)))\n"
         "  $.graphics.set_camera(screen!, {})\n  told(both(screen, view.position))\n"
         "  screen!.set_camera({ position = $.vec2(1000000.0, 0.001), zoom = 40.0 })\n"
         "  view!.zoom *= 3.0\n  view!.angle = 2.5 as $.Radians\n  view!.position.y = -20.0\n"
         "  scene!.view.zoom += 1.0\n"
         "end\n",
     .frames = 5},
    {.name = "a camera of no zoom",
     .source = LOOKED("zoom = zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera that would mirror",
     .source = LOOKED("zoom = zero - 1.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera whose zoom is a NaN",
     .source = LOOKED("zoom = zero / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera of endless zoom",
     .source = LOOKED("zoom = 1.0 / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera that is nowhere",
     .source = LOOKED("position = $.vec2(0.0, zero / zero)"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera that is endlessly far",
     .source = LOOKED("position = $.vec2(1.0 / zero, 0.0)"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a camera whose angle is a NaN",
     .source = LOOKED("angle = (zero / zero) as $.Radians"),
     .frames = 1,
     .fault = "assert"},
    {.name = "every shape, its blend left out and written",
     .source =
         "fn turned(screen: !Target, n: f32)\n"
         "  screen!.fill_ellipse({ paint = $.rgb8(1, 2, 3), size = $.vec2(n, 4.0),\n"
         "    position = $.vec2(1.0, 2.0), blend = $.graphics.Blend.additive })\n"
         "end\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  turned(screen!, 9.5)\n"
         "  $.graphics.fill_ellipse(screen!, { position = $.vec2(5.0, 6.0),\n"
         "    size = $.vec2(7.0, 8.0), paint = $.rgb8(4, 5, 6) })\n"
         "  screen!.stroke_rect({ position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0),\n"
         "    thickness = 5.0, paint = $.rgb8(6, 7, 8) })\n"
         "  screen!.stroke_rect({ position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0),\n"
         "    thickness = 5.5, paint = $.rgb8(6, 7, 9),\n"
         "    blend = $.graphics.Blend.multiply })\n"
         "  line: $.graphics.LineDesc = { point_a = $.vec2(1.0, 2.0),\n"
         "    point_b = $.vec2(3.0, 4.0), thickness = 2.0, paint = $.rgb8(1, 1, 1) }\n"
         "  screen!.stroke_line(line)\n"
         "  screen!.stroke_line({ point_a = line.point_b, point_b = line.point_a,\n"
         "    thickness = line.thickness, paint = line.paint, blend = line.blend })\n"
         "  screen!.stroke_ellipse({ position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0),\n"
         "    thickness = 5.0, paint = $.rgb8(6, 7, 8) })\n"
         "  flame: $.graphics.TriangleDesc = { point_a = $.vec2(1.0, 2.0),\n"
         "    point_b = $.vec2(3.0, 4.0), point_c = $.vec2(5.0, 6.0),\n"
         "    paint = $.rgb8(1, 1, 1) }\n"
         "  screen!.fill_triangle(flame)\n"
         "  screen!.fill_triangle({ point_c = flame.point_a, point_a = flame.point_c,\n"
         "    point_b = flame.point_b, paint = flame.paint,\n"
         "    blend = $.graphics.Blend.additive })\n"
         "  screen!.stroke_triangle({ point_a = $.vec2(1.0, 2.0), point_b = $.vec2(3.0, 4.0),\n"
         "    point_c = $.vec2(5.0, 6.0), thickness = 7.0, paint = $.rgb8(8, 9, 10) })\n"
         "end\n",
     .frames = 2},
    {.name = "images are values: returned, kept, chosen and drawn",
     .source =
         "extern image rock = \"art/rock.png\"\nextern image ship = \"art/ship.png\"\n"
         "type Look = struct\n  image: $.graphics.Image\n  size: f32 = 8.0\nend\n"
         "fn look_of(second: bool) -> $.graphics.Image\n"
         "  return ship if second\n  rock\nend\n"
         "fn may_look(n: i32) -> ?$.graphics.Image\n"
         "  return none if n == 0\n  look_of(n == 1)\nend\n"
         "persist worn: !$.graphics.Image = look_of(true)\n"
         "at_first := rock\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  looks: [3]Look = { { image = rock }, { image = $.graphics.debug_image, size = 2.0 },\n"
         "    { image = may_look(0) or worn } }\n"
         "  for l in looks do\n"
         "    screen!.fill_sprite({ image = l.image, position = $.vec2(1.0, 2.0),\n"
         "      size = $.vec2(l.size, 9.0) })\n"
         "  end\n"
         "  screen!.fill_sprite({ image = at_first, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0), anchor = $.vec2(0.1, 0.2),\n"
         "    rotation_anchor = $.vec2(0.3, 0.4), angle = 1.5 as $.Radians,\n"
         "    flip_horizontal = true, paint = $.rgb8(9, 8, 7),\n"
         "    blend = $.graphics.Blend.additive })\n"
         "  screen!.stroke_sprite({ image = at_first, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0), thickness = 5.0 })\n"
         "  edge: $.graphics.SpriteStrokeDesc = { image = ship, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0), anchor = $.vec2(0.1, 0.2), thickness = 6.0,\n"
         "    rotation_anchor = $.vec2(0.3, 0.4), angle = 1.5 as $.Radians,\n"
         "    flip_vertical = true, paint = $.rgb8(9, 8, 7) }\n"
         "  $.graphics.stroke_sprite(screen!, edge)\n"
         "  desc: !$.graphics.SpriteDesc = { image = ship, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0), flip_vertical = true }\n"
         "  desc!.image = rock\n"
         "  screen!.fill_sprite(desc)\n"
         "  desc!.anchor.y = 0.75\n"
         "  desc!.paint = $.rgb8(1, 2, 3)\n"
         "  screen!.fill_sprite(desc)\n"
         "  worn! = may_look(1) or rock\n"
         "end\n",
     .frames = 2},
    {.name = "parts of images: kept, chosen, of parts, and drawn every way",
     .source =
         "extern image sheet = \"art/sheet.png\"\n"
         "type Look = struct\n  image: $.graphics.Image\n  size: f32 = 8.0\nend\n"
         "fn part(of: $.graphics.Image, x: f32, y: f32, w: f32, h: f32) -> $.graphics.Image\n"
         "  of.slice_image({ size = $.vec2(w, h), position = $.vec2(x, y) })\nend\n"
         "persist turn: !i32 = 0\n"
         "persist worn: !$.graphics.Image = part(sheet, 32.0, 0.0, 32.0, 64.0)\n"
         "row := part(sheet, 0.0, 32.0, 64.0, 32.0)\n"
         "looks: [2]Look = { { image = part(row, 32.0, 0.0, 32.0, 32.0) },\n"
         "  { image = row, size = 4.0 } }\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  for l in looks do\n"
         "    screen!.fill_sprite({ image = l.image, position = $.vec2(1.0, 2.0),\n"
         "      size = $.vec2(l.size, 9.0) })\n"
         "  end\n"
         "  box: $.graphics.Rect = { position = $.vec2(turn as f32, 1.0), size = $.vec2(3.0, 0.0) "
         "}\n"
         "  screen!.fill_sprite({ image = $.graphics.slice_image(worn, box),\n"
         "    position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0), angle = 1.5 as $.Radians,\n"
         "    flip_horizontal = true, paint = $.rgb8(9, 8, 7) })\n"
         "  worn! = part($.graphics.debug_image, 0.0, 0.0, 16.0, 16.0) if turn == 2\n"
         "  turn! += 1\n"
         "end\n",
     .frames = 5},
    {.name = "the sizes of images: whole, parts, empty, drawn into, at top level and in a frame",
     .source =
         "extern image sheet = \"art/sheet.png\"\n"
         "type Look = struct\n  image: $.graphics.Image\n  size: $.vec2\nend\n"
         "fn told(size: $.vec2)\n"
         "  text: ![64]u8 = { [_] = 0 }\n  $.print(format(text!, \"{} {}\", size.x, size.y))\nend\n"
         "fn look(of: $.graphics.Image, w: f32, h: f32) -> Look\n"
         "  part := of.slice_image({ position = $.vec2(1.0, 2.0), size = $.vec2(w, h) })\n"
         "  { image = part, size = part.image_size() }\nend\n"
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))\n"
         "persist kept: !Look = look(sheet, 32.0, 48.0)\n"
         "whole := $.graphics.image_size(sheet)\ntold(whole)\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  told(kept.size + $.graphics.image_size($.graphics.debug_image))\n"
         "  told(look(kept.image, 7.0, 0.0).size)\n"
         "  told(small.image_size() * 0.5)\n  told(look(small, 300.0, 9.0).size)\n"
         "  kept! = look(kept.image, kept.image.image_size().x - 1.0, 40.0)\n"
         "end\n",
     .frames = 1},
    {.name = "the pixels of images: whole, parts, empty, at top level and in a frame",
     .source =
         "extern image sheet = \"art/sheet.png\"\n"
         "fn part(of: $.graphics.Image, x: f32, y: f32, w: f32, h: f32) -> $.graphics.Image\n"
         "  of.slice_image({ position = $.vec2(x, y), size = $.vec2(w, h) })\nend\n"
         "fn told(name: string, of: []u32)\n"
         "  text: ![64]u8 = { [_] = 0 }\n  sum: !u64 = 0\n"
         "  for p in of do\n    sum! += p as u64\n  end\n"
         "  $.print(format(text!, \"{} {} {}\", name, of.len, sum))\nend\n"
         "persist kept: !$.graphics.Image = part(sheet, 60.0, 32.0, 4.0, 2.0)\n"
         "first := sheet.read_pixels()\n"
         "told(\"top level\", first)\n"
         "told(\"a constant\", $.graphics.read_pixels($.graphics.debug_image)[63..<65])\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  told(\"still\", first)\n"
         "  told(\"a part\", kept.read_pixels())\n"
         "  told(\"of a part\", part(kept, 3.0, 1.0, 1.0, 1.0).read_pixels())\n"
         "  told(\"nothing\", $.graphics.read_pixels(part(sheet, 0.0, 0.0, 0.0, 64.0)))\n"
         "  if kept.image_version() == $.graphics.image_version($.graphics.debug_image) then\n"
         "    $.print(\"one version\")\n  end\n"
         "end\n",
     .frames = 2,
     .says = "of a part 1 "},
    {.name = "the pixels of what is drawn into",
     .source = "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, "
               "8.0))\n" FRAME("  _ = small.read_pixels()\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`read_pixels` reads no target image"},
    {.name = "pixel images: written, drawn, read, of another size, and by two names",
     .source = OWN
     "persist other: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(3.0, 1.0))\n"
     "persist part: !$.graphics.Image = own.slice_image({ position = $.vec2(6.0, 7.0),\n"
     "  size = $.vec2(2.0, 1.0) })\n"
     "persist turn: !u32 = 0\n"
     "fn told(name: string, of: []u32)\n"
     "  text: ![64]u8 = { [_] = 0 }\n  sum: !u64 = 0\n"
     "  for p in of do\n    sum! += p as u64\n  end\n"
     "  $.print(format(text!, \"{} {} {}\", name, of.len, sum))\nend\n"
     "fn paint(image: !$.graphics.Image, colour: u32)\n"
     "  for p in image!.get_pixels() do\n    p! += colour\n  end\nend\n"
     "fn show(screen: !Target, image: $.graphics.Image)\n"
     "  screen!.fill_sprite({ image = image, position = $.vec2(0.0, 0.0),\n"
     "    size = $.vec2(8.0, 8.0) })\n"
     "  screen!.stroke_sprite({ image = image, thickness = 1.0,\n"
     "    paint = $.rgb8(1, 2, 3), position = $.vec2(0.0, 0.0), size = $.vec2(8.0, 8.0) })\nend\n"
     "told(\"empty\", own.read_pixels())\n"
     "paint(own!, 0xff000001)\n"
     "at_first := other!.get_pixels()\n"
     "told(\"at first\", own.read_pixels())\n"
     "frame(screen: !Target, scratch: !Scratch)\n"
     "  turn! += 1\n"
     "  show(screen!, part)\n"
     "  if turn != 2 then\n"
     "    pixels: ![]u32 = own!.get_pixels()\n    pixels![pixels.len - 1] = turn\n"
     "    told(\"part\", part.read_pixels())\n    show(screen!, own)\n"
     "    pixels![0] = 7\n    told(\"since\", own.read_pixels())\n    show(screen!, own)\n"
     "  end\n"
     "  alias: !$.graphics.Image = other\n  paint(alias!, turn)\n  told(\"alias\", at_first)\n"
     "  show(screen!, alias)\n  paint(alias!, 1)\n  told(\"again\", other.read_pixels())\n"
     "  if turn == 3 then\n"
     "    own!.resize_image($.vec2(7.0, 9.0))\n    told(\"larger\", own.read_pixels())\n"
     "    told(\"cut\", part.read_pixels())\n    paint(own!, 5)\n    show(screen!, part)\n"
     "    told(\"five\", own.read_pixels())\n    told(\"cut\", part.read_pixels())\n"
     "    alias!.resize_image($.vec2(1.0, 1.0))\n    paint(alias!, 9)\n"
     "    told(\"what it was\", at_first)\n    told(\"is\", other.read_pixels())\n"
     "  end\n"
     "  at := own.image_size()\n  told(\"wide\", own.read_pixels()[0..<at.x as usize])\n"
     "end\n",
     .frames = 5,
     .says = "wide 7 "},
    {.name = "pixels written before, between and after two drawings of their image",
     .source =
         OWN "at_first := own!.get_pixels()\npersist turn: !i32 = 0\n"
             "fn show(screen: !Target, image: $.graphics.Image)\n"
             "  screen!.fill_sprite({ image = image, position = $.vec2(0.0, 0.0),\n"
             "    size = $.vec2(8.0, 8.0) })\nend\n" FRAME(
                 "  turn! += 1\n  alias: !$.graphics.Image = own\n"
                 "  if turn % 2 == 0 then\n    show(screen!, own)\n  end\n"
                 "  pixels: ![]u32 = alias!.get_pixels()\n  pixels![0] += 1\n  show(screen!, own)\n"
                 "  pixels![0] += 10\n  show(screen!, own)\n"
                 "  text: ![32]u8 = { [_] = 0 }\n  $.print(format(text!, \"{}\", at_first[0]))\n"),
     .frames = 4,
     .says = "44"},
    /* The stub's pictures: `P`, the width, the height, and what each pixel is. */
    {.name = "pictures decoded into a pixel image: of other sizes, drawn, held, and refused",
     .source =
         OWN "persist turn: !u8 = 0\n"
             "fn told(name: string, of: []u32)\n"
             "  text: ![64]u8 = { [_] = 0 }\n  sum: !u64 = 0\n"
             "  for p in of do\n    sum! += p as u64\n  end\n"
             "  $.print(format(text!, \"{} {} {}\", name, of.len, sum))\nend\n"
             "fn decoded(image: !$.graphics.Image, bytes: []u8)\n"
             "  image!.decode_image(bytes) rescue err then\n    match err do\n"
             "      malformed then\n        $.print(\"malformed\")\n      end\n"
             "      oversize then\n        $.print(\"oversize\")\n      end\n"
             "      OutOfMemory then\n        $.print(\"no memory\")\n      end\n"
             "    end\n    return\n  end\nend\n"
             "fn show(screen: !Target, image: $.graphics.Image)\n"
             "  screen!.fill_sprite({ image = image, position = $.vec2(0.0, 0.0),\n"
             "    size = $.vec2(8.0, 8.0) })\nend\n"
             "top: !$.graphics.Image = own\nat_first := top!.get_pixels()\n"
             "decoded(own!, { 80, 2, 3, 7 })\ntold(\"top\", own.read_pixels())\n"
             "told(\"what it was\", at_first)\n"
             "frame(screen: !Target, scratch: !Scratch)\n"
             "  turn! += 1\n  alias: !$.graphics.Image = own\n"
             "  pixels: ![]u32 = own!.get_pixels()\n  pixels![0] = 100\n"
             "  show(screen!, own) if turn == 2\n"
             "  decoded(own!, \"\")\n  decoded(own!, \"no picture\")\n  decoded(own!, \"L\")\n"
             "  told(\"as it was\", own.read_pixels())\n"
             "  decoded(alias!, { 80, turn, 4, turn })\n  told(\"other\", own.read_pixels())\n"
             "  again: ![]u32 = own!.get_pixels()\n  again![0] += 1\n  show(screen!, own)\n"
             "  told(\"written\", alias.read_pixels())\nend\n",
     .frames = 3,
     .says = "written 12 37"},
    {.name = "what a frame that faults wrote",
     .source = OWN "none_of: []u32 = own.read_pixels()[0..<0]\n" FRAME(
         "  pixels: ![]u32 = own!.get_pixels()\n  pixels![3] = 1\n  _ = none_of[pixels.len]\n"),
     .frames = 1,
     .fault = "out-of-bounds"},
    {.name = "a pixel image made in a frame",
     .source = FRAME("  _ = $.graphics.create_pixel_image($.vec2(8.0, 8.0))\n"),
     .frames = 1,
     .fault = "assert",
     .says = "a pixel image is made before the first frame"},
    {.name = "a pixel image of half a pixel more",
     .source = "fn made(x: f32) -> $.graphics.Image\n"
               "  $.graphics.create_pixel_image($.vec2(x, 8.0))\nend\n"
               "persist own: !$.graphics.Image = made(8.5)\n" FRAME("  _ = own\n"),
     .frames = 1,
     .fault = "assert",
     .says =
         "a pixel image of 8.5 by 8: each side must be a whole number of pixels, from 1 to 4096"},
    {.name = "another size for a pixel image that is none",
     .source = RESIZED("$.vec2(x, 8.0)", "0.0"),
     .frames = 1,
     .fault = "assert",
     .says = "a pixel image of 0 by 8: each side"},
    {.name = "another size that no device holds",
     .source = RESIZED("$.vec2(8.0, x)", "5000.0"),
     .frames = 1,
     .fault = "assert",
     .says = "a pixel image of 8 by 5000: each side"},
    {.name = "writing the pixels of a declared image",
     .source =
         "extern image sheet = \"art/sheet.png\"\n"
         "persist worn: !$.graphics.Image = sheet\n" FRAME("  _ = $.graphics.get_pixels(worn!)\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`get_pixels` takes only an image that `create_pixel_image` made"},
    {.name = "writing the pixels of a part",
     .source = OWN "persist part: !$.graphics.Image = own.slice_image({\n"
                   "  position = $.vec2(0.0, 0.0), size = $.vec2(4.0, 4.0) })\n" FRAME(
                       "  _ = part!.get_pixels()\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`get_pixels` takes only an image that `create_pixel_image` made"},
    {.name = "writing the pixels of a target image",
     .source = PART_OF_SMALL FRAME("  _ = small!.get_pixels()\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`get_pixels` takes only an image that `create_pixel_image` made"},
    {.name = "a picture decoded into a declared image",
     .source = "extern image sheet = \"art/sheet.png\"\n"
               "persist worn: !$.graphics.Image = sheet\n" FRAME(
                   "  _ = worn!.decode_image(\"no picture\")\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`decode_image` takes only an image that `create_pixel_image` made"},
    {.name = "a picture decoded into a part",
     .source = OWN "persist part: !$.graphics.Image = own.slice_image({\n"
                   "  position = $.vec2(0.0, 0.0), size = $.vec2(4.0, 4.0) })\n" FRAME(
                       "  _ = part!.decode_image({ 80, 1, 1, 1 })\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`decode_image` takes only an image that `create_pixel_image` made"},
    {.name = "another size for a part",
     .source = OWN "persist part: !$.graphics.Image = own.slice_image({\n"
                   "  position = $.vec2(0.0, 0.0), size = $.vec2(4.0, 4.0) })\n" FRAME(
                       "  part!.resize_image($.vec2(4.0, 4.0))\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`resize_image` takes only an image that `create_pixel_image` made"},
    {.name = "another size for a target image",
     .source = PART_OF_SMALL FRAME("  small!.resize_image($.vec2(4.0, 4.0))\n"),
     .frames = 1,
     .fault = "assert",
     .says = "`resize_image` takes only an image that `create_pixel_image` made"},
    {.name = "a part that leaves its image",
     .source = SLICED("$.vec2(x, 0.0)", "$.vec2(1.0, 1.0)", "64.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part that begins before its image",
     .source = SLICED("$.vec2(0.0, x)", "$.vec2(1.0, 1.0)", "-1.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part that is too tall",
     .source = SLICED("$.vec2(0.0, 63.0)", "$.vec2(1.0, x)", "2.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part of less than nothing",
     .source = SLICED("$.vec2(8.0, 8.0)", "$.vec2(x, 1.0)", "-8.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part that begins inside a pixel",
     .source = SLICED("$.vec2(x, 0.0)", "$.vec2(1.0, 1.0)", "0.5"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part that is nowhere",
     .source = SLICED("$.vec2(x / x, 0.0)", "$.vec2(1.0, 1.0)", "0.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a part that leaves the part it is of",
     .source = "extern image sheet = \"art/sheet.png\"\n"
               "row := $.graphics.slice_image(sheet, { position = $.vec2(0.0, 32.0),\n"
               "  size = $.vec2(64.0, 8.0) })\n"
               "below := row.slice_image({ position = $.vec2(0.0, 8.0), size = $.vec2(8.0, 8.0) "
               "})\n" FRAME("  _ = below\n"),
     .frames = 1,
     .fault = "assert"},
    {.name = "target images: made, kept, drawn into twice a frame, and each with its camera",
     .source =
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))\n"
         "persist sides: !$.vec2 = $.vec2(64.0, 1.0)\n"
         "persist other: !$.graphics.Image = $.graphics.create_target_image(sides)\n"
         "persist view: !$.graphics.CameraDesc = { zoom = 2.0 }\n"
         "persist turn: !i32 = 0\n"
         "fn told(at: $.vec2)\n"
         "  text: ![64]u8 = { [_] = 0 }\n  $.print(format(text!, \"{} {}\", at.x, at.y))\nend\n"
         "fn page(image: !$.graphics.Image) -> Target\n  $.graphics.draw_into(image!)\nend\n"
         "fn dot(on: !Target, x: f32)\n"
         "  on!.fill_rect({ position = $.vec2(x, 1.0), size = $.vec2(1.0, 1.0),\n"
         "    paint = $.rgb8(1, 2, 3) })\n"
         "  told(on.to_world($.vec2(x, 9.0)))\n  told(on.to_logical($.vec2(x, 9.0)))\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  first: !Target = page(small!)\n  dot(first!, 1.0)\n"
         "  first!.set_camera({ zoom = 2.0 })\n  dot(first!, 2.0)\n"
         "  second: !Target = page(other!)\n  dot(second!, 3.0)\n"
         "  second!.set_camera(view)\n  dot(second!, 4.0)\n"
         "  second!.set_camera(({}))\n  dot(second!, 5.0)\n"
         "  second!.fill_sprite({ image = small, position = $.vec2(0.0, 0.0),\n"
         "    size = $.vec2(8.0, 8.0) })\n"
         "  screen!.set_camera({ angle = 1.0 as $.Radians })\n  dot(screen!, 6.0)\n"
         "  if turn % 2 == 0 then\n"
         "    again: !Target = page(small!)\n    dot(again!, 7.0)\n  end\n"
         "  corner := other.slice_image({ position = $.vec2(60.0, 0.0), size = $.vec2(4.0, 1.0) "
         "})\n"
         "  screen!.fill_sprite({ image = corner, position = $.vec2(0.0, 0.0),\n"
         "    size = $.vec2(8.0, 8.0) })\n"
         "  turn! += 1\n"
         "end\n",
     .frames = 4},
    {.name = "a target image made in a frame",
     .source = FRAME("  _ = $.graphics.create_target_image($.vec2(8.0, 8.0))\n"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image is made before the first frame"},
    {.name = "a target image of no height",
     .source = PICTURED("$.vec2(8.0, x)", "0.0"),
     .frames = 1,
     .fault = "assert",
     .says =
         "a target image of 8 by 0: each side must be a whole number of pixels, from 1 to 4096"},
    {.name = "a target image of half a pixel more",
     .source = PICTURED("$.vec2(x, 8.0)", "8.5"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image of 8.5 by 8: each side"},
    {.name = "a target image that no device holds",
     .source = PICTURED("$.vec2(x, 8.0)", "1000000.0"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image of 1000000 by 8: each side"},
    {.name = "a target image of less than nothing",
     .source = PICTURED("$.vec2(x, 8.0)", "-1.0"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image of -1 by 8: each side"},
    {.name = "a target image without a size",
     .source = PICTURED("$.vec2(8.0, x / x)", "0.0"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image of 8 by nan: each side"},
    {.name = "drawing into an image that is not one",
     .source =
         "extern image sheet = \"art/sheet.png\"\n"
         "persist worn: !$.graphics.Image = sheet\n" FRAME("  _ = $.graphics.draw_into(worn!)\n"),
     .frames = 1,
     .fault = "assert",
     .says = "only an image that `create_target_image` made can be drawn into"},
    {.name = "drawing into a part of a target image",
     .source = PART_OF_SMALL FRAME("  _ = $.graphics.draw_into(part!)\n"),
     .frames = 1,
     .fault = "assert",
     .says = "only an image that `create_target_image` made can be drawn into"},
    {.name = "a target image drawn into itself",
     .source = PART_OF_SMALL FRAME("  page: !Target = $.graphics.draw_into(small!)\n"
                                   "  page!.fill_sprite({ image = small,\n"
                                   "    position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0) })\n"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image, or a slice of it, is drawn into itself"},
    {.name = "a part of a target image outlined into it",
     .source = PART_OF_SMALL FRAME("  page: !Target = $.graphics.draw_into(small!)\n"
                                   "  page!.stroke_sprite({ image = part, thickness = 1.0,\n"
                                   "    paint = $.rgb8(1, 2, 3), position = $.vec2(0.0, 0.0),\n"
                                   "    size = $.vec2(1.0, 1.0) })\n"),
     .frames = 1,
     .fault = "assert",
     .says = "a target image, or a slice of it, is drawn into itself"},
    {.name = "text from everywhere it may come from, drawn and measured",
     .source =
         "persist name: !TextBuf[8] = {}\n"
         "persist bytes: !List[u8] = List.from(heap, { 104, 105 })\n"
         "fn told(screen: !Target, text: []u8) -> f32\n"
         "  desc: $.graphics.TextDesc = { text = text, font = $.graphics.default_font,\n"
         "    font_size = 16.5, position = $.vec2(1.0, 2.0), anchor = $.vec2(0.5, 0.25),\n"
         "    paint = $.rgb8(1, 2, 3) }\n"
         "  screen!.fill_text(desc)\n"
         "  metrics := $.graphics.measure_text(desc)\n"
         "  screen!.fill_rect({ position = metrics.bounds.position, size = metrics.bounds.size,\n"
         "    paint = $.rgb8(1, 2, 3) })\n"
         "  metrics.advance\n"
         "end\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  few: [3]u8 = { 97, 0, 255 }\n"
         "  out: ![16]u8 = { [_] = 0 }\n"
         "  name!.append(\"ab\")\n"
         "  wide := told(screen!, \"straight\") + told(screen!, few) + told(screen!, bytes)\n"
         "    + told(screen!, format(out!, \"{} x\", bytes.len)) + told(screen!, \"\")\n"
         "  screen!.fill_text({ text = \"last\", font = $.graphics.default_font, font_size = "
         "wide,\n"
         "    position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0), paint = $.rgb8(0, 0, 0),\n"
         "    blend = $.graphics.Blend.additive })\n"
         "end\n",
     .frames = 2},
    {.name = "ten characters at 12 are measured", /* ch6 4.8.6.1, and every host agrees */
     .source =
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  metrics := $.graphics.measure_text({ text = \"0123456789\",\n"
         "    font = $.graphics.default_font, font_size = 12.0, position = $.vec2(7.0, 9.0),\n"
         "    anchor = $.vec2(0.0, 0.0), paint = $.rgb8(0, 0, 0) })\n"
         "  $.assert(metrics.advance == 60.0, \"the advance\")\n"
         "  box := metrics.bounds\n"
         "  $.assert(box.position.x == 7.0 and box.position.y == 9.0, \"the place\")\n"
         "  $.assert(box.size.x == 60.0 and box.size.y == 12.0, \"the size\")\n"
         "end\n",
     .frames = 1},
    {.name = "voices are played, changed, kept and stopped",
     .source = "persist tone: !?$.audio.Voice = none\npersist turn: !i32 = 0\n"
               "persist kept: !$.audio.VoicePatch = { pan = 0.5 }\n"
               "fn note(waveform: $.audio.Waveform, frequency: f32) -> $.audio.Voice\n"
               "  $.audio.play({ frequency = frequency, waveform = waveform, pan = -0.5,\n"
               "    amplitude = 0.25, attack = 0.1, decay = 0.2, sustain = 0.3, release = 0.4,\n"
               "    pitch_offset = -50.0, pitch_time = 0.5, looping = true })\n"
               "end\n"
               "fn hush(tone: !?$.audio.Voice)\n"
               "  if voice := tone then\n    $.audio.stop(voice)\n  end\n  tone! = none\n"
               "end\n"
               "frame(screen: !Target, scratch: !Scratch)\n"
               "  hush(tone!)\n"
               "  first := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 440.0,\n"
               "    amplitude = 0.4, pan = 0.0 })\n"
               "  desc: !$.audio.VoiceDesc = { waveform = $.audio.Waveform.saw, frequency = 1.0,\n"
               "    amplitude = 2.0, pan = 0.0, decay = 0.125 }\n"
               "  desc!.waveform = $.audio.Waveform.noise\n"
               "  desc!.sustain = desc.sustain * 0.5\n"
               "  $.audio.stop($.audio.play(desc))\n"
               "  second := note($.audio.Waveform.triangle, 220.5)\n"
               "  $.audio.set(first, { frequency = 660.0 })\n"
               "  $.audio.set(second, { pan = 1.0, amplitude = 0.0 })\n"
               "  $.audio.set(second, {})\n"
               "  $.audio.set(first, kept)\n"
               "  maybe: ?f32 = none\n"
               "  kept! = { frequency = 5.0, pan = maybe }\n"
               "  maybe = 0.75 if turn == 1\n"
               "  $.audio.set(first, { amplitude = maybe, pan = none })\n"
               "  tone! = second if turn % 2 == 0\n"
               "  turn! += 1\n"
               "end\n",
     .frames = 4},
    {.name = "a filter is left out, given, read, changed and kept, and all is stopped",
     .source = "persist kept: !$.audio.VoiceDesc = { " VOICE(
         "1.0", "0.5",
         "0.0") " }\n"
                "persist change: !$.audio.VoicePatch = { filter = $.audio.FilterType.highpass }\n"
                "fn named(filter: ?$.audio.FilterType) -> string\n"
                "  match filter do\n    none then\n      return \"none\"\n    end\n"
                "    some(it) then\n      return \"low\" if it == $.audio.FilterType.lowpass\n"
                "      return \"other\"\n    end\n  end\nend\n"
                "frame(screen: !Target, scratch: !Scratch)\n"
                "  text: ![64]u8 = { [_] = 0 }\n"
                "  $.print(named(kept.filter))\n"
                "  $.print(format(text!, \"{} {}\", kept.cutoff, kept.resonance))\n"
                "  first := $.audio.play(kept)\n"
                "  second := $.audio.play({ " VOICE(
                    "2.0", "0.5",
                    "0.0") ",\n"
                           "    filter = $.audio.FilterType.bandpass, resonance = 3.0 })\n"
                           "  $.audio.set(first, change)\n"
                           "  $.audio.set(second, { cutoff = 80.0, filter = none })\n"
                           "  $.audio.set(second, { resonance = 0.5, filter = kept.filter })\n"
                           "  kept!.filter = $.audio.FilterType.lowpass\n"
                           "  kept!.cutoff *= 1.5\n"
                           "  change! = { cutoff = kept.cutoff, resonance = 1.0 }\n"
                           "  $.audio.stop_all()\n"
                           "end\n",
     .frames = 3},
    {.name = "a voice waits, is held, and is asked for",
     .source = "persist kept: !$.audio.VoiceDesc = { " VOICE(
         "1.0", "0.5", "0.0") ", delay = 0.25 }\n"
                              "persist turn: !i32 = 0\n"
                              "fn said(voice: ?$.audio.Voice) -> string\n"
                              "  return \"over\" unless it := voice\n"
                              "  $.audio.stop(it)\n  \"live\"\nend\n"
                              "frame(screen: !Target, scratch: !Scratch)\n"
                              "  long: ?f32 = none\n"
                              "  long = 0.75 if turn == 1\n"
                              "  first := $.audio.play({ " VOICE(
                                  "2.0", "0.5",
                                  "0.0") ", hold = long, delay = kept.delay * 2.0 })\n"
                                         "  second := $.audio.play(kept)\n"
                                         "  $.print(said($.audio.get(first)))\n"
                                         "  $.print(said(second.get()))\n"
                                         "  kept!.hold = 0.0 if turn == 0\n"
                                         "  kept!.hold = long if turn == 1\n"
                                         "  turn! += 1\n"
                                         "end\n",
     .frames = 3},
    {.name = "a delay below 0",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", delay = zero - 1.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a hold below 0",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", hold = zero - 1.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a hold that is no number",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", hold = zero / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a cutoff at half the sample rate",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", cutoff = 24000.0 + zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a cutoff that is no number",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", cutoff = zero / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a change to a cutoff of 0",
     .source = SETS("cutoff = zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a change to a cutoff past half the sample rate",
     .source = SETS("cutoff = 30000.0 + zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a resonance of 0",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", resonance = zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a change to a resonance without end",
     .source = SETS("resonance = 1.0 / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "the cursor in seconds",
     .source = PUT_AT "frame(screen: !Target, scratch: !Scratch)\n"
                      "  at := $.audio.cursor()\n"
                      "  rate := $.audio.sample_rate()\n"
                      "  text: ![64]u8 = { [_] = 0 }\n"
                      "  $.print(format(text!, \"{} at {}\", at as u64, rate))\n"
                      "  $.print(format(text!, \"{}\", $.audio.seconds(at, rate) as f64))\n"
                      "  $.print(format(text!, \"{}\", $.audio.seconds(at, -7) as f64))\n"
                      "  whole: u64 = 18446744073709551615\n"
                      "  late := whole as $.SampleFrames\n"
                      "  $.print(format(text!, \"{}\", $.audio.seconds(late, 3) as f64))\n"
                      "end\n",
     .frames = 3},
    {.name = "a frequency below 0",
     .source = PLAYS(VOICE("zero - 1.0", "1.0", "0.0")),
     .frames = 1,
     .fault = "assert"},
    {.name = "a frequency without end",
     .source = PLAYS(VOICE("1.0 / zero", "1.0", "0.0")),
     .frames = 1,
     .fault = "assert"},
    {.name = "an amplitude that is no number",
     .source = PLAYS(VOICE("1.0", "zero / zero", "0.0")),
     .frames = 1,
     .fault = "assert"},
    {.name = "a pan that is no number",
     .source = PLAYS(VOICE("1.0", "1.0", "zero / zero")),
     .frames = 1,
     .fault = "assert"},
    {.name = "a decay below 0",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", decay = zero - 0.5"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a pitch offset without end",
     .source = PLAYS(VOICE("1.0", "1.0", "0.0") ", pitch_offset = 1.0 / zero"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a change to an amplitude below 0",
     .source = SETS("frequency = 5.0, amplitude = zero - 1.0"),
     .frames = 1,
     .fault = "assert"},
    {.name = "a voice that is a bug at top level",
     .source = "zero: f32 = 0.0\n_ = $.audio.play({ " VOICE("zero - 1.0", "1.0", "0.0") " })\n",
     .fault = "assert"},
    {.name = "the render scale is asked for, and read as it was applied",
     .source = PUT_AT "frame(screen: !Target, scratch: !Scratch)\n"
                      "  before := $.video.render_scale()\n"
                      "  $.video.set_render_scale(before * 0.7) if before > 0.3\n"
                      "  put_at(screen!, before, $.video.render_scale())\n"
                      "end\n",
     .frames = 5},
    {.name = "slots are written with bytes of every kind, and read back",
     .source =
         "extern storage first\nextern storage second\n"
         "persist name: !TextBuf[8] = {}\n"
         "persist count: !u8 = stored(0)\n"
         "at_first := $.storage.read(second)\n"
         "fn stored(otherwise: u8) -> u8\n"
         "  match $.storage.read(first) do\n"
         "    none then\n      return otherwise\n    end\n"
         "    some(bytes) then\n      return bytes[bytes.len - 1]\n    end\n"
         "  end\n"
         "end\n"
         "fn show(what: string, bytes: ?[]u8)\n"
         "  $.print(what)\n"
         "  if there := bytes then\n    $.print(there)\n  else\n    $.print(\"none\")\n  end\n"
         "end\n"
         "fn keep(bytes: []u8) -> bool rescue $.storage.WriteError\n"
         "  $.storage.write(first, bytes) rescue return\n  true\n"
         "end\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  count! += 1\n"
         "  show(\"at first\", at_first)\n"
         "  show(\"before\", $.storage.read(first))\n"
         "  few: [3]u8 = { 65, 0, count }\n"
         "  if keep(few) rescue false then\n    $.print(\"kept\")\n  end\n"
         "  was := $.storage.read(first)\n"
         "  second.write(\"text\") rescue err then\n"
         "    $.print(\"too large\") if err == $.storage.WriteError.oversize\n"
         "    return\n"
         "  end\n"
         "  more: List[u8] = List.from(scratch!, { 66, 67 }) rescue return\n"
         "  _ = $.storage.write(first, more)\n"
         "  show(\"was\", was)\n"
         "  show(\"is\", $.storage.read(first))\n"
         "  _ = first.write(few[1..<1])\n"
         "  show(\"empty\", $.storage.read(first))\n"
         "  _ = first.write(few)\n"
         "end\n",
     .frames = 4},
    {.name = "slots are values: passed, returned, chosen and kept, and stay apart",
     .source =
         "extern storage first\nextern storage second\n"
         "type Save = struct\n  slot: $.storage.Slot\n  spare: ?$.storage.Slot = none\nend\n"
         "persist kept: !$.storage.Slot = other(true)\n"
         "persist all: !List[$.storage.Slot] = List.from(heap, { first, second })\n"
         "persist saves: ![2]Save = { { slot = second }, { slot = first, spare = second } }\n"
         "persist turn: !u8 = 65\n"
         "fn other(one: bool) -> $.storage.Slot\n  return second if one\n  first\nend\n"
         "fn show(slot: $.storage.Slot)\n"
         "  if was := slot.read() then\n    $.print(was)\n  else\n    $.print(\"none\")\n  end\n"
         "end\n"
         "fn swap(a: $.storage.Slot, b: $.storage.Slot, byte: u8)\n"
         "  one: [1]u8 = { byte }\n  two: [2]u8 = { byte, 66 }\n"
         "  _ = a.write(one)\n  _ = $.storage.write(b, two)\n"
         "  show(a)\n  show(b)\n"
         "end\n"
         "show(first)\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  swap(first, second, turn)\n"
         "  swap(kept, other(turn == 65), turn)\n"
         "  for s in all do\n    show(s)\n  end\n"
         "  show(saves[0].slot)\n  show(saves[1].spare or first)\n"
         "  kept! = first if turn == 66\n"
         "  saves![0] = { slot = all[0] }\n"
         "  turn! += 1\n"
         "end\n",
     .frames = 4},
};

const compiled_programs programs_host = {items, sizeof items / sizeof items[0]};
