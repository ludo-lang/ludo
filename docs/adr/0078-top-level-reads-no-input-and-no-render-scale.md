---
status: accepted
---

> **Absorbed by [spec ch6 §6.8.2.1](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# Top level reads no input and no render scale

[#262](https://github.com/ludo-lang/ludo/issues/262). Input is latched before each frame entry
([ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md)), and top level runs
before the first one (ch5 §2). No clause said what a read there gives. The coverage table of chapter 6
had it as an open hole, and both engines of the bootstrap stopped at the read.

The driving dev chose the rule on 2026-12-27.

## 1. The rule

**Reading `$.input` or `$.video.render_scale()` where top level reaches it is a compile error.** It
names the call and, where the call is in a function, the place at top level that leads to it.

**Top level reaches a function that it names, called or not**, and what that function names in turn.
A function that is a value can be called where no check can follow it, so the name is what counts.

Setting the render scale at top level stays legal. It reads nothing.

## 2. Why

There is no input before the first frame. An answer would be made up, and the program would see the
same made-up answer again on each reload, because a reload runs top level again (ch5 §5.5). The
mistake is in the source, it is visible there, and the mend is to move the read into the frame.

## 3. Rejected

- **Answer that nothing is held**, and a scale of 1. The program runs and does the wrong thing:
  `skip_intro := $.input.key_down(…)` is false for ever, and nothing says why.
- **Latch once before top level.** The window has only just opened, so the player has had no time to
  press anything. On a reload the same line would read what the developer's hand is doing.
- **A fault when the read happens.** It is a new kind in a closed list (ch5 §6.5.1), for a mistake
  that the compiler can find.
- **Count only calls**, and leave out a function that is only named. A read could then still happen
  through a function value, and needs one of the answers above.

## 4. The cost

A top-level binding cannot hold a function that reads the input, although the frame alone would call
it. The frame can name the function itself.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

ADR-0011 is amended: its *ambient constant* exists in a frame, and not before the first. ADR-0038 is
amended the same way for the render scale it lets a program read.
