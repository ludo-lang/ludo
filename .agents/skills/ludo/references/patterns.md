# Patterns

Things a program can do today that neither the spec nor the reference program shows. Each
program is whole: `ludo check` accepts it, and `build/test_patterns`, which `make check`
runs, plays every one from this page. The numbers at the top of each are the ones to change.

## A song in time

Take the beat from `$.audio.cursor()`, which counts what the player has heard. Counting frames
drifts away from the sound, and a slow frame loses a beat. Here each frame plays the notes that
fall due soon and gives each the `delay` it still has to wait, so a note starts between two
frames, where the song has it. A frame longer than `AHEAD` plays the notes it missed at once,
late but none missing. After a longer gap, such as a paused window, the song goes on from where
it was.

```ludo
$.graphics.set_canvas($.graphics.Style.crisp)

const NOTES: [8]f32 = { 220.0, 261.63, 329.63, 440.0, 392.0, 329.63, 293.66, 246.94 } -- Hz
const STEP:  f64 = 0.125 -- seconds from one note to the next
const AHEAD: f64 = 0.05  -- how long before it is due a note is played: more than a frame
const PAUSE: f64 = 0.5   -- time that goes by in one frame and is no slow frame

persist heard: !$.SampleFrames = $.audio.cursor() -- the sound's time at the last frame
persist left:  !f64 = 0.0   -- seconds until the next note is due
persist next:  !usize = 0

frame(screen: !Target, scratch: !Scratch)
  now    := $.audio.cursor()
  passed := $.audio.seconds(now - heard, $.audio.sample_rate()) as f64
  heard! = now
  left! -= passed if passed < PAUSE

  while left <= AHEAD do
    wait: !f64 = left
    wait! = 0.0 if wait < 0.0 -- it is late: at once
    _ = $.audio.play({
      waveform  = $.audio.Waveform.triangle,
      frequency = NOTES[next],
      amplitude = 0.4,
      pan       = 0.0,
      decay     = 0.2,
      sustain   = 0.0,
      delay     = wait as f32,
    })
    next! = (next + 1) % NOTES.len
    left! += STEP
  end
end
```

## A slide by semitones

The built-in slide, `pitch_offset` over `pitch_time`, is a straight line in Hz (ch6 §5.4.2).
An ear hears equal ratios as equal steps, so over an octave or more that line rushes at the low
end. Multiply the pitch by one ratio in each frame instead, and give it to `$.audio.set`, which
glides there over that frame. Here button one plays a rising swoop.

```ludo
$.graphics.set_canvas($.graphics.Style.crisp)

const LOW:    f32 = 130.0     -- Hz, where it starts
const RATIO:  f32 = 1.1224620 -- 2 to the power of 2 / 12: two semitones up in each frame
const FRAMES: u32 = 12        -- so two octaves in a fifth of a second

type Slide = struct
  voice: $.audio.Voice
  pitch: f32
  left:  u32 -- frames
end

persist sliding: !?Slide = none

fn start() -> Slide
  voice := $.audio.play({
    waveform  = $.audio.Waveform.triangle,
    frequency = LOW,
    amplitude = 0.4,
    pan       = 0.0,
    decay     = 0.3,
    sustain   = 0.0,
  })
  { voice = voice, pitch = LOW, left = FRAMES }
end

frame(screen: !Target, scratch: !Scratch)
  if s := sliding then
    pitch := s.pitch * RATIO
    $.audio.set(s.voice, { frequency = pitch })
    sliding! = { voice = s.voice, pitch = pitch, left = s.left - 1 }
    sliding! = none if s.left == 1
  end
  sliding! = start() if $.input.button_pressed($.input.Button.one)
end
```

For `n` semitones a frame, `RATIO` is 2 to the power of `n / 12`: 1.0594631 for one up,
0.9438743 for one down. Nothing in ludo raises to a power, so work it out beforehand. Keep
`decay` longer than the slide, or the voice ends first.

## A seed that changes between visits

A program has no clock and no random start, so without this every visit plays the same. Keep
the last seed in a storage slot, and move it on at each start. This is for as long as
[#212](https://github.com/ludo-lang/ludo/issues/212) is open: once that has given a program
something to start from, use that.

```ludo
$.graphics.set_canvas($.graphics.Style.crisp)

const FIRST: u32 = 1
const STEP:  u32 = 0x9e3779b9 -- odd, so that every seed comes up before one comes again

extern storage last_seed

-- The lowest byte first. Anything but four bytes is a first visit.
fn next_seed(kept: ?[]u8) -> u32
  return FIRST unless bytes := kept
  return FIRST if bytes.len != 4
  last: u64 = 0
  for i in bytes.len>..0 do
    last = last * 256 + bytes[i] as u64
  end
  ((last + STEP as u64) % 0x100000000) as u32
end

fn to_bytes(seed: u32) -> [4]u8
  bytes: ![4]u8 = { [_] = 0 }
  left := seed
  for i in 0..<bytes.len do
    bytes![i] = (left % 256) as u8
    left = left / 256
  end
  bytes
end

persist seed: u32 = next_seed($.storage.read(last_seed))
_ = $.storage.write(last_seed, to_bytes(seed))

frame(screen: !Target, scratch: !Scratch)
  screen!.fill_rect({
    position = $.vec2((seed % 1240) as f32, 340.0),
    size     = $.vec2(40.0, 40.0),
    paint    = $.rgb8(240, 200, 80),
  })
end
```

`seed` is for a generator, such as this project's library: `random.seeded(seed)`. The first
visit is the same for every player. Where that matters, also mix in something the player
decides, such as the frame they pressed start in: `random.stir`.
