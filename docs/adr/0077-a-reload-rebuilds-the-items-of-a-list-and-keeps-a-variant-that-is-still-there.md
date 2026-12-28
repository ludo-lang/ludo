---
status: accepted
---

> **Absorbed by [spec ch5 §5.7.1](../spec/05-runner.md):** the chapter is normative; this ADR
> keeps the argument.

# A reload rebuilds the items of a List, and keeps a variant that is still there

[#258](https://github.com/ludo-lang/ludo/issues/258).
[#17](https://github.com/ludo-lang/ludo/issues/17) §8 says what a reload keeps of a `persist` whose
type changed. It walks structs field by field, and takes a pool or an array fresh. It names neither
`List`, enums nor optionals. The keeper compiler took all three fresh, so a new field in `Rock`
emptied the field of rocks, in the middle of the game that the reload was there to keep.

The driving dev chose the rule on 2026-12-27, after playing it, and the case in §2 on 2026-12-28.

## 1. The rule

**A `List` whose item type changed keeps its items, and each is rebuilt by the rules for a struct's
fields.** An item has no initialiser to take a new field from, so the field takes its default.

**An enum keeps its value while the variant it holds is still there**, by name and with the same
payload. **A `?T` that is `none` stays `none`**, and a value in it follows the rules for `T`.

Arrays and pools stay as they were: fresh, whole.

## 2. An item that cannot be made whole

A new field may have no default. **Then the List starts empty, and a message names the field.** The
same goes for an item whose enum field holds a variant that is gone, when that field has no default.

A field without a default means that the program always gives it a value. A zero there would be a
value that no code wrote, and the game would run on with it.

The message is owed because the loss is not visible in the edit. The mend is one word: a default.

## 3. Rejected

- **Fill the field with zeros.** Ludo has no zero value for a type (ch2 §9.3), and this would be the
  one place that makes one.
- **Refuse the save**, and keep the old code. It is the safest for the state, and it stops the
  developer at each new field until they write a default that the program does not need.
- **The initialiser's List**, instead of an empty one. Its items are the ones a new game starts with,
  and they would appear in the middle of this one.
- **Keep the items that can be made whole, and drop the others.** A field of rocks with holes in it is
  harder to understand than an empty one.
- **Rebuild an array's items too.** An array's length is part of its type, so its items often change
  meaning with it. #17 §8 decided it, and nothing in play has asked for more.

## 4. The cost

A field's default may be evaluated on a reload for items that were made long before. It is evaluated
once, and each item has a copy.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended. #17 is an issue and cannot be stamped, so `SOURCES.md` has the row.
