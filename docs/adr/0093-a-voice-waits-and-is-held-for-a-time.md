---
status: accepted
---

> **Absorbed by [spec ch6 §5](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A voice waits for a `delay` and is held for a `hold`

[#293](https://github.com/ludo-lang/ludo/issues/293). A voice started at once, and then decayed or lasted
until `stop`. Ten of mypong's 18 Sound effects are notes in a row, or one held for a moment, so the port
kept a list of them and started and stopped each from the frame. 60, 120 and 180 ms became 67, 117 and
183, and a slow frame moved them, which can be heard in a rhythm. The driving dev agreed to the two
fields on 2026-12-28. What `hold` is counted from was settled in triage, and §3 to §5 while it was built.

## 1. The fields

**`VoiceDesc` has `delay: f32 = 0.0` and `hold: ?f32 = none`, in seconds.** They are flat, as the envelopes
are (#200), and a voice that was written before them sounds as it did. Each is one number, so a voice's
state keeps its fixed size (ch6 §5.6.1).

`hold` is optional because 0 is a length: a note that goes into its release as soon as its attack is
over. A `hold` of 0 that meant *for ever* would make a computed length jump at the end of its range.

**`VoicePatch` has neither**, as it has none of the envelopes' numbers. A program that changes its mind
calls `stop`.

## 2. What `hold` is counted from

**From the end of the attack to the note-off, with the decay inside it.** mypong's notes are written so,
and so a note's length is `attack + hold` and the tail comes after it. Counted from the start of the
voice, a hold shorter than the attack would have to say what a half-finished attack does. Counted from the
end of the decay, a change to the decay would move the note's end, and with it the rhythm.

At the note-off the voice does what `stop` does. There is one way for a note to end, so the release, the
fade of a voice without one and the handle that goes gone need no second description.

## 3. Which sample

**The start and the note-off are each rounded to the nearest sample, counted from `play`.** It is the
time of the note-off that is rounded, and not its distance from the start. Two notes in a row are written
with the second's `delay` equal to the first's `delay + attack + hold`, and an `f32` sum is off in its
last digit. If each rounded up, or down, that digit would be a sample of gap or of overlap whenever the
time is a whole number of samples, which 60 ms at 48,000 Hz is. Rounded to the nearest, both land on the
same sample.

**The envelopes, the pitch and the waveform start with the voice.** A voice with a delay is the same
samples, later.

## 4. While it waits

- **The voice is there**: `get` finds it, and `set` and `stop` reach it.
- **`stop` and `stop_all` end it without a sound.** It has nothing to fade from, and a release would be the
  tail of a note that never was.
- **A `set` ramps as it always does**, and the ramp goes on during the wait. It is one rule less than a
  change that is there at once because nothing is heard.

## 5. Bad numbers

**A negative, infinite or NaN `delay` or `hold` is a `$.assert` bug**, as the envelope's times are
(ch6 §5.7.8.2). A negative delay is most often a note that is already late, and clamping it to 0 would
play it at a time that the program did not ask for, without a word. A program that wants that writes
the clamp.

## 6. `get` is built

`$.audio.get` was in ADR-0007's set and in no build. A voice that ends by itself at a known time is one
that a program asks about, and mypong's list of what a new song has to silence drops the voices that are
over by asking.

## 7. Rejected

- **A library that does what mypong did.** Nothing changes in the language, and the times stay rounded to a
  frame.
- **A start at a position of `$.audio.cursor()`.** It would let voices from different frames line up. It
  also needs an answer for a position that has passed, and a sequencer is engine tier (ch6 §5.6.4).
- **`length`, for the whole note.** It hides which of `attack` and `length` wins when the first is longer.

## 8. #24 delta

**Zero.** There is no new token, keyword, production or root name. `get` was in ADR-0007's set from the
start, and ch8 §9.3.1 counts it.

## 9. Amendments this ADR makes

- **[ADR-0007](0007-the-audio-facade-surface.md)**, *envelopes*: a voice can wait before its attack, and
  its note-off can come from the voice itself. ADR-0006's ban on a *delay* is of the effect, which needs a
  buffer; this one needs a number.
