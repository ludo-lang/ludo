---
status: accepted
---

> **Absorbed by [spec ch6 §8](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A storage slot has a type that only a declaration makes

[ADR-0026](0026-a-program-writes-bytes-to-declared-storage-slots.md) declares slots, and the spec
adds that only the entry file may, so that a library *takes the slot as a parameter*. No type for
that parameter was ever named. The port of mypong found this: the module that knows what is saved
could neither read nor write it, so the entry file did both, told by a counter of saves
([#303](https://github.com/ludo-lang/ludo/issues/303)). The driving dev agreed to the name on
2026-12-28.

## 1. The rule

```ludo
-- saved.ludo
pub fn load(slot: $.storage.Slot) -> Saved

-- the entry file
extern storage saved_data
persist state: !Saved = saved.load(saved_data)
```

`$.storage.Slot` is the type of a name declared with `extern storage`, as `$.graphics.Image` is of one
declared with `extern image`. A declaration is the only thing that makes one. So the entry file still
shows every slot that a program has, and a library reaches the slots it is handed and no others.

`write` takes the slot without a mark. A mark says that the caller's value changes, and a `Slot` does
not: the bytes behind it do.

## 2. It is kept wherever an image is

In a field, an array, a container or a `persist`. The runner keeps a slot for as long as the process
runs, so a `Slot` never dangles and there is nothing to guard against. A module that saves by itself
wants the slot beside what it saves, and mypong's does that.

A reload can take away the declaration of a slot that a `persist` still holds. The slot goes on
working until the process ends. Ending it would need a check at each call, and a failure that no
program can meet outside of development.

## 3. It is not compared

`==` on two slots could only ask which declaration each came from. No program has needed that, and
one that does can keep an enum of its own beside the slot. An ordering would mean nothing. Refusing
both now leaves equality free to be added; giving it now could not be taken back.

## 4. Rejected

- **A program's own modules declare slots, and only libraries do not.** The slots of a program would
  then be spread over its files, and two modules could each declare a `save`.
- **Leave it, and drop the sentence about the parameter.** Every program that saves would carry its
  bytes through the entry file.
- **A `Slot` only as a parameter, never kept.** It is a rule of its own for no danger that it removes,
  and a module that saves in several places would take the slot in each of its functions.

## 5. #24 delta

**Zero** grammar tokens and root names. The companion count of `$.storage` goes from 0 types to 2:
`Slot`, and `WriteError`, which the spec has had since
[#148](https://github.com/ludo-lang/ludo/issues/148) and no count had taken in.

## 6. Amendments this ADR makes

- **[ADR-0026](0026-a-program-writes-bytes-to-declared-storage-slots.md)** §3 and §4: a declared slot
  has a type, `$.storage.Slot`, which `read` and `write` take.
- **[ADR-0033](0033-a-stamp-can-go-stale-and-the-companion-count-is-reconciled.md)** §9: `$.storage`
  has 2 types, not 0.
