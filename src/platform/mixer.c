/* One voice is an oscillator, a filter, an amplitude envelope, a pitch envelope and a pan.
   Every envelope and ramp is worked out from a count of frames, never added up,
   so its segments are exact (ch6 5.8.1). */
#include "mixer.h"

#include <float.h>
#include <math.h>

static const double PI = 3.14159265358979323846;

/* Marsaglia's xorshift32 seed. */
static const uint32_t NOISE_SEED = 2463534242u;

enum { BLOCK = 256 };

/* A parameter on its way from one value to another (ch6 5.3.1, 5.3.2). */
typedef struct mixer_ramp {
    double from;
    double to;
    size_t at; /* frames in; the mixer's step when it has arrived */
} mixer_ramp;

/* A biquad's coefficients over its a0 (ch6 5.10.5): b0, b1, b2, a1 and a2. */
enum { COEFFICIENTS = 5 };
typedef struct biquad {
    double of[COEFFICIENTS];
} biquad;

/* It ramps by its coefficients, in a straight line (ch6 5.10.4.1). */
typedef struct mixer_filter {
    bool on;
    ludo_filter_type type;
    double cutoff;
    double resonance;
    biquad from;
    biquad to;
    size_t at; /* as a mixer_ramp's */

    /* The last two samples in and out, which are the same while there is no filter. */
    double in[2];
    double out[2];
} mixer_filter;

struct mixer_voice {
    ludo_voice_id id; /* LUDO_HANDLE_NONE once stopped (ch6 5.3.6) */
    ludo_waveform waveform;
    mixer_ramp frequency;
    mixer_ramp amplitude;
    mixer_ramp pan;
    mixer_filter filter;

    /* The envelopes' lengths, in frames. */
    double attack;
    double decay;
    double sustain;
    double release;
    double pitch_offset;
    double pitch_time;
    bool looping;

    double wait;        /* whole frames of silence still to come before note-on (ch6 5.4.9) */
    double age;         /* frames since note-on */
    double held_until;  /* the age of the note-off its hold brings (ch6 5.4.10), or negative */
    double released_at; /* the age of its note-off, or negative */
    double released_from;

    /* The phase times the rate. Adding up a frequency an f32 can hold is exact in a
       double, where adding up a fraction of a cycle would move a square's edge. */
    double cycle;
    uint32_t noise;
};

size_t ludo_mixer_step(const ludo_mixer *mixer) { return ((size_t)mixer->rate + 30) / 60; }

static double ramp_value(const mixer_ramp *ramp, size_t step) {
    if (ramp->at >= step) {
        return ramp->to;
    }
    return ramp->from + (ramp->to - ramp->from) * (double)ramp->at / (double)step;
}

static void ramp_to(mixer_ramp *ramp, double to, size_t step) {
    *ramp = (mixer_ramp){.from = ramp_value(ramp, step), .to = to};
}

/* An amplitude has no upper limit (ch6 5.7.9), but infinity times zero is NaN. */
static double finite_amplitude(float amplitude) { return fmin((double)amplitude, FLT_MAX); }

static double held_pan(float pan) { return fmin(fmax((double)pan, -1.0), 1.0); }

/* The cookbook's (ch6 5.10.5). */
static biquad design(ludo_filter_type type, double cutoff, double resonance, double rate) {
    const double w0 = 2.0 * PI * cutoff / rate;
    const double cosine = cos(w0);
    const double alpha = sin(w0) / (2.0 * resonance);
    const double a0 = 1.0 + alpha;
    double b0 = alpha; /* a bandpass, whose peak is 1 whatever its resonance */
    double b1 = 0.0;
    double b2 = -alpha;
    if (type == LUDO_FILTER_LOWPASS) {
        b1 = 1.0 - cosine;
        b0 = b2 = b1 / 2.0;
    } else if (type == LUDO_FILTER_HIGHPASS) {
        b1 = -(1.0 + cosine);
        b0 = b2 = -b1 / 2.0;
    }
    return (biquad){{b0 / a0, b1 / a0, b2 / a0, -2.0 * cosine / a0, (1.0 - alpha) / a0}};
}

static biquad coefficients(const mixer_filter *f, size_t step) {
    biquad now = f->to;
    for (size_t i = 0; f->at < step && i < COEFFICIENTS; i++) {
        now.of[i] = f->from.of[i] + (f->to.of[i] - f->from.of[i]) * (double)f->at / (double)step;
    }
    return now;
}

/* A new type is there at once, and a new cutoff or resonance ramps (ch6 5.3.1, 5.3.3). */
static void patch_filter(mixer_filter *f, const ludo_voice_patch *patch, double rate, size_t step) {
    if (!patch->has_filter && !patch->has_cutoff && !patch->has_resonance) {
        return;
    }
    if (patch->has_filter && (!f->on || f->type != patch->filter)) {
        f->on = true;
        f->type = patch->filter;
        f->from = design(f->type, f->cutoff, f->resonance, rate);
    } else {
        f->from = coefficients(f, step);
    }
    f->cutoff = patch->has_cutoff ? (double)patch->cutoff : f->cutoff;
    f->resonance = patch->has_resonance ? (double)patch->resonance : f->resonance;
    f->at = 0;
    if (f->on) {
        f->to = design(f->type, f->cutoff, f->resonance, rate);
    }
}

/* Direct form I (ch6 5.10.3). */
static double filtered(mixer_filter *f, double sample, size_t step) {
    double out = sample;
    if (f->on) {
        const biquad c = coefficients(f, step);
        out = c.of[0] * sample + c.of[1] * f->in[0] + c.of[2] * f->in[1] - c.of[3] * f->out[0] -
              c.of[4] * f->out[1];
    }
    f->in[1] = f->in[0];
    f->in[0] = sample;
    f->out[1] = f->out[0];
    f->out[0] = out;
    return out;
}

/* The frame nearest to this time, so that times which add up to another's meet it on one frame
   (ch6 5.4.9.1). */
static double nearest_frame(double seconds, double rate) { return floor(seconds * rate + 0.5); }

ludo_voice_id ludo_mixer_play(ludo_mixer *mixer, const ludo_voice_desc *desc) {
    mixer->last_id++;
    if (mixer->last_id == LUDO_HANDLE_NONE) {
        mixer->last_id++;
    }
    mixer_voice *voices = ludo_arena_grow(mixer->arena, mixer->voices, mixer->count,
                                          &mixer->capacity, sizeof *voices);
    if (voices == NULL) {
        return mixer->last_id;
    }
    mixer->voices = voices;
    const size_t arrived = ludo_mixer_step(mixer);
    const double rate = mixer->rate;
    const ludo_adsr *envelope = &desc->amplitude_envelope;
    const double note_on = nearest_frame((double)desc->delay, rate);
    const double note_off =
        nearest_frame((double)desc->delay + (double)envelope->attack + (double)desc->hold, rate);
    voices[mixer->count++] = (mixer_voice){
        .id = mixer->last_id,
        .waveform = desc->waveform,
        .frequency = {.to = (double)desc->frequency, .at = arrived},
        .amplitude = {.to = finite_amplitude(desc->amplitude), .at = arrived},
        .pan = {.to = held_pan(desc->pan), .at = arrived},
        .attack = (double)envelope->attack * rate,
        .decay = (double)envelope->decay * rate,
        .sustain = (double)envelope->sustain,
        .release = (double)envelope->release * rate,
        .pitch_offset = (double)desc->pitch_envelope.start_offset,
        .pitch_time = (double)desc->pitch_envelope.time * rate,
        .looping = desc->looping,
        .wait = note_on,
        .held_until = desc->has_hold ? note_off - note_on : -1.0,
        .released_at = -1.0,
        .noise = NOISE_SEED,
        .filter = {.on = desc->has_filter,
                   .type = desc->filter,
                   .cutoff = (double)desc->cutoff,
                   .resonance = (double)desc->resonance,
                   .at = arrived},
    };
    if (desc->has_filter) {
        mixer_filter *f = &voices[mixer->count - 1].filter;
        f->to = design(f->type, f->cutoff, f->resonance, rate);
    }
    return mixer->last_id;
}

static mixer_voice *find(ludo_mixer *mixer, ludo_voice_id id) {
    for (size_t i = 0; id != LUDO_HANDLE_NONE && i < mixer->count; i++) {
        if (mixer->voices[i].id == id) {
            return &mixer->voices[i];
        }
    }
    return NULL;
}

/* ADSR (ch6 5.4.1), in straight lines. */
static double envelope_level(const mixer_voice *v) {
    if (v->released_at >= 0.0) {
        return v->released_from * fmax(1.0 - (v->age - v->released_at) / v->release, 0.0);
    }
    if (v->age < v->attack) {
        return v->age / v->attack;
    }
    if (v->age < v->attack + v->decay) {
        return 1.0 + (v->sustain - 1.0) * (v->age - v->attack) / v->decay;
    }
    return v->sustain;
}

/* What waits has nothing to fade from, and is never heard (ch6 5.4.9.2). */
static void fade_out(mixer_voice *v, size_t step) {
    v->id = LUDO_HANDLE_NONE;
    ramp_to(&v->amplitude, 0.0, step);
    if (v->wait > 0.0) {
        v->amplitude.at = step;
    }
}

/* What `stop` does, and the end of a hold. */
static void end_note(mixer_voice *v, size_t step) {
    if (v->release > 0.0 && v->wait <= 0.0) { /* ch6 5.3.7 */
        v->id = LUDO_HANDLE_NONE;
        v->released_from = envelope_level(v);
        v->released_at = v->age;
    } else {
        fade_out(v, step);
    }
}

void ludo_mixer_stop(ludo_mixer *mixer, ludo_voice_id voice) {
    mixer_voice *v = find(mixer, voice);
    if (v != NULL) {
        end_note(v, ludo_mixer_step(mixer));
    }
}

bool ludo_mixer_is_live(ludo_mixer *mixer, ludo_voice_id voice) {
    return find(mixer, voice) != NULL;
}

void ludo_mixer_stop_all(ludo_mixer *mixer) {
    for (size_t i = 0; i < mixer->count; i++) {
        fade_out(&mixer->voices[i], ludo_mixer_step(mixer));
    }
}

void ludo_mixer_set(ludo_mixer *mixer, ludo_voice_id voice, const ludo_voice_patch *patch) {
    const size_t step = ludo_mixer_step(mixer);
    mixer_voice *v = find(mixer, voice);
    if (v == NULL) {
        return;
    }
    if (patch->has_frequency) {
        ramp_to(&v->frequency, (double)patch->frequency, step);
    }
    if (patch->has_amplitude) {
        ramp_to(&v->amplitude, finite_amplitude(patch->amplitude), step);
    }
    if (patch->has_pan) {
        ramp_to(&v->pan, held_pan(patch->pan), step);
    }
    patch_filter(&v->filter, patch, mixer->rate, step);
}

/* Whether nothing more will be heard of it. */
static bool finished(const mixer_voice *v, size_t step) {
    if (v->id == LUDO_HANDLE_NONE) {
        const bool released = v->released_at >= 0.0 && v->age - v->released_at >= v->release;
        return released || (v->amplitude.to <= 0.0 && v->amplitude.at >= step);
    }
    return !v->looping && v->sustain <= 0.0 && v->age >= v->attack + v->decay; /* ch6 5.4.3.1 */
}

/* Every shape starts where a sine does and rises first (ch6 5.4.3.2). */
static double shape(const mixer_voice *v, double phase) {
    if (v->waveform == LUDO_WAVEFORM_SINE) {
        return sin(2.0 * PI * phase);
    }
    if (v->waveform == LUDO_WAVEFORM_SQUARE) {
        return phase < 0.5 ? 1.0 : -1.0;
    }
    if (v->waveform == LUDO_WAVEFORM_TRIANGLE) {
        return phase < 0.25 ? 4.0 * phase : phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0;
    }
    if (v->waveform == LUDO_WAVEFORM_SAW) {
        return phase < 0.5 ? 2.0 * phase : 2.0 * phase - 2.0;
    }
    /* ch6 5.9.1, reading x as an i32 without a cast C leaves to the compiler. */
    return (v->noise < 0x80000000u ? (double)v->noise : (double)v->noise - 4294967296.0) /
           2147483648.0;
}

static uint32_t xorshift32(uint32_t x) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

/* The ramps go on while the voice waits (ch6 5.4.9.2). */
static void advance_ramps(mixer_voice *v) {
    v->frequency.at++;
    v->amplitude.at++;
    v->pan.at++;
    v->filter.at++;
}

static void advance(mixer_voice *v, double rate, size_t step) {
    double frequency = ramp_value(&v->frequency, step);
    if (v->age < v->pitch_time) {
        frequency += v->pitch_offset * (1.0 - v->age / v->pitch_time); /* ch6 5.4.2 */
    }
    v->cycle = fmod(v->cycle + frequency, rate);
    if (v->cycle < 0.0) {
        v->cycle += rate;
    }
    v->age += 1.0;
    advance_ramps(v);
}

static void add_voice(mixer_voice *v, double rate, size_t step, double *sum, size_t frames) {
    double left = 0.0;
    double right = 0.0;
    size_t silent = 0; /* of these frames */
    for (; silent < frames && v->wait > 0.0; silent++) {
        v->wait -= 1.0;
        advance_ramps(v);
    }
    for (size_t i = silent; i < frames && !finished(v, step); i++) {
        if (v->id != LUDO_HANDLE_NONE && v->held_until >= 0.0 && v->age >= v->held_until) {
            end_note(v, step);
        }
        if (i == silent || v->pan.at <= step) {
            double theta = (ramp_value(&v->pan, step) + 1.0) * PI / 4.0; /* ch6 5.1.7 */
            left = cos(theta);
            right = sin(theta);
        }
        if (v->waveform == LUDO_WAVEFORM_NOISE) {
            v->noise = xorshift32(v->noise);
        }
        /* The filter comes first, so that a voice is silent when its level is (ch6 5.10.7). */
        double sample = filtered(&v->filter, shape(v, v->cycle / rate), step) * envelope_level(v) *
                        ramp_value(&v->amplitude, step);
        if (isfinite(sample)) { /* an infinite pitch offset has no phase */
            sum[2 * i] += sample * left;
            sum[2 * i + 1] += sample * right;
        }
        advance(v, rate, step);
    }
}

static void render_block(ludo_mixer *mixer, float *out, size_t frames) {
    const size_t step = ludo_mixer_step(mixer);
    double sum[2 * BLOCK] = {0};
    size_t kept = 0;
    for (size_t i = 0; i < mixer->count; i++) {
        add_voice(&mixer->voices[i], mixer->rate, step, sum, frames);
        if (!finished(&mixer->voices[i], step)) {
            mixer->voices[kept++] = mixer->voices[i];
        }
    }
    mixer->count = kept;
    for (size_t i = 0; i < 2 * frames; i++) {
        out[i] = (float)fmin(fmax(sum[i], -1.0), 1.0); /* ch6 5.7.9 */
    }
}

void ludo_mixer_render(ludo_mixer *mixer, float *out, size_t frames) {
    while (frames > 0) {
        size_t now = frames < BLOCK ? frames : BLOCK;
        render_block(mixer, out, now);
        out += 2 * now;
        frames -= now;
    }
}
