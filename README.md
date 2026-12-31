# ludo

A game-development programming language: Lua-simple syntax, Rust/Odin/C++-grade robustness,
layered for beginners, veterans and AI agents.

Three games written in ludo, to play in your browser:

- **[Invaders](https://ludo-lang.github.io/ludo/invaders/)**, a small one. Its source is in
  [`examples/invaders/`](examples/invaders/).
- **[mypong](https://ludo-lang.github.io/ludo/mypong/)**, a Pong with Twists, Smashes and Blocks, for
  one or two players, with keyboard, mouse or gamepads. Its source is in
  [`examples/mypong/`](examples/mypong/).
- **[Rooftops](https://ludo-lang.github.io/ludo/rooftops/)**, where a cat runs from roof to roof and
  collects lanterns, with keyboard, mouse or gamepad. Its source is in
  [`examples/rooftops/`](examples/rooftops/), a port of
  [nekomata's](https://github.com/nekomata-engine/rooftops).

mypong and Rooftops use [nekomata](https://github.com/nekomata-engine/nekomata-ludo), a game library
written in ludo.

- [`docs/spec/`](docs/spec/README.md) is the specification of the language.
- [`src/`](src/README.md) is the C bootstrap prototype built against it, and says how to build and
  run it.
- [`docs/save-to-screen.md`](docs/save-to-screen.md) says how long an edit takes to show in a running
  game.
