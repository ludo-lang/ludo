---
status: accepted
---

> **Absorbed by [spec ch2 §9.8](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# `or` joins two optionals, and `none` is never compared

[#343](https://github.com/ludo-lang/ludo/issues/343). The first stage of nekomata in ludo,
[#314](https://github.com/ludo-lang/ludo/issues/314), met two holes in how a `?T` is handled.

"This one, or else that one, or nothing" had no short form, because `a or b` took only a `b` that is
there. Rooftops looks for the roof under either foot of its cat, and wrote a loop over the feet around
the loop over the roofs.

`x == none` is the first thing an author tries. The bootstrap answered that nothing fixes which `?T`
this is, or left the declaration unchecked. Neither says that the language does not do this.

The driving dev chose the rules below on 2026-12-30.

## 1. `a or b` takes a `?T` on the right, and gives a `?T`

```ludo
pub fn under(r: Roofs, cat: f64) -> ?usize
  roof_at(r, cat + 3.0) or roof_at(r, cat + 11.0)
end
```

It is `a` where that is there, and `b` otherwise. `b` runs only when `a` is `none`, as before. The type
of the right side decides what comes out, so `a or b or 4` is a `T`: `or` groups from the left, and
`a or b` is a `?T` that the `4` completes.

**Where `a` is a `??T` and `b` a `?T`, `b` is the type inside, and the result is a `?T`.** That program
already had this meaning, and it keeps it. A `??T` on both sides gives a `??T`. The two rules never
meet, because `??T` and `?T` are different types (ch2 §9.5).

**`none` and `some(x)` on the right are a `?T`.** `a or none` is `a`. It is of no use, and refusing it
would be a rule about one name.

## 2. `none` is never compared

`x == none` is a compile error wherever it stands, and so is every other comparison with `none` on
either side. The message names what to write: a `match`, or a binding such as
`return true unless v := x`.

This is ch2 §9.9 said at the place where an author meets it: every form that reads an absence binds
what is there.

## 3. Rejected

- **Allow `x == none` and `x != none`.** It is what people write first. After `if x != none then`, `x`
  is still a `?T`, so the next line needs the binding anyway, and the test before it was for nothing.
  It would reverse #9 on this point.
- **The message alone.** "One or the other" would keep costing a loop or a nested `match`.
- **A second operator for two optionals.** The static types already tell the two meanings apart, as
  they do for `bool`.

## 4. The cost

`a or b` no longer says by itself that the result is there. A reader has to know what `b` is. The
compiler does: a `?T` used where a `T` is needed stays an error (ch2 §9.10).

A function that only asks whether a `?T` is `none` still binds a name it does not use, or writes a
`match` with an empty arm.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended. [#9](https://github.com/ludo-lang/ludo/issues/9) gave `a or b` a `b: T` only; an
issue cannot be stamped, so its row in [`SOURCES.md`](SOURCES.md) says so.
