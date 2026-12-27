---
status: accepted
---

# The web build is a second compiler and one shared web runner

[#224](https://github.com/ludo-lang/ludo/issues/224),
[#227](https://github.com/ludo-lang/ludo/issues/227). The records make the web a constraint on the
design and defer building it. The driving dev asked on 2026-12-26 to bring it closer, so that a game
can be shown by sending a link. `make play-web GAME=FILE.ludo` now writes a folder of static files
that plays the game in a browser tab. This ADR says how that is built and what it costs.

## 1. Emscripten compiles it, and nothing else

**Emscripten is a second compiler, pinned, for this one target.** `zig cc` stays the compiler of
everything else, and no native target needs a web tool. `tools/emscripten.sh` is the pin, as
`tools/build-sdl3.sh` is SDL3's.

`zig cc` does compile the checker and the interpreter for WebAssembly, and `make wasm-check` tests
them that way. It cannot build the rest: SDL3's browser code is written against Emscripten's
headers and its JavaScript.

## 2. One web runner serves every game

**What becomes WebAssembly is the bootstrap compiler**: the checker, the interpreter and the SDL3
host. Together they are the web runner. A game ships as its own source and images, beside a copy of
it, and `game.json` tells it which files to fetch. Packaging a second game is a copy and compiles
nothing.

Compiling ludo code itself to WebAssembly belongs to the keeper compiler, which does not exist yet.

## 3. How it runs

- **SDL's main callbacks call one turn of the runner's loop** (ADR-0057 §3), in `src/driver/web.c`.
  The native loop makes the same call and then waits. Asyncify is not used.
- **There are no threads.** They need HTTP headers that a free static host does not let its users
  set.
- **It draws with SDL's 2D renderer on WebGL**, on an opaque surface (ch6 §4.1.5). There is no
  renderer to fall back to: without WebGL the program does not start.
- **Saves are SDL's persistent storage** ([#230](https://github.com/ludo-lang/ludo/issues/230)),
  which is Emscripten's IDBFS: a folder in memory, loaded from IndexedDB before the program and
  stored again after each change. `src/web/files.js` changes two things in IDBFS, because SDL's
  option has no setting for either:
  - **Each address has a database of its own.** IDBFS names the database after the folder, which is
    fixed when SDL is built, and every sync deletes what its page does not have. Two games in one
    database would delete each other's saves, in folders of their own too.
  - **A failure is kept for the host to report** (ch6 §8.11). SDL writes a line of its own to the
    console when the load fails, and IDBFS drops the error of every later sync. Until a load has
    succeeded the page stores nothing, so it cannot delete saves it did not see.

**The specification does not begin to require a web backend.** An implementation without one conforms
as before.

## 4. What it costs

- **A second toolchain** to pin and upgrade. It is 1.6 GB on disk.
- **One more file of the host for each target.** Three things differ in a browser: which renderer
  opens, the kind of window it needs, and a save the browser refuses later. The build includes
  `src/platform/web.c` for them, or `native.c` everywhere else. No code asks which target it is on
  (ADR-0006 R3), and the platform API stays one shape.
- **Two functions of IDBFS replaced**, which are not a documented interface. The browser check covers
  both when Emscripten is upgraded.
- **Size.** Every game's folder carries the whole web runner: 1.25 MB of WebAssembly and 160 kB of
  JavaScript, or 385 kB and 39 kB compressed.
- **The game is interpreted, and its source is public.** Whoever can play it can read it.
- **CI time.** On a 4-core machine shared with other work, installing Emscripten takes 23 s, SDL3
  24 s, the web runner 5 s and the browser check 8 s. With the first two cached, 13 s are left. The
  time to restore the caches and to install the browser is not in these numbers.

**Speed is not a cost so far.** In headless Chromium, which draws in software (SwiftShader), Invaders
with its whole swarm on the screen ran at 60.0 turns a second over 8 s, at 1280 by 720 and at 1920 by
1080. A turn took 1.1 ms on average and 3.1 ms at worst, of the 16.7 ms there are. A real GPU and
other browsers have not been measured.

## 5. Rejected

- **Compile a web runner for each game**, with its files inside. Every author would need Emscripten.
- **`zig cc` with our own JavaScript in place of Emscripten's.** That is a platform layer of our own,
  which ADR-0056 gave up.
- **SDL's WebGPU backend.** It is not in the pinned SDL3, and it requires Asyncify.

## 6. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 7. Amendments this ADR makes

Each of these calls the web backend deferred, and it is built. The web stays a shaping constraint on
the design, and none of their rules moves.

- **[ADR-0001](0001-own-the-platform-layer.md)** — *its backend is deferred* no longer holds.
- **[ADR-0002](0002-webgpu-model-as-renderer-api.md)** — the web backend is built on WebGL, through
  SDL's 2D API. It is not the WebGPU pass-through this ADR expected.
- **[ADR-0006](0006-forbidden-and-required-shapes-of-the-platform-layer-api.md)** — the backend its
  rules kept reachable is built. R3 holds in its code: the web is chosen by the files the build
  includes.
- **[ADR-0020](0020-the-bootstrap-compiler-is-written-in-c.md)** — the `wasm32` target is no longer
  deferred, and `zig cc` is no longer the only build tool: Emscripten builds that target.
- **[ADR-0037](0037-a-backend-clears-a-floor-and-shaders-are-the-third-rung.md)** — the deferred web
  backend it names is built, on WebGL and for the facade alone.
- **[ADR-0056](0056-the-platform-layer-is-delegated-to-a-third-party-library.md)** — §4's *deferred
  web backend* is built, over the delegated library.
- **[ADR-0057](0057-the-delegated-platform-layer-is-sdl3.md)** — §3's *backend deferred* and *nothing
  ships on it* no longer hold. The renderer it gives the browser is the one that is built.
