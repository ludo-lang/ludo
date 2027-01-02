---
status: accepted
---

> **Absorbed by [spec ch5 §1.8](../spec/05-runner.md):** the chapter is normative; this ADR
> keeps the argument.

> **Absorbed by [spec ch6 §8](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A tool declares the one folder it works in

The second stage of nekomata in ludo ([#358](https://github.com/ludo-lang/ludo/issues/358)) is a
palette editor, and an editor has to write the game's files. No program can: a game writes bytes to
declared slots and never names a file
([ADR-0026](0026-a-program-writes-bytes-to-declared-storage-slots.md)). The driving dev chose the rules
in §1 to §3 on 2026-12-30. The names in §4 were chosen in writing this. **Nothing here is built yet**, and
chapters 1, 5, 6 and 8 take it in with the change that builds it.

## 1. The rule

```ludo
extern folder project   -- in the entry file

fn load(folder: $.storage.Folder)
  text := folder.read_file("palette.ludo") rescue return
end
```

**A tool is a program that declares a folder**, and only `ludo tool TOOL.ludo FOLDER` starts it. The
person who starts it says which folder. The entry file declares it, once, as it declares slots.

- `ludo TOOL.ludo` refuses to start and says the right command. `ludo tool` refuses a program that
  declares no folder.
- The type is `$.storage.Folder`. A declaration is the only thing that makes one, so **a library reaches
  the folder that it is handed and no other**, as with a `Slot`
  ([ADR-0086](0086-a-storage-slot-has-a-type-that-only-a-declaration-makes.md)).
- A game cannot write files. That stays true, and it can be seen in one line of the entry file.

## 2. What a tool may do

It lists, reads, writes, deletes and renames the files in the folder and in the folders inside it. Writing
makes the file, and the folders of its path, where there are none. **It cannot leave the folder.** A path
that starts at a root, goes up, or follows a link to the outside is an error.

Deleting and renaming were left out until a tool needed them. An animation editor does: it makes, renames
and deletes animation files ([#396](https://github.com/ludo-lang/ludo/issues/396)). **A rename never writes
over another file**, because a name typed by mistake would then lose one. A tool that means to replace a file
writes it, and deletes the other.

## 3. Each call finishes at once, and says how it went

**A failed read or write is an error at the call**, and a failed write leaves the old file whole. So it is
with a delete and a rename, and one that fails leaves every file as it was.

A slot is the other way round: its write is handed over, and the program never learns that the disk was
full. That is right for a player, who can do nothing about it in the middle of a game. The author at an
editor can, and has to be told *not saved*.

This is an exception to [ADR-0006](0006-forbidden-and-required-shapes-of-the-platform-layer-api.md) R1 and
R7, under which nothing blocks and a file is asked for and polled. Both exist because a browser has no
blocking read. **A tool does not run in a browser**, and the web build refuses one. A slow disk holds up
the tool's own frame and nobody's game.

## 4. The calls

```
$.storage.list_files(folder: Folder) -> usize rescue FileError
$.storage.listed_file(folder: Folder, index: usize) -> []u8
$.storage.read_file(folder: Folder, path: []u8) -> []u8 rescue FileError
$.storage.write_file(folder: Folder, path: []u8, bytes: []u8) -> !
$.storage.file_version(folder: Folder, path: []u8) -> u64 rescue FileError
$.storage.delete_file(folder: Folder, path: []u8) -> !
$.storage.rename_file(folder: Folder, path: []u8, to: []u8) -> !
```

- They are not `read` and `write`, because those take a `Slot` and ludo has no overloads.
- **A listing is taken by `list_files` and stays until the next one**, so a loop over it is not disturbed by
  what it writes. It is two calls because no container can hold views (ch3 §6.3). Paths are relative to the
  folder, with `/`, in the order of their bytes. Names that begin with a dot are left out.
- What `read_file` and `listed_file` give is the runner's memory, valid until the frame entry returns, as a
  slot's bytes are.
- **`file_version` is another number once the file was changed**, by this program or by any other. A tool
  asks it instead of reading each file again.
- `FileError` has `missing`, `outside`, `failed` and `OutOfMemory`, and is the set of
  `write_file`, `delete_file` and `rename_file` too. A name that is taken is `failed`: a variant of its own
  would break each `match` that there is, and a tool that wants to say so asks for the name's `file_version`.

## 5. Rejected

- **`$.files`, always there.** It is shorter. Any library could then write files, in a game too, and
  nothing at the top of a program would say so.
- **A folder declared with its path**, `extern folder art = "art"`. A tool is for any game, so the path is
  the person's to give.
- **Asking for a file and polling for it.** Every editor would carry a waiting state for a browser that it
  does not run in.
- **A separate program for each editor.** The song editor needs the instruments, unsaved ones too, so
  nekomata's editors are one tool. The language does not demand that.

## 6. #24 delta

**Zero** grammar tokens, because an extern class is no reserved word (ch1 §5.15), and zero root names.
`$.storage` goes from 2 functions to 9, and from 2 types to 4.

## 7. Amendments this ADR makes

- **[ADR-0006](0006-forbidden-and-required-shapes-of-the-platform-layer-api.md)** R1 and R7: the files of a
  tool are read, written, deleted and renamed at the call.
- **[ADR-0026](0026-a-program-writes-bytes-to-declared-storage-slots.md)** §3: a tool names files by path,
  inside the folder it declares. A game still names none.
