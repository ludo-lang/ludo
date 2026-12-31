# ludo

A game-development programming language: Lua-simple syntax, Rust/Odin/C++-grade robustness,
layered for beginners, veterans and AI agents. `docs/spec/` is the normative spec; `src/` is
the C bootstrap prototype built against it.

## Build

`make check` is the everyday signal (UBSan) and `make asan` the same suite under ASan, which
`zig cc` does not give. `CC` defaults to `zig cc`; without zig, `make CC=clang check`. After editing `docs/spec/reference/reference.ludo`, run `make tokens ast`
and commit both dumps — CI diffs them.

## Before you…

- **write C in `src/`** → `docs/agents/c-standard.md`
- **touch an issue, PR or wayfinder map** → `docs/agents/issue-tracker.md`
- **triage an issue** → `docs/agents/triage-labels.md`
- **explore an area, name a domain term or write an ADR** → `docs/agents/domain.md`
- **change `examples/*/libs/nekomata/`** → don't: it is a copy, `docs/project-structure.md`
- **start a branch** → `docs/agents/worktrees.md`; read `GLOSSARY.md`, ADRs and the spec from
  your own worktree, never `main`'s
- **install or update skills, or configure an agent** → `docs/agents/setup.md`

## Skills

Shared workflows live in `.agents/skills/<name>/SKILL.md`. Load a named skill using
this agent's skill mechanism, or read that file directly when no mechanism exists.
