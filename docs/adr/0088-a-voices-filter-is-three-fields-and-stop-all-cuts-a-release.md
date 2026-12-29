---
status: accepted
---

> **Absorbed by [spec ch6 §5](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A voice's filter is three fields, and `stop_all` cuts a release

[#292](https://github.com/ludo-lang/ludo/issues/292). ADR-0007 gave a voice a filter and never named
its fields, and it said that `stop_all` ramps to silence in one frame and that a voice with a release
runs that instead. The port of mypong needed both: its noise was always white, and its pause kept a
list of the last 64 voices to stop each by itself. The driving dev agreed to §1 and §3 on 2026-12-28.
§2 and §4 were settled while it was built.

## 1. The fields

**`VoiceDesc` has `filter: ?FilterType = none`, `cutoff: f32 = 1000.0` in Hz and
`resonance: f32 = 0.70710677`, which is `Q`.** They are flat, as the envelopes are (#200), and a voice
that was written before them sounds as it did.

`0.70710677` is 1/√2 as an `f32`: the `Q` with no peak, so a program that asks only for a lowpass
hears nothing ring. `1000.0` is below half of any device's rate, so the default can never be the bug of
ch6 §5.10.6, and each of the three types does something that is heard there.

**The numbers are checked whether or not there is a filter.** A cutoff that is a bug does not wait for
the day a patch puts a filter on the voice.

## 2. A patch

**`VoicePatch` has the same three, and an absent one means unchanged**, `filter` among them. So
`filter = none` cannot mean *take it off*, and nothing else does. A voice that should lose its filter
is rare, and a wide-open cutoff or another voice serves. A `??FilterType` could say it, and no reader
would know which `none` is which.

A patch may give a filter to a voice that has none. It needs no rule of its own: the cutoff and the
resonance are there already.

## 3. `stop_all` cuts a release

**`stop_all` brings every voice to silence over one frame**: one in its release after a `stop`, and one
with a release that it would otherwise run.

`stop` gives up the handle at once (ch6 §5.3.6), so a tail is a sound that no program can reach. A
pause, a mute and a change of scene want silence, and this is the only call that can give it. A
program that wants the tails calls `stop` on each voice, as before.

## 4. What building it found

Each of these left two answers open, and ch6 §5.8.2 compares filtered samples.

- **The bandpass is the cookbook's *constant 0 dB peak gain*.** The other one, *constant skirt gain*,
  is louder by `Q` at its cutoff, so turning the resonance up would also turn up the volume. Web
  Audio's `bandpass` is this one too.
- **The coefficients ramp, and not the cutoff.** ADR-0007 says that `cutoff` ramps over one frame and
  that coefficients are computed once a frame. Computed once, they can only follow a ramp by going in a
  straight line themselves. Every filter on that line is stable: two stable biquads have only stable
  ones between them, because the stable values of `a1` and `a2` form a triangle.
- **The filter comes before the envelope and the amplitude.** After them, it would ring on when the
  voice's level is 0, and a voice that is over (ch6 §5.4.3.1) would be cut in the middle of that.
- **A cutoff of 0 or less is a bug.** ADR-0007 clamps to an open interval, which has no lowest value
  to clamp to. At the upper end it already refused.

## 5. Rejected

- **A `Filter` struct in one optional field.** It would tie the three together, but a patch of the
  cutoff alone would need a second struct, and the envelopes are flat.
- **A cutoff from 0 to 1**, as nekomata has. Hz is what ADR-0007's formula takes. A port computes
  `16.0 * 2^(10 * cutoff)`.
- **A `none` member of `FilterType`.** ch6 §5.10.1 closes the enum at three, and `?T` is how this
  language says that something is absent.
- **`stop_all` leaves releases alone.** It would do what a loop over `stop` does, less the loop, and
  the pause would still have to keep its own list.

## 6. #24 delta

**Zero.** There is no new token, keyword, production or root name. `stop_all` and `FilterType` were in
ADR-0007's set from the start, and ch8 §9.3.1 counts them.

## 7. Amendments this ADR makes

- **[ADR-0007](0007-the-audio-facade-surface.md)**, *`stop` is the interrupt, not the note-off*: a
  release runs on `stop` alone. *The filter's coefficient formulas*: §4's four points.
