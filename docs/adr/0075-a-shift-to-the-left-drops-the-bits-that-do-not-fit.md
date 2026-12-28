---
status: accepted
---

> **Absorbed by [spec ch2 §8.3.1](../spec/02-types.md):** the chapter is normative; this ADR
> keeps the argument.

# A shift to the left drops the bits that do not fit

[#213](https://github.com/ludo-lang/ludo/issues/213). Chapter 1 §7.4 names `<<` and chapter 2 §8.3
makes integer overflow a bug, and no clause said whether a shift can overflow. The bootstrap faulted
on a `u32` and dropped the bits on a `u64`, by accident of how it checked. Chapter 6 §5.9.1 writes
its noise generator as `x ^= x << 13` on 32 bits, which works only if the bits are dropped.

The driving dev chose the rule below on 2026-12-28.

## 1. The rule

**`x << n` keeps the low bits of the result, as many as the type has, at every width.** For a signed
type the highest of them is its sign. No bit lost is an overflow. A constant folds by the same rule
(ch4 §12.10).

**A count that is negative, or not below the type's width, is still integer overflow**, for `<<` and
`>>` alike. Processors disagree on what such a shift gives, so any one answer would cost a check
anyway, and the count is almost always a mistake.

## 2. Why

Hashes, random generators and packed values are what a game shifts for, and they push bits out on
purpose. Under a check each of them has to mask first, as this project's `random` library did.

## 3. Rejected

- **Fault at every width**, the rule `+` and `*` have. Every generator and hash would mask before it
  shifts, and §5.9.1 would need other words.

## 4. The cost

`<<` used as a fast multiplication does not catch an overflow. `*` does, and a compiler can make the
multiplication as fast.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended.
