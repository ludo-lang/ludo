/* The voices, and the sound they add up to (ch6 5). It knows no device and no SDL,
   so `make check` tests it where the rest of the host cannot build. */
#ifndef LUDO_MIXER_H
#define LUDO_MIXER_H

#include "ludo_arena.h"
#include "ludo_interp.h"

typedef struct mixer_voice mixer_voice;

typedef struct ludo_mixer {
    ludo_arena *arena;
    int rate; /* frames a second */
    mixer_voice *voices;
    size_t count;
    size_t capacity;
    ludo_voice_id last_id;
} ludo_mixer;

/* What a ramp and stop's fade last: the fixed 1/60 s step (ch6 5.3.1). */
size_t ludo_mixer_step(const ludo_mixer *mixer);

/* These calls take effect at the next frame rendered. A voice there is no
   memory for is silent, and its handle is as good as a finished voice's: ch6 5.1.3
   leaves play nothing to report. A handle that is gone is ignored. */
ludo_voice_id ludo_mixer_play(ludo_mixer *mixer, const ludo_voice_desc *desc);
void ludo_mixer_stop(ludo_mixer *mixer, ludo_voice_id voice);
void ludo_mixer_set(ludo_mixer *mixer, ludo_voice_id voice, const ludo_voice_patch *patch);
/* Ends every voice over one step, one in its release too (ch6 5.3.5.1). */
void ludo_mixer_stop_all(ludo_mixer *mixer);
/* False once it was stopped, or has ended by itself (ch6 5.2.4). */
bool ludo_mixer_is_live(ludo_mixer *mixer, ludo_voice_id voice);

/* The next frames of sound, two channels interleaved, within -1 and 1. */
void ludo_mixer_render(ludo_mixer *mixer, float *out, size_t frames);

#endif
