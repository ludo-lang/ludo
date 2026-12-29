# Chapter 3 — Memory and aggregates

## 0. About this chapter

**0.1** This chapter is **normative**. It states the rules a conforming
implementation MUST follow, and nothing else. Rationale lives in the ADR or
issue each clause cites; where a reader wants to know *why*, the citation is the
answer and this chapter does not repeat it. (ADR-0044 §5.)

**0.2** The key words MUST, MUST NOT, SHALL, SHOULD and MAY are used in their
RFC 2119 sense. Where this chapter says a construct is a **compile error**, a
conforming implementation MUST reject the program and MUST report the error
under chapter 7's envelope (ADR-0018).

**0.3** This chapter owns **memory and the aggregates that live in it**: the
memory model, moves, the two core aggregates and their literal, views, view
invalidation, layout, allocators, handles and pools, container semantics,
`defer` and must-use, and what `unsafe` permits. [Chapter 1](01-grammar.md) owns
the spelling of every form named here, and [`grammar.ebnf`](grammar.ebnf)
remains the authority on syntax. [Chapter 2](02-types.md) owns what a type
*means*; this chapter owns where its bytes are and how long they last.

**0.4** This chapter does not own the **C boundary** (#29), the **facade
signatures** that take or return the types named here (chapter 6), `persist`
and reload (chapter 5), or the **diagnostic envelope** (chapter 7). Where a
clause reaches one of them, it names the routing.

**0.5** Every clause cites its source. A clause with no citation is a defect.

**0.6 A note on two numbers.** This chapter's layout source is
**[issue #25](https://github.com/ludo-lang/ludo/issues/25)**, *Decide how a type
declares its memory layout*. It is **not** ADR-0025, which is
*Fullscreen is a player preference* and has nothing to do with memory. The
corpus conflates them in four places; see
[`coverage/03-memory.md`](coverage/03-memory.md) §0. Every layout clause below
cites **#25**.

---

## 1. The memory model

**1.1** There is **no tracing garbage collector**. (#8, which excludes it on
frame pauses.)

**1.2** There is **no borrow checker, no ownership-and-borrowing discipline, no
lifetimes, no regions and no aliasing analysis** anywhere in the language. (#8;
#2, which found a borrow checker does not survive gamedev contact; chapter 2
§1.7.)

**1.3** **Safety comes from how a program is normally written, and is checked
while it runs.** It is not a compile-time proof. The two mechanisms are
**generational handles** for lasting links (§10) and **arenas and pools** for
allocation (§9, §10). (#8 §1.)

**1.4** **There is no build-mode behaviour switch.** Bounds checks are always
on, and integer overflow is always checked (chapter 2 §8.3). An implementation
MUST NOT make either depend on a build mode, an optimisation level or a flag. To
skip a bounds check a program writes `unsafe` **in the source** (§16). (#8 §8(a);
ADR-0023 §2, which makes accept/reject flag-invariant.)

**1.5** **Leak detection is a swapped allocator, not a hidden mode.** An
implementation MUST NOT provide leak detection as a build mode; a checker
allocator is an ordinary value a program passes where it would have passed any
other. (#8 §8(b); ADR-0042 §9.)

**1.6 Allocation by absence.** There is **no ambient allocator, no implicit
context, and no global `new`**. A function that allocates MUST have received an
allocator as a parameter. The single exception is `heap` in a `persist`
initialiser in the entry file (§9.12). (#8, the #5 criterion-1 constraint;
ADR-0042 §8.)

**1.7** **No builtin container grows implicitly.** Growth names an allocator at
the growth point, always. (#8, the constraint that makes §1.6 hold; #15.)

**1.8** **Memory leaks are detected, not prevented.** This is the one hazard in
§17's table that the safe layer does not close, and it is the stated price of
having no GC. (#8 §8.)

---

## 2. Values, references, and in-place mutation

**2.1** **There are no raw pointers in the safe layer.** `&x`-and-store does not
exist, and no safe-layer construct produces a storable reference to a place.
(#8 §3.)

**2.2** **Passing a value to a function is by value.** An implementation MAY
pass a large value by hidden reference where the difference is unobservable;
this is a permitted optimisation and never a semantic difference. (#8 §3.)

**2.3** A **lasting link between values is a generational handle** into a pool
(§10), never a stored reference. (#8 §1, §3.)

**2.4** **In-place mutation happens only through transient, marked,
non-escaping access**: a function's writable parameter, or a pool's scoped lend.
The access is marked at the call site with `!` (chapter 1 §7.10), and **write
access MUST NOT be stored** or outlive the moment it was granted. (#8 §4;
#11 Q3.)

**2.5** `!T` and `T` are the same type, differently accessed; `!` is not a type
constructor (chapter 2 §12.1, chapter 1 §9.2). Nothing in this chapter converts
between them, because there is nothing to convert.

**2.6** **There is no destructor and no scope-based destruction.** Cleanup is
`defer` (§15). (#8 §5.)

---

## 3. Moves

**3.1** **A container moves on assignment, and containers are not copyable.**
(#15 Q14.)

**3.1.1 What a move is.** A container, or a value that holds one, moves where
its value is read out of a place into another: a binding, an assignment, an
item of a literal, an argument passed by value, a payload a pattern binds, or a
`return`. Three reads are not moves: a container where a `[]T` is expected is
lent as a view (§6.1), a `!` argument is lent in place, and the first argument
of a call that returns a view is read where it is, because the view derives
from it (§6.5). **Moving a part moves the whole**: `xs := bag.items` leaves
`bag` moved from, because no clause gives a half-moved struct a meaning. **Only
an owner moves out**: moving a container out of a `!` parameter, or through a
view, is a compile error, because the caller still names that place. So is
moving one out of a `persist`, marked or not: the next frame still names it, and
nothing would be there (ch5 §4.1.1;
[#147](https://github.com/ludo-lang/ludo/issues/147)). For the
same reason a container is never a fill arm's value (§5.10.5): the arm copies.
Assigning the whole binding again makes it usable again. (Authored by repair,
Band 3 — [#145](https://github.com/ludo-lang/ludo/issues/145).)

**3.1.2 A wrapped value moves as itself, and a `return` moves its values in
order.** What `some(…)` holds, either side of an `or`, the operand and the tail
of a `rescue`, and each value of a group is read out of its place as if it stood
alone. So `some(l)` moves `l` and obeys every rule about `l`: §3.1.1's borrowed
places, §3.2, §7.1's kill and §9.7.1. `return l, l` is a compile error at the
second `l`, and so is `return l, l.len`; `return l.len, l` reads and then moves.
What a `return` moved is gone with the function, so text after a `return` in a
branch still has it. (Authored by repair, spec review —
[#129](https://github.com/ludo-lang/ludo/issues/129).)

**3.2** **Use of a moved-from binding is a compile error naming the binding and
the move site.** The check is shallow — *was it moved?* — and is **not lifetime
tracking**; it is the same shape as must-use (§15.3). (#15 Q14.)

**3.3** **Move-only is transitive and has no marker to write.** A struct with a
move-only field is move-only, and the compile error names the field and its
path. The property is **inferred within the signature radius**, so locality
holds. (#15 Q20.)

**3.3.1 A type parameter never stands for a move-only type.** A generic body may
copy a `T`, because it is checked once for any `T` (chapter 2 §5.2) and no
signature says that `T` moves. So a type argument of a generic **function** MUST
NOT be move-only, whether the call infers it or the program writes it (chapter 2
§5.8). A violation is a compile error naming the type and, by §3.3, the field
that makes it move. The rule reads the type arguments and never the body, as
§6.3.3's does. `first(xs)` over a `List[i32]` is legal, because `T` is `i32`; over
a `List[List[i32]]` it is not. A container's element type is not under this rule:
`List[List[i32]]` is a legal type, and §11's operations move what they hold.
([ADR-0060](../adr/0060-a-type-parameter-never-stands-for-a-container.md) §1.)

**3.4** **Duplication is an explicit `clone(allocator)`; sharing goes through a
view** (§6). There is no implicit deep clone and no shallow alias. (#15 Q14.)

---

## 4. The two core aggregates

**4.1** There are **exactly two compiler-known aggregates**: the nominal
**`struct`** and the **fixed array `[N]T`**, whose length is part of its type.
(#15 Q1; chapter 1 §5.3, §9.4.)

**4.2** **There is no tuple type.** (#15 Q1.) The one construct that resembles
one — fixed-arity multiple returns — has no type at all (§14).

**4.3** **`List[T]` and `Map[K,V]` are library generics** over §4.1's pair plus
an allocator, not core aggregates. (#15 Q1.)

**4.4** Lua's one table is replaced by **one literal syntax, not one type**
(§5). The promise is kept at the surface and paid for in the type system.
(#15.)

---

## 5. The literal `{...}`

**5.1** **One literal form `{...}` serves every aggregate, and the expected type
decides its meaning.** `{x = 1}` is a struct or a `Map[string, int]` according
to the target. (#15 Q2, Q13.)

**5.2** **The expected type comes only from the signature radius** — a
parameter, a declared binding, a field, or a return type. It is **never** whole
-program inference. (#15 Q2, Q22; chapter 2 §11.4.)

**5.3** **A bare `{...}` with no expected type is a compile error naming the
missing entity.** An implementation MUST NOT default it. (#15 Q3.)

**5.4** **A `{...}` literal is a fixed-size value and does not allocate.** This
is what lets a beginner write `{1, 2, 3}` with no allocator decision while
§1.6's allocation-by-absence holds. (#8 §2.)

**5.5** Because construction *is* growth, **`l: List[int] = {1, 2, 3}` is a
compile error naming what is missing**. A `List` is constructed from a literal
by handing it to something that owns storage. (#15; #8 §2.)

**5.6** **Struct literals are named-field only.** There is no positional struct
literal. (#15 Q8.)

**5.7** **Field defaults are permitted, and a literal may omit only defaulted
fields.** (#15 Q21; chapter 1 §5.3; chapter 2 §9.6, which reconciles this with
#9's prohibition on an *implicit* zero.)

**5.8** **`{[expr] = v}` is the computed- or non-string-key form.** (#15 Q2.)

**5.9** **Literals nest recursively**: `grid: [2][2]int = { {1, 2}, {3, 4} }`.
(#15 Q2.)

**5.10 A fixed-array literal supplies every element, unless it carries a fill
arm.** For a target `[N]T`, a literal of positional items MUST supply exactly
`N` of them. No source had ever stated this, and no source had stated the
alternative either; both are stated here.
([#116](https://github.com/ludo-lang/ludo/issues/116).)

**5.10.1 The fill arm is `[_] = v`**, written **last** and **at most once**:

```ludo
bytes: [1024]u8      = { [_] = 0 }
head:  [4]u8         = { 0xCA, 0xFE, [_] = 0 }
grid:  [2][2]int     = { [_] = { [_] = 0 } }
```

It supplies the value for **every element the literal does not write
positionally**, and for no other. A literal with fewer than `N` positional items
and no fill arm is a **compile error naming the arity**, as before.

**5.10.2 No production is added and no terminal is spent.** `LiteralItem`
already admits `"[" Expr "]" "=" Expr` (§5.8) and `_` is already a
`PrimaryExpr` (chapter 1 §2.2), so `[_] = v` **parses under the grammar as
shipped** — this clause assigns a meaning to a shape the grammar already
accepts and that no rule gave a meaning to. **Zero delta against #24**, and no
chapter 1 §13.9.1 crossing: §13.8's payment rule is charged on a new operator or
keyword, and there is neither.

**5.10.3 `_` means here what it means in a pattern.** It is *the case not
otherwise named* — chapter 1 §2.2's discard token in its wildcard reading, the
same one `Pattern`'s `"_"` alternative carries. It is **not** an expression and
evaluates to nothing; `[_]` is legal in this position and nowhere else, and an
implementation MUST reject `_` as an array index elsewhere.

**5.10.4 The arm is for `[N]T` only.** A struct already has per-field defaults
(§5.7) and its fields have different types, so one fill value could not be
well-typed across them; a `Map` literal has no unwritten keys to fill. An
implementation MUST reject `[_] = v` against any target that is not a fixed
array.

**5.10.5 `v` is evaluated exactly once**, after the positional items and in
source order, and the resulting value is copied into each unwritten element —
including when it fills **zero** elements. An implementation MUST NOT evaluate
it per element.

**5.10.6 This does not reopen #9.** The prohibition is on an **implicit** zero:
a value the language picks because the author wrote nothing. Here the author
writes the value and the compiler repeats it, which is chapter 2 §9.6's *written
default* one container deeper. **`{}` against `[N]T` with `N > 0` remains an
error** — it writes no value and asks for none — and that is what keeps #9
sharp rather than eroded. (#9; chapter 2 §9.3, §9.6.)

**5.10.7 What this deletes.** Chapter 5 §4.3.1 requires every `persist`
declaration to carry an initialiser, and before this clause a user type with a
`bytes: [4096]u8` field could satisfy it only by writing 4096 elements. The
realistic author does none of that: the buffer moves into a heap container it
does not belong in, or out of `persist` altogether, to dodge an initialiser that
cannot be written. The mandate was unsatisfiable at any realistic `N`, which is
the sense in which the spelling is semantics-bearing rather than sugar
(chapter 1 §13.8 rule 3: `#explicit`'s closed list rejects nothing here — the
arm omits no name).

---

## 6. Views: `[]T`

**6.1** **`[]T` is a view: a non-owning, non-storable second name for a place.**
It is the **universal boundary** — a function written against `[]T` accepts a
`[N]T`, a `List[T]` and an SoA column (§10.6) alike, with no cross-container
API. (#15 Q10, Q23.)

**6.2** A view is **not new machinery**: it is #8 §4's lend, and `!` marks it
writable. (#15 Q10.)

**6.3** **A view MUST NOT be stored.** It MUST NOT be a struct field, MUST NOT
be a `persist` declaration, and MUST NOT be captured by a container. Each is a
compile error naming the field or declaration. (#15 Q10, unchanged by
ADR-0047 §2.)

**6.3.1** **A sum type's payload is a stored place, as a field is**, so a view
in a declared variant is the same compile error, naming the variant. `?[]T`
stays legal in a parameter, a local and a return type, where a `[]T` is; it is
not legal in a field. Without this clause an `enum` would carry past the call
what a struct may not. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**6.3.2** **`$.graphics.TextDesc` holds a view and is not stored either.** Chapter
6 §4.5.3 gives it `text: []u8`, which §6.3 refuses a declared struct. It is a
struct the specification declares, and it is **itself under the view rule**: a
local, a parameter or a returned value may be one, a field, a payload, an element
or a `persist` may not, and it dies when its text does (§7). No program can
declare another. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**6.3.3 A generic does not store a view that its type argument brought.** Where a
type parameter stands for a view, a type that holds one (§6.3.2) or `Scratch`
(§9.7), the signature MUST name that parameter only as a value of its own: `T`
or `?T`, as a parameter, a result or a value of a group. An array, a `List` or
another container of `T`, and a `!` parameter of a type that mentions `T`, are
places that would keep it, and the call is a compile error that names the bound
type. `id[T](x: T) -> T` takes a view; `boxed[T](x: T) -> [2]T` does not. The
rule reads the signature and never the body (§6.6). (Authored by repair, spec review —
[#129](https://github.com/ludo-lang/ludo/issues/129).)

**6.3.4 A `{...}` literal where a `[]T` is expected builds a `[N]T`**, where `N` is
the number of items it writes, and the view lends that array. No binding holds the
array, so §7.4.3 says where this is legal: `count({ 6.0, 3.0 })` is, and so is
reading in the same expression a view that the call returns. `w: []f32 = { 6.0, 3.0 }`
is a compile error, and `w: [2]f32 = { 6.0, 3.0 }` is the repair. The literal has no
fill arm (§5.10.4), because nothing says how many elements one would fill, and no
place to mark, so a `![]T` parameter does not take it. **Its elements are stored
places**, so where `T` is a view or holds one, the literal is §6.3's compile error:
`{ xs[0..<1] }` for a `[][]i32` would keep a view where no mark could end it. (Authored by repair —
[#216](https://github.com/ludo-lang/ludo/issues/216).)

**6.4** **A local binding is a legal view position.** #15 Q10's *"parameter
position only"* means not-stored and not-escaping; it is not a ban on binding a
view to a local. (ADR-0047 §2.)

**6.5 The return rule.** **A function MAY return a `[]T` if and only if the view
is derived from the call's receiver, or from the runner's constant blob.** A
function with no receiver to derive from MUST NOT return a view, and doing so is
a compile error. (ADR-0047 §1.)

**6.5.1 A function whose result carries a view borrows its first parameter.** The
caller reads the result out of that argument, which §3.1.1 leaves where it is, so
moving the parameter away in the body is a compile error, as it is for a `!`
parameter. (Authored by repair, spec review —
[#129](https://github.com/ludo-lang/ludo/issues/129).)

**6.6** Both sources in §6.5 are visible in the callee's own body, so **the rule
is checked, not asserted**, and the check requires no whole-program view.
(ADR-0047 §1.)

**6.7** The constant blob is admissible as a source because it **outlives every
frame, every reload and every image swap** — the only unconditional lifetime in
the language. A `string` reaches `[]u8` through chapter 2 §17.2's widening, so a
returned literal is a legal view. (ADR-0047 §1; ADR-0043 §1, §2.)

**6.8 Writability flows from the receiver.** **A returned view is writable if
and only if the operand it derives from was marked `!` at the call site.** There
is **no `-> ![]T` return-type marker**: marking the return type would permit a
writable view derived from an unmarked receiver. (ADR-0047 §5.)

**6.9** Two consequences of §6.8 are recorded here and owned elsewhere:

- **`get_pixels` is restamped `get_pixels(image: !Image) -> []u32`.** The facade
  is chapter 6's; the signature change is ADR-0047 §5's and is recorded here
  because §6.8 is what causes it. (ADR-0047 §5, amending ADR-0009 §111 and
  ADR-0022.)
- **`format(dst: ![]u8, ...) -> []u8`** is an instance of §6.5 with the receiver
  spelled `buf`, not an exception beside it. (ADR-0047 §8; chapter 2 §17.10.)

**6.10** **Indexing is 0-based** (chapter 1 §7.8), so **`xs.len` is always one
past the last valid index**, which is what makes §6.11's range form correct by
construction. (#15 Q4.)

**6.11** **Slicing is `xs[a..<b]`**, using the half-open range operator, and
there is no inclusive form (chapter 1 §7.7). A slice of a view, an array or a
column is a view, and so is one of a `string` (chapter 2 §17.2.2). **Slicing is free and allocates nothing.** (#15 Q10, Q24;
ADR-0043 §4, whose *slicing is free* clause is #15's, inherited by `[]u8`
through the widening.)

**6.11.1** **A slice faults unless `a <= b <= xs.len`**, checked where the
slice is taken and with the same fault an index out of range has (chapter 5
§6.5.1). `xs[n..<n]` is an empty view, at the end included. A slice's bounds
are `usize`, as an index is (chapter 2 §2.3). An inverted range in a `for` is
not a fault and has no turns (§12.3.1): a loop over nothing is ordinary, and a
view of less than nothing is a mistake. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**6.12** **A writable sub-view is `name![a..<b]`** — the mark rides the root
binding and the suffix chain follows (chapter 1 §7.10, §7.10a). **`name[a..<b]!`
parses but is a compile error**, with the fix named: *the mutation mark belongs
on the root: write `name![a..<b]`*.
([#101](https://github.com/ludo-lang/ludo/issues/101); ADR-0047 §5.)

---

## 7. A view dies when its origin is touched

**7.1 The rule.** **A view dies when the place it derives from is next used with
`!` or moved.** Use of a dead view is a compile error naming the view and the
mark that killed it. (ADR-0047 §3.)

```ludo
v := xs.items()
xs!.push(e)                 -- the mark kills v
$.print(v)                  -- error: v was invalidated by `xs!` above
```

**7.1.1** **Replacing the origin kills its views too.** `xs = ...` on a local
writes the place whole and needs no mark (chapter 2 §12.2.1), and what the view
read is gone. It counts as the place's next use with `!`, and the error names
the assignment. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**7.1.2** **A view dies when its origin's block ends.** A view assigned to a
name declared outside that block is dead after it. (Authored by repair, Band 3
— [#145](https://github.com/ludo-lang/ludo/issues/145).)

**7.1.3 A view written through a `!` parameter derives from that parameter, or
from the constant blob.** The caller keeps what is written there, and the callee's
signature says nothing of where it came from, so any other origin is a compile
error at the write: a local, whose block ends (§7.1.2), and another parameter
alike. It is §6.5's rule for the other way out of a function. A parameter of type
`!?[]T` or `!$.graphics.TextDesc` is such a place. (Authored by repair, spec review —
[#129](https://github.com/ludo-lang/ludo/issues/129).)

**7.2** **The check is flow-insensitive and spans the function body.** A view is
dead from the first `!`-use or move of its origin that appears later in the
body, **whichever branch that use sits in**. An implementation MUST NOT make
acceptance depend on control flow. (ADR-0047 §3.)

**7.2.1 What "later" means for a loop and for a view taken again.** Textual
order is the order of the check, with three additions that make it total and
leave it free of control flow:

A loop's body also comes after itself. A view declared outside the loop that is
dead at the end of the body, or at a `continue`, is dead at the top of it; one
that is dead at a `break` is dead after the loop. A `while`'s condition belongs
to its body, and a `for`'s subject is in use for the whole of it.

A view assigned again is alive again, and derives from what it was last
assigned. Inside a block, a branch or a modifier's statement that holds only to
the end of that block: after it, a view that was dead before is dead, and one
that was alive derives from either origin.

The same reading serves §3.2's *was it moved?*. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**7.3** **The kill fires at a call site too**, where the place is handed to a
function as a `!` operand: `helper(xs!, v)` invalidates `v` at that call.
(ADR-0047 §3.)

**7.3.1 A container handed on whole is handed on for the whole expression.** The
callee runs after every argument, so the order of the arguments does not save a
view. A container is handed on whole by a `!` argument whose parameter is move-only
(§3.3), by a mutating method of a container, and by a move. In the call that
receives it, no other argument may be a view of that container or a `!` place
inside it: `g(l[0..<1], l!)` is a compile error where `g` takes a `!List`, and so
is `g(l!, l!)`. A view that is waiting while the rest of its expression is
evaluated dies the same way: the argument before a nested call that hands its
container on, the operand of an index, a value of a descriptor literal, of
`format` or of a `return` group. **A `!` argument whose parameter is a view is not
handed on whole**: it can replace elements and not storage, so
`h(a[0..<1], a!)` with `![]i32` stays legal, as §7.4 and §7.7 say. (Authored by repair, spec review —
[#129](https://github.com/ludo-lang/ludo/issues/129).)

**7.4** **There is no exclusivity rule between views.** Any number of views of
one place MAY co-exist, readable or writable; only `!` or a move on the
**origin** kills them. Many-readers-or-one-writer is the borrow checker's rule
and is not this language's. #8 deleted aliasing at the **container** level, not
the view level. The words *exclusive* and *lend* name no rule about views;
§12.2's loop lend is a statement about a `for` loop's subject, not about views
of a place. (ADR-0047 §3; ADR-0052 §3.)

**7.4.1 The origin of a view is the container its expression names.** `xs[a..<b]`
and `rocks.pos` both derive from the binding at the root of the suffix chain —
`xs` and `rocks` — because §6.12 and chapter 1 §7.10 put the mutation mark there
and nowhere else. (ADR-0052 §1, §2.)

**7.4.2 A view is never an origin.** A view of a view derives from the first
view's origin, so a mark on a view binding writes through it and kills nothing.
A view **parameter** has no origin in the body, so it stands for the caller's:
a view taken from it derives from the parameter, and §7.3 is what protects the
caller. A value that holds several candidates, such as `a or b`, derives from
each of them. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**7.4.3 A view of a value that no binding holds MUST NOT be bound or
returned**, because there is no name whose mark could end it. Binding
`make()[0..<2]` is a compile error, and binding `make()` first is the repair.
Read or passed on in the same expression, it is legal. (Authored by repair,
Band 3 — [#145](https://github.com/ludo-lang/ludo/issues/145).)

**7.5 The edge chains through a container.** **A container constructed from a
place derives from it, and the same mark kills it.** (ADR-0047 §4.)

```ludo
l := List.from(scratch!, ...)
scratch!.reset()
l!.push(e)                  -- error: l derives from scratch, killed above
```

**7.6** **A writable view kills views of disjoint parts of the same origin, and
no disjointness of any kind is reasoned about.** §7.1 is unchanged and
unextended; the part a view covers is never compared with the part another view
covers. This holds in both dimensions a view narrows along:

- **Ranges.** `xs![0..<k]` kills a bound view of `xs[k..<n]`, overlapping or
  not. **No range reasoning is required or permitted.**
- **Columns.** `rocks!.vel` kills a bound view of `rocks.pos`. **Distinct
  columns are not distinct places**, and column identifiers are never compared.

([#101](https://github.com/ludo-lang/ludo/issues/101); ADR-0052 §2.)

**7.7** Consequently **two disjoint writable windows into one origin cannot be
bound simultaneously** — two ranges of one buffer, or two columns of one pool.
This is a stated cost, not an oversight. The unbound form is
unaffected: `integrate_live(field!.pos, field.vel, field.live, dt)` binds
nothing, so §7.4 governs and nothing dies.
([#101](https://github.com/ludo-lang/ludo/issues/101); ADR-0052 §5.)

**7.7.1 The capability is deliberately not specified, and §7.6 is not the way
it would arrive.** No range or column reasoning will be added to §7.6 to buy it;
that is the analysis §7.8 exists to refuse. Should a later effort buy it, the
admissible shape is a **split call that derives both views from one use of the
origin** — `head, tail := xs!.split_at(k)`, and the column analogue — which fits
§7.1 unamended and keeps the kill visible in the caller's own text. The
capability is parked at [#102](https://github.com/ludo-lang/ludo/issues/102)
with no mechanism chosen; nothing in this specification presses on it.

**7.8 What §7 is not.** It tracks a *derived-from* edge between two locals in
one body. Recorded as a closed list so it is not read as a borrow checker
arriving by instalments: **no lifetimes** (nothing annotated, named, quantified
or inferred), **no regions**, **no shared/exclusive distinction** (§7.4),
**no disjointness analysis** in any dimension (§7.6), and **the check never
crosses a function boundary** — every kill is a mark in the body being compiled.
It is the move check's shape (§3.2). (ADR-0047 §6; ADR-0052 §7.)

---

## 8. Layout

**8.1 Layout belongs to the container, not the type.** A `struct` declaration is
**layout-agnostic**: the same `Entity` is usable packed in one pool and columnar
in another, and no declaration selects between them. (#25 §1.)

**8.2 Declaration order is guaranteed and padding is C-compatible, always.** An
implementation MUST NOT reorder fields, and **there is no `#repr` attribute**.
**Every ludo struct is therefore C-ABI-compatible by construction.** (#25 §2.)

**8.2.1** The **named cost** is that a program orders its own fields, and a bad
order silently wastes memory. (#25 §2.)

**8.2.2** #25 §2's mitigation — *the compiler reports the padding and a better
order as a diagnostic* — is **not mandated by this specification**. A
spec-owned diagnostic is an error or it does not exist, and this one is not an
error, so it is **vendor-space**: an implementation MAY emit it, MUST NOT make
it the sole reason a program fails to compile, and no program's acceptance
depends on it. (ADR-0023 §1, §2, which is later than #25 and general; the
padding rule itself, §8.2, is untouched. Recorded in
[`coverage/03-memory.md`](coverage/03-memory.md) §3.)

**8.3 `#align(n)` is the one layout attribute, and it is type-level.** It marks
a type (chapter 1 §12.2). **There is no field-level `#align`** (chapter 1 §12.3)
and **there is no `#packed`**: a byte-exact external format is a serialisation
problem served by explicit reads and writes over a byte view, and packing buys
unaligned field access. A real C header that forces a packed struct is #29's
problem at the boundary, not a representation the language carries. (#25 §3;
ADR-0024 §6 and ADR-0029 §7 for the field-level decline.)

**8.3.1** `n` MUST be a const expression under chapter 2 §15.2's floor, MUST be
a power of two, and **MUST NOT be less than the type's natural alignment** — an
`#align` that reduced alignment would be `#packed` under another name, which
§8.3 refuses. A violation is a compile error naming the type and the value. The
rule is **authored by this chapter** — see §19.2.

**8.4 There are no bit fields.** Packing flags into a `u32` is expressible with
`distinct` plus accessor functions, where the shifts are visible code rather
than a layout rule. **Named cost: a program writes the shifts.** (#25 §4.)

**8.5 Sum-type layout is fully specified.** A sum type is laid out as **the tag
followed by the payload**; the tag is **the smallest integer type that holds the
variant count**; the type's alignment is **the maximum of its variants'**.
**There is no niche optimisation**, and an implementation MUST NOT introduce
one. (#25 §10.)

**8.5.1** Consequently **`?T` always costs a tag**, and **any type's size is
computable from its declaration alone**. A niche rule would make the size of
`?T` depend on facts about `T` invisible where `?T` is written, and §8.2 has
made every struct C-visible, so that invisibility would propagate to #29's
boundary. A niche rule is additive later if measurement justifies it and is
**not addable once C code depends on a size**. (#25 §10.)

**8.5.2** `?T` (chapter 2 §9.2) and `T rescue E` (chapter 2 §10.1) are sum types
and are laid out by §8.5. (#25 §10, which names #9's, #10's and #11's sum types
as one mechanism.)

**8.5.3** **The payloads of a sum type all begin at one offset**: the tag's size,
rounded up to the largest alignment that any of the payloads has. A payload of
several values is laid out from there as a struct of them would be. So an enum of a
`u8` payload and an `i64` one has both at offset 8, and reading a payload needs no
look at the tag. (Authored by repair, [#262](https://github.com/ludo-lang/ludo/issues/262).)

**8.6** **All of §8.1–§8.5 is C-ABI-visible.** This chapter fixes the layout;
the **boundary** — calling convention, view and string marshalling, the packed
-header escape, and how a sum type's always-present tag appears to C — is #29's.
(#25 §2, the hand-off.)

---

## 9. Allocators

**9.1** **An allocator is an ordinary `struct` whose fields are non-capturing
function pointers.** The language core knows nothing special about it: it is not
a compiler-known type, not an interface with a blessed rule, and not a boxed
existential. Because a struct is a value it can be exchanged while the program
runs, which is what makes #8 §7's swap-in checker allocator ordinary
polymorphism rather than a build mode. (ADR-0042 §1; #8 §7; chapter 2 §6.3,
which forbids the existential.)

**9.2 Three operations, and `free` is not one of them.**

```
Allocator {
  alloc(size: usize, align: usize) -> ?[]u8
  grow(old: []u8, size: usize)     -> ?[]u8
  reset()
}
```

(ADR-0042 §2.)

**9.3** **Alignment is a parameter, not an attribute.** A container of a
16-byte-aligned type asks for 16 at the call rather than hoping a type attribute
reached the allocation site. (ADR-0042 §2; ADR-0016 §1, which mandates specified
alignment for the blessed math set.)

**9.4** **There is no per-allocation `free` in the safe layer.** Release is
`reset()`, all at once. This is what makes #8 §8's *double-free is structurally
prevented* true rather than aspirational. A container that must release one old
buffer does so **inside `unsafe`** (§16), which is #8 §6's stated shape: the
guarantee survives for every program that is not itself writing a container.
(ADR-0042 §2.)

**9.5** **`grow` is allowed to fail, and a failing `grow` means the caller
copies.** An arena implements it as *extend if last, else fail*. It exists
because growth would otherwise be quadratic. (ADR-0042 §2.)

**9.6 Exhaustion is a value, not a fault.** `alloc` and `grow` return `?[]u8`,
and allocation failure is handled at the call site, never a chapter 5 fault.
**There is one nominal `OutOfMemory` error.** The deciding case is the
fixed-capacity pool: *the spawner hit the cap* is a design condition a game
handles, and making a deliberate limit a crash is not available. **Narrowed by
§11.10**: in a `persist` initialiser, and only there, exhaustion is a fault —
the position has no call site at which to handle it. (ADR-0042 §3;
ADR-0048 §7.)

**9.6.1** The mandated facade error sets absorb `OutOfMemory` — chapter 6's,
recorded here because ADR-0042 §3 is the clause that adds the variant.
(ADR-0042 §3.)

**9.6.2** **Not every allocating call is fallible**: allocation-failure policy
belongs to the allocator, not the language (chapter 2 §10.17). A
general-purpose allocator MAY abort on exhaustion, which is a bug
(chapter 2 §8.3). (#10 Q4.)

**9.6.3** **`OutOfMemory` is an error set of one value**, and the prelude names
it. A signature writes it after `rescue`; only an allocating call makes one, and
there is no expression that does. Where the error set of a call is `OutOfMemory`,
§9.6.1 adds nothing to it. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**9.7 Two types, because one of them must not escape.**

- **`Allocator`** is **storable**: it lives in a struct field, is captured by a
  container, and persists.
- **`Scratch`** is **transient and non-escaping**, under exactly §6's view rule:
  never stored in a struct, never in `persist`, never captured, never outliving
  the call. A **local binding is a legal `Scratch` position**, by the same
  clarification §6.4 makes for views.

This is a restriction on **positions**, not an analysis of lifetimes: no
regions, no borrow checker. (ADR-0042 §4, as clarified by ADR-0047 §2 and §10.)

**9.7.1** **What `Scratch` allocated ends with the call, and the checks follow
from that.** A container made from `scratch!` is derived from `scratch` as a view
is from its place (§7.1):

- it is held by a local, lent, or passed as a `!` argument or a view;
- it **MUST NOT** be assigned into another place, stored in an aggregate, pushed
  into a container or passed by value. Each is a compile error, because the
  callee or the place could keep it;
- a function returns one **only where its `Scratch` is the receiver**, the first
  parameter, which is §6.5's rule.

**Stated cost**: a later `scratch!` is a mark on the origin, so it ends the
containers made before it (§7.1). A frame that needs two at once makes the second
one something else. Lifting this needs a rule that allocating does not disturb
what was allocated, and no clause has one. (Authored by repair, Band 6 —
[#148](https://github.com/ludo-lang/ludo/issues/148).)

**9.8** **`List[T]` keeps one type parameter.** The allocator kind is inferred
from the constructor and carried invisibly; the type is **not** respelled
`List[T, A]`. Escaping-ness rides the same rail as #15's move-only inference
(§3.3) and has no marker. (ADR-0042 §5.)

**9.9** The frame entry's second parameter is `scratch: !Scratch`, and the `!`
is required because allocation mutates the arena. The entry's shape is
**chapter 5's** (chapter 1 §5.11); recorded here because ADR-0042 §6 is the
clause that adds it. (ADR-0042 §6.)

**9.10** **The allocator implementations this specification mandates are
runner-owned**: their code lives outside the reloadable image, which is what
lets a container backed by one appear in a `persist` declaration. **A `persist`
container backed by a user-written allocator is rejected**, and the diagnostic
names the offending field path. The `persist` reachability rule itself is
chapter 5's (#17 §3). (ADR-0042 §7.)

**9.11** **`Allocator` and `Scratch` are core prelude types, not a sixth
facade.** There is no tier beneath memory and no backend to delegate to, and
core conformance is headless, so the allocator must exist where no backend does.
(ADR-0042 §8.)

**9.12** **The general-purpose allocator is spelled `heap`, not `$.mem.heap`**,
and **`heap` is legal only in a `persist` initialiser, in the entry file**. A
globally reachable heap would defeat §1.6 outright. (ADR-0042 §8.)

**9.13 What is mandated, and what is merely blessed.** **Mandated**: the
`Allocator` and `Scratch` types, the frame arena handed to the entry, and one
general-purpose `heap`. **Blessed but unmandated**, on ADR-0032's treatment —
ours, own repo, blessed by reference: the **AoS struct pool**, the **columnar
SoA pool** (§10.4) and the **checker allocator**. Nothing in the mandated
surface names them. (ADR-0042 §9; #8 §7.)

---

## 10. Handles and pools

**10.1** **A lasting link is a generational handle into a pool.** A handle to a
released object is caught when it is used; it can never produce a bad
dereference in the safe layer. (#8 §1, §3.)

**10.2** **A stale handle reads as absence, not as a bug.** `pool.get(h)` yields
`?Entity`, and only an `unsafe` dereference of a dead handle is a bug.
(#9; #25 §6; chapter 2 §8.4, §9.7.)

**10.3** **`Handle[T]`** is the type of a handle to a `T` in a pool. It is a
prelude generic type; it is **opaque** — it carries equality and comparison and
no arithmetic, exactly as a `distinct` type does (chapter 2 §3.1) — and it is
**copyable plain data**, so it may be stored in a struct, in a `persist`
declaration and in a container. The spelling is **authored by this chapter** —
see §19.1.

**10.4 The two blessed pools** (unmandated, §9.13):

- an **AoS struct pool** — fixed capacity, acquire and release, an `active`
  flag, **handle = slot**;
- a **columnar SoA pool** — **handle = row**, with batch operations over a whole
  column.

(#8 §7.)

**10.5 The SoA transform is compiler-derived and cannot be hand-written.**
Satisfaction is a **derived constraint** computed by the compiler, never
declared, and satisfiable by generic bodies checked once against it. A
hand-written column split would be a second place to update when a field is
added. This joins the narrow privileged-compiler-knowledge class (#15 Q18's
derived `Eq`/`Hash`/`Clone`, chapter 2 §6.6). (#25 §1.)

**10.6 A column is named by derived field access.** For `rocks: Pool[Entity]`
with `pos: Vec2` on `Entity`, **`rocks.pos` is the `[]Vec2` column**. The
derivation is **total and mechanical** — every field of `T`, no exceptions, no
opt-out. **Named cost: `rocks.pos` is a `[]Vec2` while `e.pos` is a `Vec2`** —
one spelling at two types, disambiguated by whether the receiver is a pool.
**A writable column is `rocks!.pos`**: the field is a suffix like any other, so
chapter 1 §7.10's rule fixes the spelling without a new clause, and `rocks.pos!`
is the error §6.12 already names. (#25 §7; ADR-0052 §1.)

**10.7 The SoA split is exactly one level deep — one column per top-level
field.** `pos.x` alone is not a column. This is what makes every column a
genuine `[]T` with **no striding anywhere**, which is in turn what makes §6.1's
universal boundary true. **Named cost: scalar columns require flattening the
struct by hand**, which is a choice made at the declaration a program already
writes. (#25 §5.)

**10.8 Single-element access on a columnar pool materialises a copy.** There is
no `Entity` in memory to point at, so `get` copies, a single-element write is a
whole-value `pool!.set(h, e)`, and **true in-place mutation exists only through
columns**. A synthesised in-place `!Entity` lend that scattered writes back at
scope exit is rejected: it is the invisible non-local control flow #8 deleted
destructors for. **The difference between the two pools shows up as cost, never
as semantics**, and the cost is stated: *a random-access read-modify-write loop
over an SoA pool is slower than over an AoS pool*. **This sentence is what
decides §12.2.2**: the writable loop form is refused on *both* pool kinds, so
that switching a pool from AoS to columnar stays a one-line change. Choosing the pool to match
the access pattern is the decision the two pools exist to allow. (#25 §6.)

**10.9 A columnar pool requires every field of its element type to be copyable
plain data.** This is a compiler-checked derived constraint; violating it is a
compile error naming the offending field and pointing at the AoS pool. A column
of containers would make §10.8's materialising `get` either a deep clone or a
**move out of the pool** — a destructive read. **Named cost: an entity owning a
`List` cannot go in a columnar pool.** (#25 §8; #15 Q14 for move-on-assignment.)

**10.10 Distinct columns are not distinct places.** The origin of a column is
the **pool**, so `rocks!.vel` kills a bound view of `rocks.pos` — §7.6, in the
field dimension, with no clause of its own. **The canonical batch op stays
legal** because it binds nothing:

```ludo
integrate_live(field!.pos, field.vel, field.live, dt)   -- legal, §7.4
p := rocks.pos
integrate(rocks!.vel, dt)                               -- kills p, §7.6
```

**Named cost: a column cannot be bound across a write to another column of the
same pool** (§7.7, filed as
[#102](https://github.com/ludo-lang/ludo/issues/102)). This reverses #25 §9,
which made columns distinct places; that rule was stated over `rocks.pos!`,
which §6.12 and chapter 1 §7.10a make a compile error, and its
*borrow-checker-result-without-a-borrow-checker* claim is withdrawn with it
(§7.8). ([#103](https://github.com/ludo-lang/ludo/issues/103); ADR-0052 §1, §2,
§3.)

---

## 11. Dynamic containers

**11.1** `List[T]` and `Map[K, V]` are library generics (§4.3), and **a `List`
captures its allocator at construction** — not passed per call — which is what
keeps `list!.push(e)` argument-free in a loop body and puts the allocator choice
in the signature radius at exactly one point. **The call is argument-free, not
ceremony-free**: it is fallible by §11.6. (#15; ADR-0042 §5; ADR-0048 §3.)

**11.2** Containers move on assignment (§3.1), duplicate through
`clone(allocator)` (§3.4), iterate by §12, and compare by §13.1.

**11.3 The mandated dynamic container set is exactly `List[T]` and
`Map[K, V]`.** A type is mandated **when it cannot be built in the safe layer
out of what is already mandated**; ties break on **silence**, meaning a type
ships when a hand-rolled version fails in a way no compile error catches. `List`
and `Map` pass the test because each needs an allocator and each needs the
single-buffer release that §11.12 confines to `unsafe`. (ADR-0048 §1, §2.)

**11.4** **The view/growth seam is settled outside this section.** *Is
`v := xs.items()` legal, and what happens across a `push`* is answered in full
by §6.4 and §7.1. (ADR-0047 §9; ADR-0048 preamble.)

**11.5** **A ring buffer is blessed but unmandated, and no `Set[K]` ships.** A
ring buffer fails §11.3's test — it is `[N]T` plus a head index and a count —
and is blessed on the tie-breaker, since wrap arithmetic and the
full-versus-empty ambiguity produce silently wrong data rather than a
diagnostic. A set is expressible over `Map[K, bool]` with no `unsafe`, so it
fails the test and does not ship; a program needing set semantics distinguishes
*present but `false`* from *absent* with a `distinct` wrapper (chapter 2 §11).
(ADR-0048 §2.)

**11.6** **Every allocating call is fallible.** `push`, `insert`,
`clone(allocator)` and `List.from` each return a value that may be
`OutOfMemory` (§9.6), handled or propagated at the call site by chapter 2
§10.1's `rescue`:

```ludo
for e in spawns do
  xs!.push(e) rescue return
end
```

There is no infallible pre-reserved path and no per-call exception. The one
carve-out is by **position**, not by call, and is §11.10. (ADR-0048 §3, §6.)

**11.7** **`reserve(n)` reserves room for `n` elements *beyond* `len`**, is
**idempotent**, and is a no-op when already satisfied. It exists for **timing**,
not for failure: a program that must not allocate mid-frame pre-sizes at load.
It is itself fallible by §11.6. (ADR-0048 §4.)

**11.8** **There is no `capacity()`.** A container's growth policy is not
observable, so no program can branch on it and thereby freeze it. A program
asking *will this push allocate?* answers it by having reserved (§11.7); a
program measuring allocation uses a **checker allocator** (ADR-0042 §9), which
counts allocations across a frame rather than slots in one container. `len` is
unaffected and remains the loop bound (§6.1). (ADR-0048 §4.)

**11.9** **`Map` is symmetric with `List`** on every clause of this section,
`reserve` included. `reserve(n)` on a `Map` promises room for `n` further
entries without reallocating, which a hash map keeps by sizing for its load
factor. (ADR-0048 §5.)

**11.10** **Allocation failure in a `persist` initialiser is a fault, not a
value.** A `persist` declaration is not inside a function (#17 §2, #26), so none
of chapter 2 §10's three exits exists: there is no `return` to `rescue` into, no
signature on which to declare an error set, and the remaining exit — a fallback
value — is available and is a trap, because a zero-capacity container allocates
nothing, so `rescue World.empty()` compiles, the program **starts**, and it runs
against an empty world. The fault report names the declaration (chapter 5).
This is the sole exception to §11.6, it is scoped by **position** exactly as
ADR-0042 §8 scopes `heap`, and it does not reach a running program: exhaustion
during a frame remains a value everywhere. (ADR-0048 §7; narrowing ADR-0042 §3.)

**11.11** **`rescue` on a fallible container call is local, and `OutOfMemory` is
not viral.** A function containing a `push` declares no error set; only a
function that chooses to propagate writes `rescue OutOfMemory` in its signature.
No error set implicitly absorbs the variant. (ADR-0048 §8; #10.)

**11.12** **The mandated container implementations are runner-owned**, living
outside the reloadable image alongside the allocator implementations, which is
what keeps a `persist` declaration holding a container clear of #17 §3's
transitive function-pointer check. Their single-buffer release on growth sits
inside `unsafe`, which the safe layer has no spelling for; abandonment instead
of release is free for an arena and a per-reload leak on the mandated `heap`.
(ADR-0048 §9; ADR-0042 §2, §7.)

**11.13** **`List` removal is two operations under two names.** `remove(i) -> T`
**shifts and preserves order**, O(n); `swap_remove(i) -> T` **moves the last
element into the hole**, O(1), and **reorders**. Both ship, and the reordering
is named at the call site rather than left to a reader of the callee: a single
`remove` that reorders is invisible exactly where it matters, in a list another
index points into. (ADR-0050 §1.)

**11.13.1** **`pop() -> ?T`** removes the last element. It yields `?T` and not
`T` because an empty list is an ordinary state, not a program error (§11.13.3).
(ADR-0050 §1.)

**11.13.2** **Removal returns the removed element**, and `Map` removal is
`remove(k) -> ?V`. Containers move on assignment (#15), so a removal returning
nothing would destroy a value the caller may have wanted, and the workaround —
read, then remove — copies where the removal could have moved. The `?` on the
`Map` form is §13.7's legitimate absence, a missing key, and not §11.13.3's
program error. (ADR-0050 §3.)

**11.13.3** **Removal at an out-of-range index is a fault**, matching indexing.
An index at or past `len` names a slot that does not exist and admits no
sensible reading; returning `?T` there invites a caller to swallow a bug.
(ADR-0050 §4.)

**11.13.4** **`Map` removal tombstones the entry, and tombstones are compacted
on the next growth or `reserve`.** §13.6's insertion order is unaffected and
does not move. The cost is unobservable by construction: §11.8 withholds
`capacity()`, so no program can distinguish a live slot from a dead one, branch
on it, or come to depend on a compaction schedule. **`len` counts live entries
only.** **Named cost: a delete-heavy `Map` that never grows holds its slots for
the life of the map.** (ADR-0050 §2.)

**11.13.5** **`truncate(n)` cuts a `List` to its first `n` elements and returns
`()`.** `n > len` is a **no-op**: `truncate` is a bound — *make `len` at most
`n`* — not an index, so §11.13.3 does not carry, and `n == len` MUST be legal
because it is where §11.13.7's compaction loop lands when nothing was culled.
**The buffer survives**, which is the clause's purpose: §11.8 withholds
`capacity()`, so this is the only mandated call that drops elements while
keeping the allocation, and `truncate(0)` at the top of a frame is what lets a
`persist` draw list allocate once at cold start and never again. It returns `()`
rather than the dropped tail — which would need a second `List` and make a
bookkeeping call fallible under §11.6 — and rather than a count, which is `len`
before minus `n` (§11.8's reasoning: no second way to learn one fact).
**There is no `clear()`**; `truncate(0)` is the same meaning and chapter 1
§7.10a admits one spelling per meaning. (ADR-0050 §11, §12.)

**11.13.6** **Removal kills outstanding views by §7.1 and creates no new rule.**
Every removal takes its receiver with `!`, so the existing mark-kills-views
clause already fires. This is stated rather than left implicit because
§11.13.7's index boundary is different and a reader needs the line drawn.
(ADR-0050 §5.)

**11.13.7** **A held index is not protected, and this is a documented
consequence rather than a hazard the language addresses.** `swap_remove`
relocates a live element to a new index, invalidating an index a program holds —
and an index is not a view, derives from nothing, and has nothing to kill it.
Making indices trackable means making them linear, a type discipline imported
for one method; a generational-handle container is blessed-unmandated (§11.5),
not mandated. The mitigation that ships is §11.13's naming. (ADR-0050 §5.)

**11.13.8** **There is no `retain`, no `swap(i, j)` and no capacity
constructor.** `retain(pred)` is **deferred, not rejected**: chapter 2 §7.2
makes closures a stated non-goal, so a predicate needing frame state must take
§7.4's interface-bounded form, and §12.5's interface declaration form does not
exist ([#100](https://github.com/ludo-lang/ludo/issues/100)), which withholds
the spelling of the answer and not the question — carried as
[#110](https://github.com/ludo-lang/ludo/issues/110). Nothing is blocked
meanwhile — §12.2.1's range loop is the sanctioned cull. `swap(i, j)` is
unnecessary: plain-struct elements copy on assignment, so a stable cull packs
survivors forward with an ordinary assignment and cuts the tail with
`truncate`. `List.with_capacity` would be a second sizing spelling against
§11.7's `reserve`. (ADR-0050 §7, §12.)

**11.13.9** **The mandated set has no front-drop and no FIFO.** A
length-capped buffer keeps its **oldest** entries, which is the wrong end for a
trail; the ring buffer that answers it is blessed-unmandated (§11.5) and so
cannot be relied on by a portable program. Recorded as a stated absence rather
than a gap: set membership was closed deliberately by ADR-0048 §2 and is not
re-opened here. ([#108](https://github.com/ludo-lang/ludo/issues/108);
ADR-0050 §12.)

---

## 12. Iteration

**12.1** **There is one iteration construct**: `for x in xs` and `for k, v in m`
over every aggregate (chapter 1 §6.10), via a **nominal `Iter[T]` constraint
with static dispatch and monomorphisation**. There is no iterator boxing and no
`dyn` (chapter 2 §6.3). **A user type can satisfy `Iter[T]`.** (#15 Q6, Q19.)

**12.2** **`for x in xs` binds a copy; `for x in xs!` binds a writable view per
element.** The mark is **postfix on the loop subject**, because the subject is
an ordinary expression and chapter 1 §7.10 puts the mark on the root binding
with the suffix chain — here empty — following it; the shape is
`format(buf!, ...)`'s, not a construct of its own, and §7.10 needs no carve-out
to reach it. **The mark fires once, at loop entry**, not per iteration: the
subject is evaluated once, so §7.1's kill is a single event and the loop does
not invalidate the element view it just bound. The loop's lend is **exclusive
for its duration**, so **structural mutation of the aggregate during iteration
is a compile error** — iterator invalidation is deleted rather than documented.
**Removal falls under this clause**: it is structural mutation, and the clause
takes no carve-out for it. (#15 Q19 — whose `!xs` predates the mark rule and is
respelled here, [#107](https://github.com/ludo-lang/ludo/issues/107); chapter 1
§7.10; ADR-0050 §6.)

**12.2.0 What counts as structural mutation.** Inside a loop over an array or a
`List` named by its subject: a method that adds or removes an element, passing
the container as a `!` argument whose type is move-only (§3.3), moving it, and
assigning over it. Writing one element is not structural and stays legal. The
subject may be a field, `for x in bag.items`; the lent container is then the
root binding, as in §7.4.1. This holds in both loop forms. A loop whose subject
is a view lends nothing, and there §7.1 and §7.2.1 give the answer instead.
(Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**12.2.1** **The sanctioned cull iterates a range, not the container**, so
§12.2 costs nothing:

```ludo
for i in rocks.len>..0 do
  rocks!.swap_remove(i) if rocks[i].hp <= 0
end
```

The loop's subject is a `RevRange` (chapter 1 §7.7.1), so **no lend on `rocks`
exists** and §12.2 has nothing to fire on. **Descending is the correctness
condition, not a style**: `swap_remove(i)` moves the last element into slot `i`,
which an ascending cursor has not yet reached and therefore silently skips —
the failure class chapter 1 §13.9.1 charges `>..` against. The
order-preserving form packs survivors forward and cuts the tail with
§11.13.5's `truncate`. (ADR-0050 §6, §7.)

**12.2.2 `for x in xs!` requires the aggregate to hold its elements as places,
and a pool does not — on either kind.** ([#114](https://github.com/ludo-lang/ludo/issues/114).)
The writable form binds a view per element, and **a view derives from a place**
— §7.1 defines a view's whole life in terms of the place it comes from, so
where there is no place there is no view. An aggregate that **materialises an element on access rather than
exposing one** has no such place, so `for x in xs!` over it is a **compile
error**, naming the aggregate's kind and pointing at the form that does the job.
**The pool is the only aggregate in this language that falls under the rule
today**; it is stated over the property rather than over the pool so that a later
aggregate with the same shape inherits it rather than reopening this question.

**The read form is untouched.** `for x in rocks` is legal on both pools and
remains the whole of what ADR-0052 §4 means by *`pool.each()` is `for x in pool`
with more words*.

**The rule binds the AoS pool too, and that is the decision rather than a
side-effect.** On an AoS pool an `Entity` does exist in memory, so the form
*could* be supported. It is refused because **§10.8 promises that the difference
between the two pools shows up as cost, never as semantics** — and a form that
compiles over one kind and not the other makes the pool kind a semantic choice.
The pool kind is precisely what a program is meant to change when profiling says
to; **that swap must never be a source edit beyond the declaration.** Allowing
the form on AoS would buy one loop spelling and sell the property the two pools
exist to provide.

**The alternative was rejected on §10.8's own ground.** Binding a copy per
element and requiring a `set` to write it back is the synthesised scatter-back
§10.8 refuses, moved from the compiler into the loop, and it would make `!` mean
*writable view* on a `List` and *copy you must remember to store* on a pool. A
mark that means two things by receiver type is unreadable to a beginner and
invisible to an agent, which is #5 criterion 4's veto.

**12.2.3 The replacement is one idiom on both kinds, and it is already
specified.** Read-modify-write over a pool is `get` / rebuild / `set`, over the
handles the program itself holds — `[]Handle[Entity]` is the shape chapter 2
§14.2 already writes:

```ludo
for h in live do                        -- live: []Handle[Entity]
  if e := rocks.get(h) then             -- ?Entity, §10.2; chapter 2 §9.8
    rocks!.set(h, damaged(e, dmg))      -- whole-value write, §10.8
  end
end
```

and the **columnar pool keeps its fast path through columns** (§10.10), which is
the form §10.8 already calls *true in-place mutation*. **The cost §10.8 states
survives this clause rather than being flattened by it**: the same source over an
SoA pool touches every column and over an AoS pool touches one struct, which is
the difference the two pools exist to express. Nothing above authors a pool
surface — the pools are blessed, not mandated (§9.13), so `get`, `set` and how a
program enumerates its handles belong to their own repository. What this chapter
fixes is only that the writable loop form is **not** among them.

**12.3** **Index iteration is `for i in 0..<n`**, and there is no inclusive
range operator: with 0-based indexing `0..<xs.len` is the always-correct shape
while `0..=xs.len` would be out of bounds, and that bug simply has no spelling.
**Ranges are ordinary `Iter[int]` values, not grammar.** (#15 Q24; chapter 1
§7.7.)

**12.3.1** **A range yields the integer type of its bounds.** `int` in this
chapter and in chapter 1 §7.7.2 stands for that type, as chapter 2 §2.1 names
no type `int`. The two bounds MUST have one integer type, and a literal bound
takes the other's, so `0..<xs.len` yields `usize`. In a slice both take `usize`
(§6.11.1). A range whose end is not past its start yields nothing, in either
direction. (Authored by repair, Band 3 —
[#145](https://github.com/ludo-lang/ludo/issues/145).)

**12.4** **`for i, x in xs.pairs()`** is the index-and-value form, using §14's
multiple returns in the loop binding. (#15 Q19.)

**12.4.1** **It is a loop over `xs` that also gives the index**, over an array, a view
or a `List`. `i` is a `usize` that counts from 0, in a slice too, and is not
writable. `x` is what `for x in xs` binds: a copy, or with `for i, x in xs!.pairs()`
the writable view of §12.2. The loop lends `xs` as §12.2.0 says, so writing one
element stays legal and structural mutation does not. The two names are both
required, and `_` discards one. (Authored by repair —
[#296](https://github.com/ludo-lang/ludo/issues/296).)

**12.5** `Iter[T]` and §13.2's `Key` are **interfaces**, and **the interface
declaration form does not yet exist** (chapter 2 §6.2.1,
[#100](https://github.com/ludo-lang/ludo/issues/100)). The constraint's
*meaning* is fixed here; its *spelling* is inherited from that gap, not created
by it.

**12.5.1** **`Range` and `RevRange` satisfy `Iter[int]` by blessed
conformance** — the spec states it and no user-writable declaration is involved,
the move chapter 1 §9.6 already makes for a `fn` pointer satisfying a
single-function interface. Consequently §12.2.1's cull does **not** wait on
#100. (Chapter 1 §7.7.2; ADR-0050 §9.)

---

## 13. Equality, keys, hashing and cloning

**13.1** **`==` is structural and elementwise wherever the elements support
it** — structs, arrays, `List`, `Map`. There is **one rule and no `==`-versus
-`.equals` split**. The `O(n)` is visible from the type, and **a `Map`
comparison ignores insertion order**. (#15 Q17.)

**13.2** **Map key types are restricted by a `Key` constraint** (equality and
hash), satisfied by integers, strings, `distinct` types, and structs of keys.
**Floats are excluded**, because NaN breaks the equality law and the failure is
silent. (#15 Q5.)

**13.3** **`Eq`, `Hash` and `Clone` are structurally derived by the compiler and
cannot be hand-written.** This is a narrow, named exception to chapter 2 §6.2's
explicit nominal satisfaction, and it is **not** the accidental structural
satisfaction #11 rejected: these three are language-known and fixed, not
user-declared shapes an unrelated type might match by coincidence. The
justification is #5's criterion 5: a hash inconsistent with equality is
unattributable corruption that surfaces frames later in unrelated code.
(#15 Q18.)

**13.4** **Custom hashing goes through a `distinct` wrapper** whose fields
define the behaviour, with normalisation as a visible, greppable call at the
boundary. (#15 Q18; chapter 2 §3.1.)

**13.5** **Derived `Clone` clones container fields recursively**, so `clone`
takes an allocator and stays off the implicit path. (#15 Q18; §3.4.)

**13.6** **Map iteration order is insertion order**, specified rather than left
open: unspecified order is a silent-bug generator for replay and lockstep
determinism. **Named cost: a slightly fatter map.** (#15 Q12.)

**13.7** A missing key reads as `?V`, there is **no panicking indexing
variant**, and `has(k) -> bool` exists **on containers only** (chapter 2 §9.7;
#9). The signatures live on §11.3's unspecified set.

---

## 14. Multiple returns

**14.1** **Fixed-arity multiple returns are kept, destructured at the call site,
and there is no first-class tuple.** A returned group **cannot be stored, nested
or passed on**. (#15 Q7.)

**14.2** **The returned group has no type.** Return arity is grammar, there is
no `(int, int)` to name, and **a multi-return call is legal only in a
destructuring binding or a `return` tail**. This is what keeps multiple returns
off §4.1's aggregate list. (#15 Q7; chapter 1 §5.10, §6.3, §6.6.)

**14.3** **Destructuring MUST be total**, and `_` is the one greppable discard
(chapter 1 §6.3). With must-use (§15.3) this means **no returned value is
silently dropped**. (#15 Q7.)

**14.4** **Multiple returns are never the error channel** (chapter 2 §10.2).
#10's rejection was of that one *use*, not of the mechanism. (#15 Q7.)

**14.5** Chapter 1 §5.10 routes this restriction to *chapter 2*, which did not
transcribe it. #15 is **this** chapter's source, so it lands here; the routing
correction is recorded in [`coverage/03-memory.md`](coverage/03-memory.md) §3
rather than resolved silently.

---

## 15. `defer` and must-use

**15.1** **Cleanup of a non-memory resource is `defer`, written next to the
acquire** (chapter 1 §6.9). It runs at scope exit in LIFO order. **There is no
`errdefer` and there are no destructors**; undo-on-failure is written with an
explicit success flag. (#8 §5; #10 Q8, Q17; chapter 2 §10.18.)

**15.2** Destructors are rejected on locality: `}`-time control flow is exactly
the non-local behaviour the language's locality rule fights. (#8 §5.)

**15.3 must-use.** **A value of a must-use type that is not consumed is a
compile error naming it**, and discarding costs exactly one greppable token,
`_ = f()`. The check is a shallow *was this consumed?* question, **not lifetime
tracking**. (#8 §5; chapter 1 §2.2.)

**15.4** **A fallible value is must-use** (chapter 2 §10.11), and **must-use is
universal — no layer may ignore it** (chapter 2 §10.15).

**15.5** **A resource type that must be closed is must-use**, so forgetting the
`defer` is a named compile error rather than a silent leak. **Which types are
resource types is not fixed by this chapter's sources** — see §20. (#8 §5.)

---

## 16. `unsafe`

**16.1** **`unsafe do ... end` is the escape hatch, and it is per-site, loud and
greppable** (chapter 1 §6.15). An escape hatch restated at each use site beats
one that infects a dataflow. (#8 §6.)

**16.2 What `unsafe` permits**, and nothing else changes meaning inside it:

- **raw pointers**, which are a distinct, greppable type — spelled `^T`
  (chapter 1 §9.4a), non-nullable like every other type (chapter 2 §9.1.1), with
  no arithmetic and no indexing;
- **`&x`** (chapter 1 §7.10c), and **dereference `p^`** (chapter 1 §7.10b);
- **the raw-pointer casts** `^T as usize`, `usize as ^T` and `^T as ^U`
  (chapter 2 §2.9.7a), which is where offsetting lives now that the pointer
  itself does no arithmetic;
- **manual allocation and free**, including the single-buffer release §9.4
  denies the safe layer;
- **skipping a bounds check** (§1.4);
- **uninitialised memory**, which exists nowhere else in the language.

(#8 §3, §6, §8; #9, whose *uninitialised memory in `unsafe` only* clause lands
here.)

**16.2.1** **`unsafe` gates the operations, not the spelling.** The raw pointer
type is **nameable wherever a type is nameable** — a struct field, a parameter,
a return, an `extern fn` signature — and only §16.2's operations require the
block. A type name that cannot be dereferenced outside `unsafe` is inert, and
the distinctness #8 §6 asks for is carried by the sigil, which greps whether or
not a block encloses it. The rule is forced besides: a C struct with a pointer
field must be declarable at #29's boundary, and that declaration is not inside
an `unsafe do ... end`. §16.4's encapsulated container is the same shape — the
field holds `^T`, the block is around the code that dereferences it.

**16.2.2** **Writing through a pointer is `p!^ = v`.** The dereference is a
suffix (chapter 1 §7.10b) and chapter 1 §7.10 puts the mutation mark on the root
binding with the suffix chain following it, so the pointer needs no rule of its
own and gains no `!` in its type. `p^! = v` is an error by chapter 1 §7.10a,
with the same fix named: the mark belongs on the root. This keeps #11 Q3 true
without an exception — `!` is a property of the place in `unsafe` exactly as it
is everywhere else. ([#104](https://github.com/ludo-lang/ludo/issues/104);
[ADR-0053](../adr/0053-the-raw-pointer-is-a-caret-type-with-no-arithmetic-and-no-null.md) §4.)

**16.2.3** **A view's runtime representation is still not stated here**, and the
raw pointer does not change that. §8.6 hands view marshalling to #29 by name,
and §8.5.1's argument applies with full force: a representation that C depends
on cannot be un-fixed later, so this chapter does not fix one it has no call to.
`[]T` is not defined as a pointer and a length by this specification.

**16.3** **Inside `unsafe` there are no guarantees.** A use-after-free inside
`unsafe` is a bug (chapter 2 §8.3), not a checked failure.

**16.4** **`unsafe` is encapsulatable**: a veteran wraps unsafe internals behind
a safe function whose callers never see the word. This is the shape §9.4's
container release relies on. (#8 §6.)

**16.5** ~~**The raw-pointer type has no spelling.**~~ **Closed.**
[#104](https://github.com/ludo-lang/ludo/issues/104) resolved and the type is
`^T`, authored at chapter 1 §9.4a with its two expression forms at §7.10b and
§7.10c; chapter 1 §13.6, §13.7, §13.9.1 and §13.12 moved with it, and
[ADR-0053](../adr/0053-the-raw-pointer-is-a-caret-type-with-no-arithmetic-and-no-null.md)
records the decision. Kept in place, struck rather than deleted, because a
reader arriving from §19.3 or §20 must be able to see that the boundary moved
rather than wonder whether they are reading a stale copy.

**16.6** **Uninitialised memory still has no spelling**, and it is the last of
§16.2's five permissions with none. It is **recorded, not authored**, for the
reason §16.5 used to give: #9 makes every binding initialise at its declaration,
so a spelling for the exception is a decision against a published rule rather
than a transcription defect, and it reaches §5.7, §5.9 and chapter 5 §4.3.1
rather than staying inside this section. Filed as
[#118](https://github.com/ludo-lang/ludo/issues/118), alongside
[#116](https://github.com/ludo-lang/ludo/issues/116). See §20.

---

## 17. The guarantee table

Normative, and stated as a table because #8 §8 is the clause a conforming
implementation is measured against.

| Hazard | Safe layer | Mechanism |
|---|---|---|
| Stale or dangling reference | Cannot crash or corrupt | A handle to a released object reads as absence (§10.2) |
| Double free | Structurally prevented | No individual frees: arenas bulk-wipe, pools release by handle (§9.4) |
| A forgotten close on a resource | Compile error | must-use (§15.3, §15.5) |
| Null dereference | Cannot happen | There is no null (chapter 2 §9.1) |
| Out-of-bounds index | Cannot corrupt | Always bounds-checked; skipping requires `unsafe` (§1.4) |
| Use of a dangling view | Compile error | §7.1 |
| Use of a moved-from value | Compile error | §3.2 |
| Iterator invalidation | Compile error | §12.2 |
| Memory leak | **Detected, not prevented** | A swapped checker allocator finds it (§1.5, §1.8) |
| Anything inside `unsafe` | No guarantees | §16.3 |

(#8 §8, with the four compile-error rows added from #15 Q14, #15 Q19 and
ADR-0047 §3, which are later clauses in the same table's terms.)

---

## 18. What memory may not do

Recorded as a closed list so that a later chapter is not read as having granted
one of them by silence.

| Not in the language | Source |
|---|---|
| a tracing garbage collector | #8 |
| a borrow checker, lifetimes, regions or aliasing analysis | #8, #11 |
| a raw pointer in the safe layer | #8 §3 |
| `&x`-and-store | #8 §3 |
| a stored write-access | #8 §4 |
| a destructor or scope-based destruction | #8 §5 |
| `errdefer` | #10 Q8 |
| an ambient or context allocator | #8, #5 criterion 1 |
| a global `new`, or a container that grows implicitly | #8 |
| a per-allocation `free` in the safe layer | ADR-0042 §2 |
| a bounds check or overflow check that a build mode removes | #8 §8(a) |
| leak detection as a build mode | #8 §8(b) |
| a copyable container | #15 Q14 |
| a container as a type argument of a generic function | ADR-0060 §1 |
| a positional struct literal | #15 Q8 |
| a bare `{...}` with no expected type | #15 Q3 |
| a tuple type, or a storable multi-return group | #15 Q1, Q7 |
| a float map key | #15 Q5 |
| a hand-written `Eq`, `Hash` or `Clone` | #15 Q18 |
| an unspecified map iteration order | #15 Q12 |
| an inclusive range operator | #15 Q24 |
| a view in a struct field, in `persist`, or captured | #15 Q10 |
| a returned view with no receiver to derive from | ADR-0047 §1 |
| a `-> ![]T` return-type marker | ADR-0047 §5 |
| `name[a..<b]!` | [#101](https://github.com/ludo-lang/ludo/issues/101) |
| `rocks.pos!` — a mark on a column rather than on the pool | ch1 §7.10a; ADR-0052 §1 |
| an exclusivity rule between views | ADR-0047 §3 |
| disjointness reasoning, over ranges or over columns | ADR-0052 §2 |
| `pool.each()`, or any second iteration construct | §12.1; ADR-0052 §4 |
| field reordering, `#repr`, `#packed`, field-level `#align` | #25 §2, §3 |
| bit fields | #25 §4 |
| niche optimisation of a sum type | #25 §10 |
| a synthesised in-place lend on a columnar pool | #25 §6 |
| `for x in pool!` — the writable loop form over a pool, either kind | §12.2.2 |

---

## 19. Spellings authored by this chapter

Recorded under ADR-0044 §6: **a hole is repaired in the spec text, and an ADR is
written only for a reversal.** No entry below reverses a decision, so none takes
an ADR.

**19.1 `Handle[T]`.** #8 §1 and §3 make a generational handle the language's one
lasting link, #9 and #25 §6 fix `pool.get(h) -> ?Entity`, and chapter 2 §14.2
writes `children: []Handle[Node]` transcribing #11 Q13 — **and no source in the
corpus declares the type**. §10.3 authors it as a prelude generic type, opaque
in exactly the sense chapter 2 §3.1 already defines for `distinct` (equality and
comparison, no arithmetic), and copyable plain data so that §10.9's columnar
constraint admits a handle field, which is the one shape #8's pool model
requires. The set of pool operations that produce and consume it stays
**unmandated** (§9.13), because ADR-0042 §9 put the pools there; the *type* is
mandated because chapter 2 already spends it. **Zero cost against #24**: a
prelude identifier (chapter 1 §13.5 rule 6) applied to existing `GenericArgs`
(chapter 1 §9.8).

**19.2 `#align(n)`'s argument.** #25 §3 ships the attribute and chapter 1 §12.2
lists it, and **nothing anywhere says what `n` may be**. §8.3.1 authors the
three constraints that make the attribute mean what §8.3 says it means: a const
expression (there is no other kind of attribute argument the const-eval floor
admits), a power of two (an alignment is), and never below the natural alignment
— because an `#align` that reduced alignment *is* `#packed`, which §8.3 refuses
outright. Each is derived from a decision already taken rather than chosen here,
which is why the repair is a sentence. **Zero cost against #24**: the attribute
and its argument production already exist (chapter 1 §12.1).

**19.3 The raw-pointer type — declined here, and since decided.** #8 §6 requires
raw pointers to be *"a distinct, greppable type"* and §8's guarantee table and
§16.2 both depend on them existing, while **no source spelled the type**. This
was the second phantom the consolidation declined, and for chapter 2 §19.3's
reason exactly: a pointer type is a type-sublanguage production, which chapter 1
§13.8 charges and §13.6, §13.7 and §13.12 publish, so the repair moves a
published budget and is therefore a decision rather than a transcription defect.

**[#104](https://github.com/ludo-lang/ludo/issues/104) is now decided** and
[ADR-0053](../adr/0053-the-raw-pointer-is-a-caret-type-with-no-arithmetic-and-no-null.md)
carries it. The type is `^T`, non-nullable, with no arithmetic and no
many-pointer; the dereference is the suffix `p^` and address-of is prefix `&x`;
the grammar cost is one core operator, recorded as chapter 1 §13.9.1 crossing 3
against the failure class *the address laundered as an integer*. This chapter's
part of it is §16.2 and §16.2.1–§16.2.3 — what `unsafe` permits, that the
permission is over operations rather than over the spelling, and that a view's
representation is still #29's. **The decline recorded here stands as the record
of why the consolidation did not repair it in place**, which is the same reason
§16.6 now declines uninitialised memory.

**19.4 The fixed-array fill arm `[_] = v`.** Chapter 5 §4.3.1 mandates an
initialiser for every `persist` declaration and chapter 2 §17.6 mandates a
`TextBuf[N]` whose `bytes` field **defaults to `N` zero bytes**, while **no
source spelled a fixed-array value of `N` equal elements** and no source said
whether a short literal was legal. §5.10–§5.10.7 author the arm. **Zero cost
against #24**: `LiteralItem`'s `"[" Expr "]" "=" Expr` and `_` as a
`PrimaryExpr` both already ship, so the repair assigns meaning to a shape that
already parses and spends no terminal — unlike §19.3, which moved a published
budget and therefore went to an ADR.
([#116](https://github.com/ludo-lang/ludo/issues/116).)

---

## 20. What this chapter does not decide

Recorded so the boundary is legible, and so a later chapter is not read as
having inherited a silence.

- ~~**The raw-pointer type spelling.**~~ **Closed.** §16.5, §19.3.
  [#104](https://github.com/ludo-lang/ludo/issues/104) resolved; the type is
  `^T`, authored at chapter 1 §9.4a under
  [ADR-0053](../adr/0053-the-raw-pointer-is-a-caret-type-with-no-arithmetic-and-no-null.md).
  Struck rather than deleted, per §16.5.
- **The spelling of uninitialised memory.** §16.2, §16.6. #9's
  every-binding-initialises rule makes the exception a decision, and it reaches
  §5.7, §5.9 and chapter 5 §4.3.1.
  [#118](https://github.com/ludo-lang/ludo/issues/118).
- ~~**Whether `for x in rocks!` is legal on a columnar pool.**~~ **Closed.**
  §12.2.2, §12.2.3. [#114](https://github.com/ludo-lang/ludo/issues/114)
  resolved: it is a compile error, **on both pool kinds**, because §10.8's
  *cost, never semantics* is what a pool-kind swap rests on. Struck rather than
  deleted, per §16.5.
- **Which types are must-use resource types.** §15.5. #8 §5 names files, sockets
  and GPU handles as examples; the language declares none of them, and the
  storage surface (ADR-0026) is chapter 5's. No source fixes the set.
- **Whether a fixed-array literal may be short, and what a `[N]T` field's
  written default looks like.** §5.7 and §5.9 answer the struct half and not the
  array half. Opened by chapter 5 §4.3.1's requirement that every `persist`
  declaration carry an initialiser, and recorded at chapter 5 §13.1.
  [#116](https://github.com/ludo-lang/ludo/issues/116).
- **Binding two disjoint parts of one origin** — two ranges of a buffer, or two
  columns of a pool. §7.7, and **not decided rather than not yet decided**:
  §7.7.1 records that the capability is parked with no mechanism chosen and that
  §7.6 will not be softened to reach it.
  [#102](https://github.com/ludo-lang/ludo/issues/102).
- **The interface declaration form** that `Iter[T]` and `Key` need. §12.5;
  inherited from chapter 2 §6.2.1.
  [#100](https://github.com/ludo-lang/ludo/issues/100).
- **The C boundary.** §8.6; #29's, and it inherits a far smaller job than it was
  scoped for, because §8.2 makes C compatibility the default rather than a
  feature.
- **`persist` reachability and reload.** §9.10; chapter 5's (#17 §3).
- **The facade signatures** that take an allocator or return a view — §6.9,
  §9.6.1; chapter 6's.
- **The padding diagnostic.** §8.2.2; vendor-space under ADR-0023, and chapter 7
  owns the envelope it would ride in.
- **The blessed math types' alignment.** §9.3 records that ADR-0016 §1 depends
  on `#align`; ADR-0016 itself is assigned to no chapter
  ([#99](https://github.com/ludo-lang/ludo/issues/99)).
