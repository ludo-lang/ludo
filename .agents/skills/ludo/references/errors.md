# Diagnostics: Seen, Cause, Write

One row per diagnostic the bootstrap compiler emits, keyed by **code and message**.
A message is fixed text followed by `: ` and the subject it is about, so match on the
code, then on the message up to that colon. Search this page by code first: one code
(`check-mismatch` above all) carries many messages, and each message is its own row.

Every *Write* is a fix the compiler accepts, and `tools/check-error-table.py` checks
each one against `build/ludo check` in `make test`. A row cites the spec rule behind
it where one is the whole story; read that clause when the row does not settle the
case in front of you.

## Reading the output

| Seen | Cause | Write |
|---|---|---|
| A `bootstrap:parse-syntax` line, then a `bootstrap:lex-*` line further down | Lex errors are reported **after** the parse errors they cause, so the first line is the symptom. | Fix the `lex-*` line first, then check again. |
| `pending fn NAME` (or `pending let NAME`, `pending expr-stmt …`) on stdout | The bootstrap has not reached that construct yet, so the declaration went **unchecked**. This is the bootstrap's limit, not an error in your code; exit status 0 if nothing else failed. | Nothing to fix. A clean exit with `pending` lines proves less than a clean exit without them. |
| `pending fn NAME in FILE` | The same, for a declaration in a file the program reaches through `use`. | Nothing to fix. |
| `"secondary":[{…,"note":"it died here"}]` in a line | The error is about two places, and this is the other one. `primary` and each `secondary` carry their own file `name`. | Read both places before choosing which to change. |
| Several diagnostics after one edit | Later ones are often cascades of the first. | Fix the first and check again before reading the rest. |

## Lexer

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:lex-unterminated-string` — unterminated-string | A string literal has no closing `"` on its line. | `$.print("hi")` |
| `bootstrap:lex-bad-escape` — bad-escape | An escape the lexer does not know, such as `\q`. | `"a\n"` |
| `bootstrap:lex-malformed-number` — malformed-number | A numeric literal with no digits after its prefix or exponent (`0x`, `1e`, `0b2`). | `0x10` |
| `bootstrap:lex-unexpected-character` — unexpected-char | A byte that starts no token, such as a backtick. | Delete it, or write the operator meant: `1 + 2` |
| `bootstrap:lex-invalid-utf8` — invalid-utf8 | The file is not valid UTF-8. | Re-save the file as UTF-8. |

## Parser

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:parse-syntax` — a token's name, such as `)`, `end` or `ident` | The parser expected that token at the location. | Supply it: `x: i32 = (1)`; `fn f()` names the function. |
| `bootstrap:parse-syntax` — expression expected | A value is missing, as in `x: i32 =` with nothing after. | `x: i32 = 0` |
| `bootstrap:parse-syntax` — type expected | A type is missing, as in `fn f(x: )`. | `fn f(x: i32)` |
| `bootstrap:parse-syntax` — pattern expected | A `match` arm does not start with a pattern. | A variant, binding, literal or `_`, then `then`. |
| `bootstrap:parse-syntax` — identifier expected | A name is missing where the grammar needs one. | Write the name. |
| `bootstrap:parse-syntax` — declaration expected | Something other than a declaration at a module's top level. | Put it inside a `fn`, or declare it (`const`, `type`, `fn`, `persist`, `extern`). |
| `bootstrap:parse-syntax` — declaration in block or missing end | A `fn` or `type` opened inside a block, which nearly always means the block above it lacks its `end` (ch1 §6). | Close the block: `end` before the next `fn`. |
| `bootstrap:parse-syntax` — only a call is an expression statement | A bare expression used as a statement, such as `n + 1`. | Discard it with `_ = n + 1`, bind it, or return it as the tail. |
| `bootstrap:parse-syntax` — assignment requires a postfix place | The left side of `=` is not a name, field or index. | Assign to a binding: `n := g()` then `n = 2`. |
| `bootstrap:parse-syntax` — match requires an arm | A `match` with no arms. | Add the arms; `_ then … end` covers everything. |
| `bootstrap:parse-syntax` — attributes require type or fn | An attribute such as `#align(16)` above something other than a `type` or `fn`. | Move it onto the `type` or `fn` it marks. |
| `bootstrap:parse-syntax` — #explicit takes no space after # | `# explicit` with a space. | `#explicit` |
| `bootstrap:parse-syntax` — unexpected token | A token that no production accepts here. | Delete it, or check the line above for a missing `end` or `)`. |
| `bootstrap:parse-too-deep` — this expression is more than 1000 deep: give a part of it a name | A chain such as `a + a + …` or `a.b.c…` with more than about 1000 parts. Each part holds the ones before it. | Bind the first half to a name and go on from that, or loop over the values. |

## Modules

A `use` line is reported once. Nothing written through the name it would have bound is
reported again, so fix these first.

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-unknown-library` — the mapping has no library of this name | No folder under `libs/`, beside the entry file, holds a file with this `library` line. The key is the claimed name, never the folder's, and a `-` in it stands for `_` (ch4 §7.2.1). | `use "maths"`, where `libs/<any folder>/` has a file saying `library maths` |
| `bootstrap:check-unknown-file` — no file is at this path | The path is relative to the file that writes it (ch4 §3.4), and nothing is searched. | `use "./hud.ludo"`, with `hud.ludo` in the same directory |
| `bootstrap:check-path-form` — a path names a file with its `.ludo` extension | `use "./hud"`: no extension is inferred (ch4 §3.5). | `use "./hud.ludo"` |
| `bootstrap:check-path-form` — the file's stem is not an identifier, so it cannot be bound | The stem is the name the `use` binds (ch4 §3.4). | Rename the file: `use "./my_hud.ludo"` |
| `bootstrap:check-library-boundary` — a path stays inside its library: reach a library by its name | A path from a program into a library, or out of one (ch4 §3.2). | `use "maths"` |
| `bootstrap:check-unknown-module` — a type is qualified by a module this file uses | `hud.Panel` with no `use` for `hud` in this file. A `use` serves its own file only (ch4 §4.1). | Add `use "./hud.ludo"` to this file. |
| `bootstrap:check-duplicate-library` — two libraries claim this name, and in one program a name is one library | Two folders under `libs/` have the same `library` line (ch4 §6.2). `secondary` is the other. Nothing else is checked until one is gone. | Delete one folder. Nothing can rename it for one consumer. |
| `bootstrap:check-second-library` — a directory carries one `library` line, and this is its second | Two `library` lines in one directory (ch4 §2.2.2). `secondary` is the other. | Delete the line in the file that is not the root. |

## Names and declarations

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-unknown-name` — nothing in scope has this name | A misspelling, a missing `use`, or a name declared after the scope that needs it. | Copy the name exactly from its declaration. |
| `bootstrap:check-unknown-name` — this module declares no such name | A misspelling after `mod.`, or a name that module only `use`s: there is no re-export (ch4 §5.4). In a library, only the file with the `library` line answers (ch4 §3.4.1). | `hud.width()`, spelled as `hud.ludo` declares it |
| `bootstrap:check-private` — this is not `pub`, so only the module that declares it can name it | A declaration of another file with no `pub`. Private means not visible outside its file, in a program and in a library alike (ch4 §5.5). | `pub fn gap() -> i32` in the file that declares it |
| `bootstrap:check-unknown-type` — no type has this name | The same, for a type. | `fn f(r: Rock)` |
| `bootstrap:check-not-a-type` — this names a value, not a type | A `const` or `fn` name in a type position. | `fn f(x: i32)` |
| `bootstrap:check-not-a-type` — this names a module, not a type | The name a `use` binds, in a type position. | `fn f(p: hud.Panel)` |
| `bootstrap:check-not-a-value` — this names a module, not a value | The name a `use` binds, used by itself. A module is no value. | `hud.width()` |
| `bootstrap:check-not-a-value` — this names a type, not a value | A type name used as a value. | Build a value of it: `x: Rock = {}` |
| `bootstrap:check-duplicate` — this name is already declared | Two declarations with one name in one module; there is no overloading. The name a `use` binds is one of them (ch4 §4.4.1). | Rename one: `fn g() -> i32` |
| `bootstrap:check-not-callable` — this is not a function | A call on something that is not a `fn`, such as `N()` on a `const`. | `N` |
| `bootstrap:check-unknown-field` — the type declares no such field | A misspelled field, a field of a nested struct reached without naming it (ch2 §1.5: composition is a named field), or any field of a type parameter. | `e.transform.x`, not `e.x` |
| `bootstrap:check-self-inclusion` — this type contains itself by value | A struct, enum or `distinct` type holds itself directly, through `?T`, or through another type (ch2 §14.1). Each type on the cycle is reported. | Hold a `List`: `children: List[Node]` |
| `bootstrap:check-unknown-attribute` — no attribute of this name marks this declaration | The attributes are a closed set (ch1 §12.2): `#align(n)` on a `type`, `#vertex` and `#fragment` on a `fn`, and `#explicit` as the file's first line only. | `#align(16)` above the `type` |
| `bootstrap:check-explicit-binding` — an #explicit module writes every binding's type | `x := …` in a file marked `#explicit` (ch1 §11.3). | `x: i32 = 1` |
| `bootstrap:check-discard-value` — `_` discards a value and is never one | `_` read as a value; it is only a binding target or a pattern (ch1 §2.2). | Name the value: `x: i32 = n` |
| `bootstrap:check-extern-class` — an extern item is an image, font, shader, storage or folder | The word after `extern` is not one of the five classes (ch1 §5.14). | `extern image rock = "art/rock.png"` |

## Literals and constants

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-ambiguous-literal` — nothing here fixes this literal's type; annotate it | A bare literal has no type of its own, and nothing around it supplies one (ch1 §5.6.1). Comparing two literals (`1 < 2`) fails the same way. | `const MAX: i32 = 64` |
| `bootstrap:check-ambiguous-literal` — nothing in this call fixes this literal's type; write it with `as` | A generic call whose arguments for `T` are all bare literals: `big(1.0, 2.0)`, `count({ 1.0, 2.0 })` (ch2 §5.9). One typed argument or item is enough. | `big(1.0 as f32, 2.0)` |
| `bootstrap:check-literal-range` — this literal does not fit its type | The value overflows the annotated type, or the target of the cast it is under: `300 as u8` (ch1 §3.2.2). A signed type's least value is written with its sign, `-128`. | `const MAX: u16 = 300` |
| `bootstrap:check-mismatch` — a float literal where an integer is expected | `1.5` where an integer type is expected, `3.7 as i32` included (ch1 §3.2.2). This also fires before an `or` or `rescue` fallback check when the fallback is a float. | `const N: f32 = 1.5` |
| `bootstrap:check-mismatch` — a numeric literal cannot have this type | A number where a `bool` or other non-numeric type is expected. | `const B: bool = true` |
| `bootstrap:check-not-constant` — a const initialiser folds from literals, constants and operators only | A `const`, or a value in its array or struct literal, calls a function; const evaluation folds expressions and never runs code (ch4 §12.2). `$.vec2(…)`, `$.rgb8(…)` and a variant with a payload are calls. A variant without one, `none` and `$.graphics.canvas_size` with its `x` and `y` fold (ch4 §12.2.3, §12.2.4). | `const MAX: i32 = ONE + 1` |
| `bootstrap:check-not-constant` — a view of a constant is not constant: write the array's type | `const B: []i32 = A`, where `A` is a constant array (ch4 §12.2.2). Running code still lends `A` as a view. | `const B: [2]i32 = A` |
| `bootstrap:check-not-constant` — this field is left out, and its default is not constant | A struct literal in a `const` takes a default that calls a function (ch4 §12.2.1). | Write the field: `{ n = 1 }` |
| `bootstrap:check-constant-division` — this constant divides by zero | An integer `/` or `%` by zero in a `const`; it fails the build rather than faulting (ch4 §12.9). | `const N: i32 = 8 / 2` |
| `bootstrap:check-constant-bounds` — this index is past the end of a constant array or string | `A[2]` in a `const` or an array length, where `A` holds two items or bytes; it fails the build rather than faulting (ch4 §12.9). | `const N: i32 = A[1]` |
| `bootstrap:check-constant-cycle` — this constant depends on itself | Directly, through other constants, or through an array length in a type it is built from (ch4 §12.3.1). Each constant on the cycle is reported. | Give one of them a literal value. |
| `bootstrap:check-constant-overflow` — this constant overflows its type | An integer operation in a `const` whose result does not fit the type (ch4 §12.9). | `const N: u16 = 200 + 100` |

## Operators and conditions

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-operator` — this operator is not defined on these types | Mixed operand types, arithmetic on a plain `distinct` type, a `distinct numeric` multiplied by itself, or any operator on a type parameter (ch2 §5.5). No conversion is implicit (ch2 §2.9, §3.1). | `a as i64 + b` |
| `bootstrap:check-operator` — `==` and `!=` take an enum without a payload: read this one with `match` | `==` or `!=` on an enum where some variant carries a payload, whichever variant is compared (ch2 §16.2.1). `secondary` is that variant. | `match s do` / `point then` … `end` / `_ then` … `end` / `end` |
| `bootstrap:check-operator` — an enum has no order: only `==` and `!=` compare one | `<`, `<=`, `>` or `>=` on an enum (ch2 §16.2.1). | `p == Phase.over`, or a `match` that gives each variant a number |
| `bootstrap:check-operator` — a storage slot is only read and written, never compared | An operator between two `$.storage.Slot`s, or a `distinct` type over one (ch6 §8.2.5). | Keep an enum beside the slot, and compare that. |
| `bootstrap:check-operator` — a folder is only handed to `$.storage`, never compared | An operator between two `$.storage.Folder`s (ch6 §8.20.2). A tool has one folder. | Compare paths, or a value of your own. |
| `bootstrap:check-operator` — bitwise operators take matching integers | Bitwise operands of different widths. | `a & b as u32` |
| `bootstrap:check-operator` — this operator is not defined on this type | A unary operator on the wrong type: `-b` on a `bool`, or a negative literal as an unsigned type, `-1 as u8` (ch1 §3.2.2). | `not b`; `255 as u8` |
| `bootstrap:check-mismatch` — the two sides have different types | A comparison between different types. | `a as f32 < b` |
| `bootstrap:check-condition` — a condition must be bool | An integer or `?T` used as a condition; there is no truthiness (ch2 §16.4). | `return 1 if n != 0` |
| `bootstrap:check-condition` — a condition binds only from a ?T | `if e := x` or `while e := x` where `x` is no `?T` (ch2 §9.8). A fallible value is handled with `rescue`. | `e := n`, or make `n` a `?i32` |
| `bootstrap:check-modifier-falls-through` — a statement whose modifier binds a name must diverge | A modifier with `e := …` on a statement that carries on, such as an assignment (ch1 §6.14). Under `unless` the name is in scope on the lines after; under `if`, in that statement only. | `return 0 unless e := n` |
| `bootstrap:check-condition` — `and` takes bool operands | A non-`bool` operand of `and`. | `a != 0 and b` |
| `bootstrap:check-condition` — `or` takes bool or ?T operands | `or` on a value that is neither `bool` nor `?T`. | `fn f(a: ?i32, b: i32) -> i32` then `a or b` |
| `bootstrap:check-condition` — `not` takes a bool | `not` on a number. | `n == 0` |

## Absence: `?T`

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-optional-as-value` — this is ?T: handle the absence with `?.`, `or` or a bind | A `?T` used where a `T` is needed (ch2 §9.10). | `x?.radius or 0.0` |
| `bootstrap:check-mismatch` — `?.` needs a ?T on its left | `?.` on a value that is not optional. | `x.radius` |
| `bootstrap:check-mismatch` — the right side of `or` must have the left side's type, or the type inside it | With `x: ?T`, the right side of `x or ..` is neither a `T` nor a `?T` (ch2 §9.8). | `x or 0`, or `x or y` with `y: ?T` for a `?T` |
| `bootstrap:check-none-compared` — nothing is compared with `none`: read a ?T with `match`, or bind it, as in `return true unless v := x` | `x == none`, `x != none`, or the same turned round: every form that reads an absence binds what is there (ch2 §9.9.1). | `return true unless v := x`, `if v := x then`, or a `match` with a `none` arm |
| `bootstrap:check-ambiguous-none` — nothing here fixes which ?T this is | A bare `none` with no expected type. | `x: ?i32 = none` |
| `bootstrap:check-arity` — `some` takes exactly one value | `some(a, b)`. | `some(1)` |

## Failure: `rescue`

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-unused-fallible` — a fallible value is handled, propagated, or discarded with `_ =` | A fallible call's result is ignored; must-use makes that an error (ch2 §10.11). | `_ = g(n)`, `g(n) rescue 0`, or `g(n) rescue return` |
| `bootstrap:check-or-on-fallible` — `or` handles absence; a fallible value is handled with `rescue` | `or` on a fallible value. `or` is for `?T` and `rescue` for failure (ch2 §10.13). | `g(n) rescue 0` |
| `bootstrap:check-rescue-on-optional` — `rescue` handles failure; this is ?T, handled with `or` or a bind | `rescue` on a `?T`. | `n or 0` |
| `bootstrap:check-not-fallible` — `rescue` applies only where a fallible value is produced | `rescue` on a value that cannot fail. | Delete the `rescue`. |
| `bootstrap:check-propagation` — `rescue return` propagates the failure, so a function that returns a value must be fallible | `rescue return` in a function that returns a value and whose signature has no `rescue`. In one that returns nothing, and in the frame, it leaves and drops the error (ch2 §10.8.1). | `fn h(n: i32) -> i32 rescue Err` |
| `bootstrap:check-error-set-mismatch` — propagation keeps the error set; convert it explicitly | `rescue return` from a callee whose error set differs from this function's (ch2 §10.7). | Bind and convert: `m := g(n) rescue e then` / `return Other.odd` / `end` |
| `bootstrap:check-handler-falls-through` — a handler block must diverge: it has no value to yield | A `rescue e then … end` block that can reach its `end`. | End the block in `return`, `break` or `continue`. |
| `bootstrap:check-mismatch` — the default does not have the success type | `g(n) rescue X` where `X` is not the success type. | `g(n) rescue 0` |
| `bootstrap:check-no-error-set` — no signature in this file names an error set for a bare `rescue` to denote | A bare `-> T rescue`, but no signature in the file names an error set (ch2 §10.6). | `fn h(n: i32) -> i32 rescue Err` |
| `bootstrap:check-ambiguous-error-set` — a bare `rescue` could denote either error set | A bare `rescue` in a file whose signatures name two error sets (ch2 §10.6). | Name the set: `-> i32 rescue Err` |
| `bootstrap:check-not-an-error-set` — an error set is a declared enum | The name after `rescue` is not an `enum`. | `type Err = enum` / `bad` / `end`, then `rescue Err` |
| `bootstrap:check-ambiguous-fallible` — the success and error types are the same, so a returned value is ambiguous | `-> Err rescue Err`: a returned `Err` could be either side (ch2 §10.6.1). | Use a different success type, or `-> ?Err` if absence is what you mean. |
| `bootstrap:check-ambiguous-fallible` — this call makes the success and error types the same, so what it returns is ambiguous | A generic `-> T rescue Err` called with an `Err` for `T` (ch2 §10.6.1). | Wrap the value in a struct of its own, or call the generic with another type. |

## Mutation

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-unmarked-mutation` — writing into a place needs the mark after its root | A write through a `!` parameter without the mark (ch1 §7.10). | `r!.radius = 1.0` |
| `bootstrap:check-unmarked-mutation` — a ! parameter takes a marked place: write the mark after the root | Passing a place to a `!` parameter without the mark. | `g(r!)` |
| `bootstrap:check-misplaced-mark` — the mutation mark belongs on the root, before any other suffix | `r.radius! = 1.0` or `xs[0..<2]!` (ch1 §7.10a). | `r!.radius = 1.0` |
| `bootstrap:check-immutable` — the mark needs a binding or parameter declared with ! | `r!` where `r` was not declared writable (ch2 §12.2). | `fn f(r: !Rock)` |
| `bootstrap:check-immutable` — a parameter is never rebound; a ! parameter is written through its mark | `n = 1` on a parameter (ch2 §12.2.1). | Rebind a local copy: `m := n` then `m = 1` |
| `bootstrap:check-immutable` — the bytes of a `string` are only read: copy them into a buffer to change them | `text![0] = 1`, a writable view of a `string`, or its bytes as a `!` argument (ch2 §17.2.2). | `name: !TextBuf[16] = {}` then `name!.append(text)` |
| `bootstrap:check-immutable` — a colour's channels are only read: make the changed colour with `$.rgba8` | `c!.a = 128`, or a channel as a `!` argument (ch6 §4.3.7.3). | `c = $.rgba8(c.r, c.g, c.b, 128)`; `c! = …` where `c` is a `!` parameter or a `persist` |
| `bootstrap:check-immutable` — only a local binding is rebound | Assignment to a `const` or other non-local name. | `n: i32 = 1` then `n = 2` |
| `bootstrap:check-not-a-place` — this cannot be assigned to | The left side is a call result or other temporary, such as `g() = 2`. | `n := g()` then `n = 2` |

## Functions, calls and returns

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-missing-return` — this function can reach its end without returning a value | A path through a value-returning function ends with no tail and no `return`. `if`, `for`, `while` and `match` are statements and have no value. A `secondary` here is a last line that was read as part of the one above, as `-n` under `m := n` is. | `return 1 if n > 0` then `0` as the tail |
| `bootstrap:check-joined-lines` — two lines were read as one, because a newline ends no statement: if the second is the function's value, write `return` before it | A line that starts with `{`, `(` or `-` continues the line above (ch1 §1.2), so `m := n` then `{ x = m }` is `n { x = m }`, `(m)` is a call `n(m)` and `-m[0]` a subtraction. `primary` is the end of the first line's value and `secondary` where the second starts. | `return { x = m }`, `return (m)` or `return -m[0]`. Where the second line is not the function's value, begin it with a name. |
| `bootstrap:check-mismatch` — this is not the function's return type | The tail or `return` value has another type. | Change the value or the signature: `fn f() -> bool` |
| `bootstrap:check-mismatch` — this function returns a value | A bare `return` in a function with a return type. | `return 0` |
| `bootstrap:check-arity` — this call passes too many arguments | More arguments than parameters. | `g(1)` |
| `bootstrap:check-arity` — this call passes too few arguments | A parameter with no default got no argument. | `g(1)` |
| `bootstrap:check-mismatch` — this argument has the wrong type | An argument of another type than its parameter. A function fits only a `fn` type with the same `!` marks (ch2 §7.1.1). | `g(1)` |
| `bootstrap:check-mismatch` — the initialiser does not have the annotated type | `n: T = v` where `v` is not a `T`. | `n: bool = true` |
| `bootstrap:check-mismatch` — this call returns nothing to bind | `x := g()` where `g` returns nothing. | `g()` |
| `bootstrap:check-mismatch` — the value does not have the place's type | An assignment of another type. | `n = 1` |
| `bootstrap:check-mismatch` — the default does not have the field's type | A struct field default of another type. | `x: f32 = 0.0` |
| `bootstrap:check-no-loop` — this is not inside a loop | `break` or `continue` outside a loop. | Move it into a `for` or `while`, or use `return`. |

## Sum types and `match`

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-unknown-variant` — the type declares no such variant | A misspelled or missing variant in `Shape.square`, or in a pattern. | `Shape.point` |
| `bootstrap:check-unknown-variant` — the type declares no such variant, and a catch-all arm is `_` | A bare name as a whole arm that is not a variant: a misspelling, or a name meant to catch everything (ch2 §4.6). | `point then`, not `pont then`; `_ then`, not `other then` |
| `bootstrap:check-pattern-spelling` — a bare name as an arm is a variant, and this type has none: a catch-all arm is `_` | A bare name as a whole arm over a number, a string or a struct (ch2 §4.6). | `_ then`; name the value before the `match` to use it |
| `bootstrap:check-pattern-spelling` — inside a pattern a bare name binds: qualify the variant with its type | A variant's bare name inside a payload, whether the variant was meant or the binding only has its name (ch2 §4.6.2). | `on(Shape.point)`; to bind, use another name |
| `bootstrap:check-pattern-spelling` — `none` is not matched inside a pattern: bind the value, and match it on its own | `none` inside a payload. `?T` has no name to qualify it with (ch2 §4.6.2). | `on(m) then`, and inside it `match m do none then … end` |
| `bootstrap:check-pattern-spelling` — a whole arm names its variant without the type | `Shape.point then` (ch2 §4.6.3). | `point then` |
| `bootstrap:check-pattern-spelling` — a variant with a payload is written without its type | `Shape.circle(r)` in a pattern (ch2 §4.6.3). | `circle(r)` |
| `bootstrap:check-mismatch` — this names a variant of another type | A qualified variant whose type is not the one at that place (ch2 §4.6.3). For a `?Shape`, the `some(...)` is missing. | `on(Shape.point)`; `maybe(some(Shape.point))` |
| `bootstrap:check-arity` — this variant carries a payload | A payload variant written without its payload, in an expression or a pattern. | `Shape.circle(1.0)`; in a pattern, `circle(r)` |
| `bootstrap:check-arity` — the pattern does not match the payload | A pattern with the wrong number of payload fields. | `circle(a)` |
| `bootstrap:check-mismatch` — a variant pattern on a non-sum type | A `name(...)` pattern where the scrutinee is not an `enum` or `?T` (ch2 §4.6). | Match on a sum type, or replace the `match` with `if`. |
| `bootstrap:check-non-exhaustive` — the match does not cover this variant | A variant has no arm (ch2 §4.3); the subject names it. An enum under `$.` and a `?T` have the same rule. | Add the arm: `circle(r) then` / `return r` / `end`; for a `?T`, `none` and `some(x)`; or `_ then … end` |
| `bootstrap:check-unreachable-arm` — an earlier `_` arm matches every value | A `_` arm before other arms. A catch-all is legal only last (ch2 §4.5.2). | Move `_ then … end` to the end, or delete it. |
| `bootstrap:check-unreachable-arm` — the earlier arms cover every variant, so this arm never runs | A last `_` arm after arms for every variant (ch2 §4.5.2). | Delete the arm. |
| `bootstrap:check-unreachable-arm` — an earlier arm already matches every value of this variant | A variant with two arms, or a payload pattern after an arm that took the whole payload. | Delete the later arm, or merge their bodies. |

A **misspelled variant name raises nothing** in one place (ch2 §4.5.3): inside a payload,
without its type. `on(pont)` binds `pont` and matches every payload. Write a variant inside a
payload as `on(Shape.point)`, where a misspelling is an error.

## Arrays, literals and casts

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-untyped-literal` — nothing here fixes what this literal builds; annotate the binding | A bare `{…}` where no annotation, parameter, field or return type says what it is (ch3 §5.3). | `a: [2]i32 = { 1, 2 }` |
| `bootstrap:check-explicit-literal` — an #explicit module writes a struct literal's type name | A bare `{…}` building a struct in a file marked `#explicit` (ch1 §11.3). | `Rock{ radius = 1.0 }` |
| `bootstrap:check-missing-field` — this field has no default, so the literal writes it | A struct literal leaves out a field that declares no default; there is no implicit zero (ch2 §9.6). | Write the field, or give it a default: `x: f32 = 0.0` |
| `bootstrap:check-duplicate` — this field is already written | One field twice in a struct literal. | Delete one. |
| `bootstrap:check-literal-item` — a struct literal names each field: `field = value` | Positional items for a struct (ch3 §5.6). | `{ radius = 1.0 }` |
| `bootstrap:check-literal-item` — an array literal takes bare items and one fill arm `[_] = v` | `[2] = v` or `name = v` in an array literal. | `{ 1, 2, [_] = 0 }` |
| `bootstrap:check-literal-arity` — the literal does not supply this many items; `[_] = v` fills the rest | A literal for `[N]T` has more or fewer than `N` items and no fill arm (ch3 §5.10). `{}` is no exception. | `{ [_] = 0 }` |
| `bootstrap:check-fill-arm` — the fill arm `[_] = v` is written once, and last | An item or a second fill arm after `[_] = v` (ch3 §5.10.1). | `{ 1, [_] = 0 }` |
| `bootstrap:check-fill-arm` — the fill arm `[_] = v` is for a fixed array only | `[_] = v` in a struct literal (ch3 §5.10.4), or in a literal passed as a `[]T` (ch3 §6.3.4). | Name the fields, or leave out the defaulted ones. For a view, write each item. |
| `bootstrap:check-fill-arm` — a container is not copied, so it cannot fill an array | A fill value that is or holds a `List` (ch3 §3.1). | Write each item. |
| `bootstrap:check-list-literal` — a List needs an allocator: write `List.from(allocator, {...})` | A bare literal for a `List` (ch3 §5.5). | `xs: List[i32] = List.from(scratch!, { 1, 2 }) rescue return` |
| `bootstrap:check-mismatch` — a `{...}` literal cannot build this type | A `{…}` where a number, an enum or another type with no literal is expected. | `n: i32 = 1` |
| `bootstrap:check-mismatch` — this item does not have the type it fills | A field or array item of another type. | `{ radius = 1.0 }` |
| `bootstrap:check-mismatch` — an array length is a usize | The constant in `[N]T` has another integer type (ch1 §10.9). | `const N: usize = 4` |
| `bootstrap:check-not-constant` — an array length folds from literals, constants and operators only | A call, a parameter or a local in `[N]T` (ch1 §10.9). | `const N: usize = 4` then `[N]u8` |
| `bootstrap:check-value-parameter` — a value parameter is an array length only on its own | `[N * 2]u8` where `N` is a generic value parameter (ch1 §10.4). | `[N]u8` |
| `bootstrap:check-arity` — this type takes one type argument | `List[A, B]` or `Handle[]`. | `List[i32]` |
| `bootstrap:check-operator` — a range takes two integers of one type | `a..<b` or `b>..a` over floats, or over two integer types. | `0..<n as usize` |
| `bootstrap:check-index` — an index is a usize | An index or a slice bound of another integer type (ch2 §2.3). | `xs[i as usize]` |
| `bootstrap:check-index` — an index is one value | `xs[i, j]`. | `xs[i][j]` |
| `bootstrap:check-index` — this type has no elements to index | `[…]` after a value that is not an array, a `List`, a view or a `string`. | `r.radius` |
| `bootstrap:check-index` — a descending range does not slice | `xs[n>..0]`: `>..` drives a loop and never a slice (ch1 §7.7.3). | `xs[0..<n]` |
| `bootstrap:check-cast` — no cast exists from this type to that one | `as` converts between numbers, a `distinct` type and its base, and `char` to `u32`. A `bool` has no cast (ch2 §2.9). | `return 1 if on` then `0` |
| `bootstrap:check-cast` — an integer is not always a char: use `char.from_u32`, which yields ?char | `n as char` (ch2 §2.9.6). | `char.from_u32(n)` |
| `bootstrap:check-cast` — a numeric literal has no cast to this type | `1 as bool`, or a literal cast to a `char`, a struct or a `?T` (ch1 §3.2.2). | `true`; `char.from_u32(65)` |
| `bootstrap:check-constant-cast` — this cast loses information in a constant | `as` in a `const` whose value does not survive it (ch2 §2.9.8): a float with a fraction to an integer, or an integer that does not fit. The same cast at run time is silent. A cast between floats rounds and is no error. | `const B: i16 = A as i16` |
| `bootstrap:check-align` — #align takes one constant | `#align` with no argument, or with two. | `#align(16)` |
| `bootstrap:check-align` — #align takes a constant power of two | `#align(3)`, `#align(0)`, or a name that is no constant (ch3 §8.3.1). | `#align(16)` |
| `bootstrap:check-align` — #align cannot lower the type's natural alignment | `n` is smaller than the widest field needs; there is no packed layout (ch3 §8.3.1). | `#align(4)`, or no attribute |

## Views

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-stored-view` — a view is never stored: keep the container, or a handle, and take the view there | `[]T` in a struct field, an enum payload, or as the element of an array, `List` or `Handle` (ch3 §6.3). | `rocks: List[Rock]` |
| `bootstrap:check-stored-view` — this generic stores its type parameter, and a view is never stored | The type argument is a view, a `TextDesc` or `Scratch`, and the signature puts `T` in an array, a `List` or a `!` parameter (ch3 §6.3.3). The subject is that type. | Pass the container's elements, or a generic that takes `[]T` |
| `bootstrap:check-dead-view` — this view died at a mark on its origin; take it again after the mark | The view was taken from `xs`, and `xs!` comes before this use, in any branch or on an earlier turn of the loop (ch3 §7.1). The subject is that mark. | `v = xs[0..<1]` after the mark |
| `bootstrap:check-dead-view` — this view died when its origin moved | The container the view reads was assigned or passed away by value (ch3 §7.1). | Read the view first, or take one from the new owner. |
| `bootstrap:check-dead-view` — this view died when its origin was replaced | `xs = …` after the view was taken from `xs` (ch3 §7.1.1). | Take the view after the assignment. |
| `bootstrap:check-dead-view` — this view outlives the block that declares its origin | A view of a local, assigned to a name outside the local's block (ch3 §7.1.2). | Declare the container outside the block. |
| `bootstrap:check-dead-view` — the same expression hands this container on whole, so nothing else in it reads or writes the container | `g(xs[0..<1], xs!)`, `g(xs!, xs!)`, or a nested call that takes `xs!` as a `!List` beside a view of `xs`, in either order (ch3 §7.3.1). | Bind what the other argument reads first: `n := xs[0]`, then `g(n, xs!)` |
| `bootstrap:check-view-escape` — the caller keeps what is written through a `!` parameter, so a view written there derives from that parameter | A view of a local or of another parameter written to a `!?[]T` or `!$.graphics.TextDesc` parameter (ch3 §7.1.3). The subject is that parameter. | Return the view from a function that takes its container first |
| `bootstrap:check-temporary-view` — this view reads a value no binding holds; bind the value first | A view of a call's result, bound to a name (ch3 §7.4.3), or a literal bound as one: `w: []f32 = { 1.0 }` (ch3 §6.3.4). | `a := make()` then `v := a[0..<1]`; `w: [1]f32 = { 1.0 }` |
| `bootstrap:check-view-return` — a function with no receiver to derive from cannot return a view | `-> []T` on a function with no parameters (ch3 §6.5). | Take the container as the first parameter. |
| `bootstrap:check-view-return` — a returned view derives from the receiver, the first parameter | The returned view reads a local or a later parameter (ch3 §6.5). | Make its container the first parameter. |
| `bootstrap:check-view-return` — a returned view is writable when the caller marks the receiver, so drop the ! | `-> ![]T` (ch3 §6.8). | `-> []T`, and call it as `f(xs!)` |
| `bootstrap:check-unmarked-mutation` — a writable view needs the mark after its origin's name | `v: ![]T = xs[…]` with no mark (ch3 §6.8). | `v: ![]i32 = xs![0..<1]` |

## Moves and containers

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-moved` — a container moves rather than copies, and this one was moved from | A `List`, or a value holding one, read after it was assigned, passed by value, wrapped in `some(…)` or returned earlier in the same `return` (ch3 §3.2, §3.1.2). The subject is the move, with the path of the field that makes it one. | Use the new name, or pass a view: `fn see(xs: []i32)` |
| `bootstrap:check-move-out` — a container cannot move out of a place this function only borrows | Moving a container out of a `!` parameter, through a view, or out of the first parameter of a function that returns a view (ch3 §3.1.1, §6.5.1). | Take it by value: `fn f(xs: List[i32])` |
| `bootstrap:check-loop-names` — this loop gives one value: `xs.pairs()` gives each item's index too | `for i, x in xs`. Two names need two values (ch3 §12.4). | `for i, x in xs.pairs() do` |
| `bootstrap:check-loop-names` — `pairs()` gives two values, the index and the item | `for x in xs.pairs()`. | `for i, x in xs.pairs() do`, or `for x in xs do` |
| `bootstrap:check-structural-iteration` — a loop is iterating this container, so its structure cannot change here | `xs!.swap_remove(i)`, `xs = …` or `g(xs!)` inside `for x in xs` (ch3 §12.2). | `for i in xs.len>..0 do` |
| `bootstrap:check-no-such-method` — List has no such method: cull with `swap_remove`, empty with `truncate(0)` | `clear`, `retain`, `swap` or `with_capacity` (ch3 §11.13). | `xs!.truncate(0)` |
| `bootstrap:check-unmarked-mutation` — this method changes its receiver: write the mark after the root | `xs.truncate(0)`. | `xs!.truncate(0)` |

## Top level, `persist` and declared content

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-top-level-return` — top level is in no function, so there is nothing to return from | `return` or `rescue return` as a statement of the entry file (ch5 §2.2.1). | Put the work in a function, or give the value a default: `n := load() rescue 0` |
| `bootstrap:check-module-statement` — a module that is used never runs, so it holds no statement | A call or a binding at the top level of a file reached through `use` (ch5 §2.3). The subject is the module. | `pub const WIDTH: i32 = 1`, or a `pub fn` the entry file calls |
| `bootstrap:check-module-persist` — only the entry file declares a `persist`: take the state as a parameter | `persist` in a module or a library (ch5 §4.2.1). | `pub fn add(score: !i32)`, with the `persist` in the entry file |
| `bootstrap:check-module-storage` — a storage slot outlives the program, so only the entry file declares one | `extern storage` in a file reached through `use` (ch6 §8.2.1). An asset may be declared there. | Declare it in the entry file, `extern storage save1`, and take it as a parameter: `pub fn load(slot: $.storage.Slot)` |
| `bootstrap:check-module-folder` — only the entry file declares a folder: take it as a parameter | `extern folder` in a file reached through `use` (ch6 §8.19). | `pub fn load(folder: $.storage.Folder)`, and the entry file hands it over. |
| `bootstrap:check-persist-initialiser` — a `persist` declaration carries an initialiser | `persist tick: !u64` (ch5 §4.3.1). | `persist tick: !u64 = 0` |
| `bootstrap:check-persist-scope` — a function names no `persist`: take it as a parameter | A function body that names a `persist` (ch5 §4.2.5). A top-level binding named there is `check-unknown-name`. | `fn step(tick: !u64)`, called as `step(tick!)` |
| `bootstrap:check-persist-scope` — top level runs in order, and this `persist` is declared below | A top-level statement or another initialiser above the declaration (ch5 §4.2.5). | Move the `persist` above its first use. |
| `bootstrap:check-unmarked-mutation` — a `persist` outlives the frame, so replacing it needs the mark: `name! = value` | `tick = 1`, which is how a local is rebound (ch5 §4.1.4). | `tick! = 1`, on a `persist` whose type carries `!` |
| `bootstrap:check-move-out` — a container cannot move out of a `persist`, which every frame reads | `mine := trail`, or passing `trail` by value (ch3 §3.1.1). | Pass a view: `fn see(xs: []i32)` |
| `bootstrap:check-persist-function` — a `persist` holds no function: a reload replaces the code it points at | A `fn` type in a `persist`, at any depth (ch5 §4.5.3). The subject is the path of the field. | Keep an enum, and `match` on it to choose the function. |
| `bootstrap:check-stored-target` — the runner lends a `Target` to one frame, so nothing outside it holds one | A `Target` in a `persist` or a top-level binding, at any depth (ch5 §3.7). | Take it as a parameter: `fn draw(screen: !Target)`. For an image of your own, keep the `Image` and ask for its target in each frame: `$.graphics.draw_into(small!)` |
| `bootstrap:check-heap` — `heap` is named only in a `persist` initialiser: take an allocator as a parameter | `heap` in a function, a frame or a top-level binding (ch5 §4.5.8). | `persist trail: !List[i32] = List.from(heap, { 1 })` |
| `bootstrap:check-persist-allocator` — a `persist` container is backed by `heap`, not by an allocator of the program's own | `List.from(bump, …)` in a `persist` initialiser (ch5 §4.5.7). The subject is the path of the container. | `List.from(heap, { 1 })` |
| `bootstrap:check-persist-rescue` — an allocation that fails in a `persist` initialiser is a fault, so `rescue` handles nothing here | `List.from(heap, …) rescue {}` (ch5 §4.6.3). | Drop the `rescue`: `List.from(heap, { 1 })` |
| `bootstrap:check-literal-item` — a List's first elements are bare items, one each | `List.from(heap, { [_] = 0 })`, or a named item: neither has a length to fill. | `List.from(heap, { 0, 0 })` |
| `bootstrap:check-arity` — `List.from` takes an allocator and the first elements | `List.from(heap)`. | `List.from(heap, { 1 })` |
| `bootstrap:check-arity` — this type takes one length | `TextBuf[1, 2]`. | `TextBuf[32]` |
| `bootstrap:check-canvas-site` — the canvas is set by a statement of the entry file's top level, and nowhere else | `$.graphics.set_canvas` in a function, a block, or under a modifier (ch5 §9.3.1, §9.4). | `$.graphics.set_canvas($.graphics.Style.smooth)` on a line of its own |
| `bootstrap:check-canvas-site` — the canvas is set once | A second `set_canvas` (ch5 §9.4). `secondary` is the first. | Delete one. |
| `bootstrap:check-canvas-style` — the window opens with this style before top level runs, so write it here | A binding or a call as the argument (ch5 §9.3.1). | `$.graphics.set_canvas($.graphics.Style.crisp)` |
| `bootstrap:check-extern-path` — an asset names the file its bytes are in | `extern image rock` with no path. | `extern image rock = "rock.png"` |
| `bootstrap:check-extern-path` — a storage slot has a name and no path | `extern storage save1 = "…"` (ch6 §8.2). | `extern storage save1` |
| `bootstrap:check-extern-path` — a folder has a name and no path: whoever starts the tool says which | `extern folder project = "…"` (ch6 §8.19). | `extern folder project`, started with `ludo tool TOOL.ludo FOLDER` |
| `bootstrap:check-second-folder` — a tool works in one folder, and declares it once | A second `extern folder` (ch6 §8.19). `secondary` is the first. | Delete one. |
| `bootstrap:check-library-boundary` — an asset's path stays inside its library, which carries its own content | An asset path from a program into a library, or out of one (ch5 §8.2). | Copy the file beside the declaration: `"rock.png"` |

## The frame and the standard library

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-frame-parameters` — the frame entry takes exactly `screen: !Target, scratch: !Scratch` | A parameter missing, added, renamed, reordered or without its `!` (ch5 §3.4). | `frame(screen: !Target, scratch: !Scratch)` |
| `bootstrap:check-duplicate` — a program declares one frame entry | A second `frame` (ch5 §3.2). `secondary` is the first. | Merge the two bodies. |
| `bootstrap:check-before-frame` — top level runs before the first frame, and this belongs to a frame | A query under `$.input`, `$.video.render_scale()` or `$.graphics.draw_into`, at top level or in a function, constant or default that top level names, called or not (ch6 §4.12.3, §6.8.2.1, §7.9.1). `secondary` is where top level names it. | Read it in the frame: `skip := held()` inside `frame … end`. |
| `bootstrap:check-module-frame` — only the entry file declares the frame entry | `frame` in a file reached through `use` (ch5 §3.3). | A `pub fn` the entry file's frame calls: `hud.draw(screen!)` |
| `bootstrap:check-immutable` — a top-level binding is a constant in the frame: keep what changes in a `persist` | `n = 1` or `n!` in the frame, where `n` is a top-level binding (ch5 §2.6). | `persist n: !i32 = 0`, then `n! += 1` |
| `bootstrap:check-stored-scratch` — the frame's arena is never stored: take it as a parameter | A `Scratch` in a struct field, a payload, a container or a `persist` (ch3 §9.7). | `fn build(scratch: !Scratch)` |
| `bootstrap:check-scratch-escape` — a container allocated from `Scratch` ends with the call, so nothing else keeps it | A list made from `scratch!` that is assigned into a place, stored, pushed or passed by value (ch3 §9.7.1). | Pass a view, `fn see(xs: []i32)`, or copy the elements out |
| `bootstrap:check-scratch-escape` — a container allocated from `Scratch` is returned only when that is the receiver, the first parameter | `scratch` is a later parameter, so a caller cannot see what the list derives from (ch3 §9.7.1). | `fn made(scratch: !Scratch, n: i32) -> List[i32] rescue OutOfMemory` |
| `bootstrap:check-mismatch` — `List.from` allocates from an allocator | Something else before the elements: `List.from(8, { 1 })`. | `List.from(scratch!, { 1 }) rescue return` |
| `bootstrap:check-immutable` — an element is written through its mark: `x! = value` | `x = 1` inside `for x in xs!` (ch3 §12.2). | `x! = 1` |
| `bootstrap:check-method-value` — a function value is called directly, `f(a, b)`, and never as a method | `a.cmp(b)` where `cmp` is a parameter or a binding (ch2 §7.5). | `cmp(a, b)` |
| `bootstrap:check-no-such-method` — the module that declares this type declares no function of this name | `r.area()` finds `area` only in the module that declares the type of `r`, never in the file that calls it (ch2 §13.1, §13.4). | Call it as a function: `area(r)` |
| `bootstrap:check-arity` — `format` takes a buffer and a format string | `format(buf!)`. | `format(buf!, "{}", n)` |
| `bootstrap:check-format` — the format string is a literal, so its holes are checked here | A binding or a call as the format string (ch2 §17.5). | `format(buf!, "{}", n)` |
| `bootstrap:check-format` — the format string has a different number of `{}` holes from the values given | Count the `{}`. A lone `{` or `}` is text, and there is no `{0}` or `{:x}` (ch2 §17.5). | `format(buf!, "{} of {}", n, n)` |
| `bootstrap:check-format` — a hole takes an integer, a float, a bool, a char or text | A `$.vec2`, a struct, an enum or an optional as a value (ch2 §17.5). | Write its parts: `format(buf!, "{} {}", v.x, v.y)` |
| `bootstrap:check-unknown-type` — a standard-library type is written with its `$.` path | `Seconds`, `Color`, or another type of chapter 6 written bare (ch6 §12.4.3). | `t: $.Seconds`; a facade's own type has its module too: `$.audio.Voice` |

## Several return values

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-group` — a returned group has no type: destructure it, `a, b := f()`, or return it | A call that returns several values, used as one: bound to one name, passed on, discarded with `_ =`, or left as a statement (ch3 §14.2). | `a, _ := two(1)` |
| `bootstrap:check-group` — destructuring names every returned value, or `_` | `a, b := f()` where `f` returns three values (ch3 §14.3). | `a, b, _ := three()` |
| `bootstrap:check-group` — this yields one value, so it binds one name | `a, b := n`. | `a := n` |
| `bootstrap:check-group` — this function returns a group: write every value, or call one that returns it | `return g()` where `g` returns other types, or one value. | `return n, n` |
| `bootstrap:check-arity` — this returns a different number of values from the signature | `return a, b` against a signature with another number of types. | `return 1, 2` |

## Generics and interfaces

| Seen | Cause | Write |
|---|---|---|
| `bootstrap:check-generic-value` — a generic function is a value only with its type arguments | A generic `fn` named as a value with no type arguments (ch2 §5.8). The subject is the parameter left without one. | `g := first[i32]` |
| `bootstrap:check-uninferred` — no argument fixes this type parameter | No argument determines `T`. | `make[i32]()` |
| `bootstrap:check-mismatch` — this argument does not fit the generic | An argument contradicts the `T` an earlier argument fixed. | `same(a, a)` |
| `bootstrap:check-container-argument` — a generic function copies its type parameter, and a container is never copied | `T` would stand for a `List`, or a struct, enum or array that holds one (ch3 §3.3.1). The subject is that type, and the message ends with the field that holds the container. | Pass what the container holds, `first(xs)` for a `List[i32]`, or write the function for the one type: `fn first_bag(…)` |
| `bootstrap:check-unsatisfied` — the type argument does not satisfy this constraint | Satisfaction is declared, never inferred from matching functions (ch2 §5.4). | `impl Rock: Ranked[Rock]` |
| `bootstrap:check-unsatisfied` — no module-level fn discharges this member with its signature | An `impl` with no module-level `fn` of the member's name and exact signature, `!` marks included (ch2 §6.7.3). | `fn rank(v: Rock) -> f32` beside the `impl` |
| `bootstrap:check-arity` — the interface's arguments are written out, one per parameter | `impl Rock: Ranked` with no type arguments. | `impl Rock: Ranked[Rock]` |
| `bootstrap:check-duplicate` — this satisfaction is already declared | The same `impl` twice. | Delete one. |
| `bootstrap:check-orphan-impl` — an impl names a type this module declares | An `impl` for a type declared in another module (ch2 §6.7.6). | Put the `impl` in the type's declaring module. |
| `bootstrap:check-not-an-interface` — a constraint names an interface | A non-interface type after `:` in an `impl` or bound. | `impl Rock: Ranked[Rock]` |
| `bootstrap:check-interface-as-type` — an interface is a constraint only, never a type | An interface used as a parameter or value type (ch2 §6.4). | `fn f[T: Ranked[T]](r: T) -> f32` |
| `bootstrap:check-ambiguous-member` — two constraints provide this member | Two bounds both declare the member called (ch2 §5.5.1). | Rename one interface's member. |
