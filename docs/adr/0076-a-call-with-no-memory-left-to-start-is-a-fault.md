---
status: accepted
---

> **Absorbed by [spec ch5 §6.1.9](../spec/05-runner.md):** the chapter is normative; this ADR
> keeps the argument.

# A call with no memory left to start is a fault

[#259](https://github.com/ludo-lang/ludo/issues/259). A function that calls itself without an end was
the one common mistake with no answer. The interpreter overflowed its own stack and the system killed
it. Compiled code stopped, but with *out of memory* and no place, because
[spec ch5 §6.5.1](../spec/05-runner.md)'s list is closed and had nothing for it.

The driving dev approved this ticket on 2026-12-28. The kind's name and the shape of its chain are
this ADR's.

## 1. The rule

**A call that cannot start because no memory is left for it is a fault, of an eighth kind: call
depth.** Its place is the call, in the function that made it. It names the function that could not
start.

**How deep a program may go is the implementation's.** It depends on the machine, the engine and the
system's limit, and two implementations need not agree.

**The chain of this one kind leaves out its middle.** It has thousands of levels that repeat. The
report keeps both ends, and says how many calls are between them. The inner end shows which calls go
round, and the outer one what began them.

## 2. Why a fault

It passes ch5 §6.1.1's test: it is a detected bug, not a failure to expect. So it pauses the window,
and a saved fix goes on with `persist`, as for any other bug. A process that dies loses the state that
the pause exists to keep.

A deep recursion that would have ended is the same fault. The implementation cannot tell the two
apart, so the kind is named for what it saw, not for *endless recursion*.

## 3. Rejected

- **Report it as `allocation failure`.** §6.5.1 says that kind always names a `persist`, which is how
  an agent finds it.
- **A depth fixed by the spec**, so that every implementation stops alike. A low number would refuse
  programs that a desktop runs easily. A high one could not be kept in a browser, whose own stack is
  small.
- **The whole chain.** A report of 30,000 lines is no use to a person, and costs an agent its context.

## 4. The cost

A program may run on one implementation and fault on another. The report says how many calls there
were, so the difference is visible.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

No ADR is amended. The list that #18 §8 published is ch5 §6.5.1's own since #113, so this is an edit
of the chapter, as §6.1.7 asks. `SOURCES.md` has the row.
