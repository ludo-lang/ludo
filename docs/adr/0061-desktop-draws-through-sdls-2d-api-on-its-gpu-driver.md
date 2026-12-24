---
status: accepted
---

# Desktop draws through SDL's 2D API, on its gpu driver

[ADR-0057](0057-the-delegated-platform-layer-is-sdl3.md) §3 says that desktop renders through
SDL_GPU and the browser through SDL's 2D render API, and calls that two renderer components.
[#171](https://github.com/ludo-lang/ludo/issues/171) asked which one the first playable build
draws with, and [#172](https://github.com/ludo-lang/ludo/issues/172) built the answer.

## 1. The rule

**Desktop still renders through SDL_GPU, by way of SDL's 2D render API.** That API has a driver
named `gpu`, which is written on SDL_GPU, and the host asks for it by name. Left to choose, SDL
takes its older `vulkan` driver first, which is not SDL_GPU.

**If `gpu` cannot start, the host takes SDL's own choice and prints one line that names it.** A
machine without a Vulkan driver still gets a window. CI does not accept the substitute: it installs
Mesa's lavapipe, a Vulkan driver that runs on the CPU, and its tests require `gpu`.

## 2. Why

- The five drawing calls of the reference program need no shader of ours. Using SDL_GPU directly
  means writing the pipelines, the batching and the shaders that the `gpu` driver already has.
- Drawing code written to the 2D API is what ADR-0057 §3 gives the browser. For as long as the
  facade is all that is drawn, there is **one renderer component and not two**.

## 3. What it costs

- **What the 2D API cannot do is not supported.** `multiply` blend, textured and tiled paint and
  the `smooth` style are the ones known. A program that asks for one is stopped with a message
  (#171). None is ruled out for good: the renderer hands out its SDL_GPU device, so a pass of
  our own can be added beside it.
- **The user's shaders (ch6 §9) need SDL_GPU itself.** This decision does not reach them.
- The `gpu` driver draws into a buffer of its own and copies that to the window, at a render scale
  of 1 too. The copy is SDL's and not a target the host asked for, which is what ch6 §7.7 is about.

## 4. Amendments this ADR makes

- **[ADR-0057](0057-the-delegated-platform-layer-is-sdl3.md)** — §3's *desktop renders through
  SDL_GPU* gains *by way of SDL's 2D API*. The library, the browser's renderer and the reasons for
  both do not move.
