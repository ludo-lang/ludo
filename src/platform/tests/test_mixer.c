/* The voices' sound, sample by sample (ch6 5). Every expected number is worked out
   from the clause, not taken from the mixer. */
#include "../mixer.h"
#include "test.h"

#include <math.h>
#include <string.h>

/* 48 frames to a cycle of 1000 Hz, and 800 to a 1/60 s step. */
enum { RATE = 48000, CYCLE = 48, STEP = 800, ROOM = 4 * RATE };

static float sound[2 * ROOM];
static ludo_arena arena;

static ludo_mixer new_mixer(void) {
    ludo_arena_destroy(&arena);
    return (ludo_mixer){.arena = &arena, .rate = RATE};
}

/* ch6 5.2.8's defaults, all the way to the left, where the gain is 1 (ch6 5.1.7). */
static ludo_voice_desc voice_of(ludo_waveform waveform, float frequency, float amplitude) {
    return (ludo_voice_desc){.waveform = waveform,
                             .frequency = frequency,
                             .amplitude = amplitude,
                             .pan = -1.0f,
                             .amplitude_envelope = {.sustain = 1.0f}};
}

static ludo_voice_id play(ludo_mixer *m, ludo_voice_desc desc) { return ludo_mixer_play(m, &desc); }

static void render(ludo_mixer *m, size_t frames) { ludo_mixer_render(m, sound, frames); }

static float left(size_t frame) { return sound[2 * frame]; }
static float right(size_t frame) { return sound[2 * frame + 1]; }

static bool silent(size_t from, size_t to) {
    for (size_t i = 2 * from; i < 2 * to; i++) {
        if (sound[i] != 0.0f) {
            (void)fprintf(stderr, "frame %zu is %g\n", i / 2, (double)sound[i]);
            return false;
        }
    }
    return true;
}

static bool all_near(size_t from, size_t to, float slack, double (*want)(size_t frame)) {
    for (size_t i = from; i < to; i++) {
        if (!(fabs((double)left(i) - want(i)) <= (double)slack)) {
            (void)fprintf(stderr, "frame %zu is %.9g, want %.9g\n", i, (double)left(i), want(i));
            return false;
        }
    }
    return true;
}

/* ---- Waveforms (ch6 5.4.3.2, 5.8, 5.9) ------------------------------------------- */

static double phase_of(size_t frame) { return (double)(frame % CYCLE) / 48.0; }
static double want_sine(size_t i) { return sin(phase_of(i) * 6.283185307179586); }
static double want_square(size_t i) { return i % CYCLE < CYCLE / 2 ? 1.0 : -1.0; }
static double want_saw(size_t i) { return 2.0 * phase_of(i) - (i % CYCLE < CYCLE / 2 ? 0.0 : 2.0); }
static double want_triangle(size_t i) {
    size_t at = i % CYCLE;
    return at < 12   ? (double)at / 12.0
           : at < 36 ? (24.0 - (double)at) / 12.0
                     : ((double)at - 48.0) / 12.0;
}

static void waveforms_are_what_the_clause_says(void) {
    static const struct {
        ludo_waveform waveform;
        float slack;
        double (*want)(size_t frame);
    } shapes[] = {{LUDO_WAVEFORM_SINE, 1.0f / 32768.0f, want_sine},
                  {LUDO_WAVEFORM_SQUARE, 0.0f, want_square},
                  /* a thirty-second of the tolerance: thirds are not exact in an f32 */
                  {LUDO_WAVEFORM_TRIANGLE, 1.0f / 1048576.0f, want_triangle},
                  {LUDO_WAVEFORM_SAW, 1.0f / 1048576.0f, want_saw}};
    for (size_t i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        ludo_mixer m = new_mixer();
        (void)play(&m, voice_of(shapes[i].waveform, 1000.0f, 1.0f));
        render(&m, ROOM); /* four seconds: an edge that drifts is a frame out by now */
        LUDO_CHECK(all_near(0, ROOM, shapes[i].slack, shapes[i].want));
    }
}

static void noise_is_xorshift32(void) {
    ludo_mixer m = new_mixer();
    uint32_t x = 2463534242u;
    bool same = true;
    (void)play(&m, voice_of(LUDO_WAVEFORM_NOISE, 1000.0f, 1.0f));
    render(&m, 1000);
    for (size_t i = 0; i < 1000; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        int32_t bits;
        memcpy(&bits, &x, sizeof bits);
        same = same && left(i) == (float)((double)bits / 2147483648.0);
    }
    LUDO_CHECK(same);
}

/* ---- Pan, sum and clamp ---------------------------------------------------------- */

static void pan_is_constant_power(void) {
    static const struct {
        float pan;
        double left;
        double right;
    } cases[] = {{-1.0f, 1.0, 0.0},
                 {0.0f, 0.7071067811865476, 0.7071067811865476},
                 {0.5f, 0.3826834323650898, 0.9238795325112867},
                 {1.0f, 0.0, 1.0},
                 {-INFINITY, 1.0, 0.0}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ludo_mixer m = new_mixer();
        ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f);
        desc.pan = cases[i].pan;
        (void)play(&m, desc);
        render(&m, 1);
        LUDO_CHECK(fabs((double)left(0) - cases[i].left) < 1e-7);
        LUDO_CHECK(fabs((double)right(0) - cases[i].right) < 1e-7);
    }
}

static void voices_are_summed_and_the_sum_is_clamped(void) {
    ludo_mixer m = new_mixer();
    (void)play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 0.25f));
    (void)play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 500.0f, 0.5f));
    render(&m, CYCLE);
    LUDO_CHECK(left(0) == 0.75f && left(CYCLE / 2) == 0.25f);

    /* ch6 5.7.9: above 1.0 is legal. An infinite sine is silent where it crosses zero. */
    m = new_mixer();
    (void)play(&m, voice_of(LUDO_WAVEFORM_SINE, 1000.0f, INFINITY));
    ludo_voice_id down = play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 0.0f));
    ludo_mixer_set(&m, down, &(ludo_voice_patch){.has_amplitude = true, .amplitude = INFINITY});
    render(&m, 2 * STEP);
    bool bounded = true;
    for (size_t i = 0; i < 4 * STEP; i++) {
        bounded = bounded && sound[i] >= -1.0f && sound[i] <= 1.0f; /* false for a NaN */
    }
    LUDO_CHECK(bounded);
}

static void there_is_no_voice_cap(void) {
    enum { VOICES = 1000 };
    ludo_mixer m = new_mixer();
    ludo_voice_id last = LUDO_HANDLE_NONE;
    for (int i = 0; i < VOICES; i++) {
        ludo_voice_id id = play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f / 2048.0f));
        LUDO_CHECK(id != LUDO_HANDLE_NONE && id != last);
        last = id;
    }
    render(&m, 1);
    LUDO_CHECK(left(0) == 1000.0f / 2048.0f);
}

/* ---- The filter (ch6 5.10) ------------------------------------------------------- */

/* The cookbook's formulas as it prints them, before it divides by a0: b0, b1, b2, a0, a1, a2. */
static void cookbook(ludo_filter_type type, double cutoff, double q, double c[6]) {
    const double w0 = 2.0 * 3.14159265358979323846 * cutoff / 48000.0;
    const double alpha = sin(w0) / (2.0 * q);
    const double rows[][3] = {
        [LUDO_FILTER_LOWPASS] = {(1.0 - cos(w0)) / 2.0, 1.0 - cos(w0), (1.0 - cos(w0)) / 2.0},
        [LUDO_FILTER_HIGHPASS] = {(1.0 + cos(w0)) / 2.0, -(1.0 + cos(w0)), (1.0 + cos(w0)) / 2.0},
        [LUDO_FILTER_BANDPASS] = {alpha, 0.0, -alpha}};
    memcpy(c, rows[type], sizeof rows[type]);
    c[3] = 1.0 + alpha;
    c[4] = -2.0 * cos(w0);
    c[5] = 1.0 - alpha;
}

/* The unfiltered samples in x become the filtered ones, with x's two before them as they were.
   Over the first step the coefficients go from one filter's to the other's (ch6 5.10.4.1). */
static void filter_by_hand(double *x, size_t frames, const double from[6], const double to[6],
                           double x1, double x2, double y1, double y2) {
    for (size_t i = 0; i < frames; i++) {
        const double t = i < STEP ? (double)i / 800.0 : 1.0;
        double c[6];
        for (size_t k = 0; k < 6; k++) {
            c[k] = from[k] / from[3] * (1.0 - t) + to[k] / to[3] * t;
        }
        const double y = c[0] * x[i] + c[1] * x1 + c[2] * x2 - c[4] * y1 - c[5] * y2;
        x2 = x1;
        x1 = x[i];
        y2 = y1;
        y1 = y;
        x[i] = y;
    }
}

static double by_hand[ROOM];

static double want_by_hand(size_t i) { return by_hand[i]; }

static const float SLACK = 1.0f / 32768.0f; /* ch6 5.8.2 */

/* Quiet enough that no filter here takes it past 1, where the sum is clamped. */
static ludo_voice_desc filtered_noise(ludo_filter_type type, float cutoff, float resonance) {
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_NOISE, 0.0f, 0.125f);
    desc.has_filter = true;
    desc.filter = type;
    desc.cutoff = cutoff;
    desc.resonance = resonance;
    return desc;
}

static void raw_noise(size_t frames) {
    ludo_mixer m = new_mixer();
    (void)play(&m, voice_of(LUDO_WAVEFORM_NOISE, 0.0f, 0.125f));
    render(&m, frames);
    for (size_t i = 0; i < frames; i++) {
        by_hand[i] = (double)left(i);
    }
}

static void a_filter_is_the_cookbooks(void) {
    static const float shapes[][2] = {
        {1000.0f, 0.70710677f}, {60.0f, 0.5f}, {9000.0f, 4.0f}, {23999.0f, 1.0f}};
    for (int type = LUDO_FILTER_LOWPASS; type <= LUDO_FILTER_BANDPASS; type++) {
        for (size_t i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
            double c[6];
            cookbook((ludo_filter_type)type, (double)shapes[i][0], (double)shapes[i][1], c);
            raw_noise(RATE);
            filter_by_hand(by_hand, RATE, c, c, 0.0, 0.0, 0.0, 0.0);
            ludo_mixer m = new_mixer();
            (void)play(&m, filtered_noise((ludo_filter_type)type, shapes[i][0], shapes[i][1]));
            render(&m, RATE);
            LUDO_CHECK(all_near(0, RATE, SLACK, want_by_hand));
        }
    }
}

/* How loud a sine comes out, once the filter has settled. */
static double gain(ludo_filter_type type, float frequency, float resonance) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SINE, frequency, 0.25f);
    double most = 0.0;
    desc.has_filter = true;
    desc.filter = type;
    desc.cutoff = 1000.0f;
    desc.resonance = resonance;
    (void)play(&m, desc);
    render(&m, RATE);
    for (size_t i = RATE / 2; i < RATE; i++) {
        most = fmax(most, fabs((double)left(i)));
    }
    return most * 4.0;
}

/* What each is for, without its formula. At the cutoff the first two have a gain of Q, and a
   bandpass one of 1 (ch6 5.10.2.1). */
static void each_filter_keeps_its_own_part(void) {
    LUDO_CHECK(fabs(gain(LUDO_FILTER_LOWPASS, 1000.0f, 2.0f) - 2.0) < 1e-3);
    LUDO_CHECK(fabs(gain(LUDO_FILTER_HIGHPASS, 1000.0f, 2.0f) - 2.0) < 1e-3);
    LUDO_CHECK(fabs(gain(LUDO_FILTER_BANDPASS, 1000.0f, 2.0f) - 1.0) < 1e-3);
    LUDO_CHECK(gain(LUDO_FILTER_LOWPASS, 10.0f, 0.7f) > 0.99);
    LUDO_CHECK(gain(LUDO_FILTER_LOWPASS, 12000.0f, 0.7f) < 0.01);
    LUDO_CHECK(gain(LUDO_FILTER_HIGHPASS, 10.0f, 0.7f) < 0.01);
    LUDO_CHECK(gain(LUDO_FILTER_HIGHPASS, 12000.0f, 0.7f) > 0.99);
    LUDO_CHECK(gain(LUDO_FILTER_BANDPASS, 10.0f, 2.0f) < 0.01);
    LUDO_CHECK(gain(LUDO_FILTER_BANDPASS, 16000.0f, 2.0f) < 0.03);
}

/* A change after CUT frames, against the two filters worked out by hand. */
static void changed(const ludo_voice_desc *desc, const ludo_voice_patch *patch,
                    const double before[6], const double from[6], const double to[6]) {
    enum { CUT = 1000 };
    static double in[ROOM];
    raw_noise(4 * STEP);
    memcpy(in, by_hand, sizeof in);
    if (before != NULL) {
        filter_by_hand(by_hand, CUT, before, before, 0.0, 0.0, 0.0, 0.0);
    }
    filter_by_hand(&by_hand[CUT], 4 * STEP - CUT, from, to, in[CUT - 1], in[CUT - 2],
                   by_hand[CUT - 1], by_hand[CUT - 2]);
    ludo_mixer m = new_mixer();
    const ludo_voice_id id = play(&m, *desc);
    ludo_mixer_render(&m, sound, CUT);
    ludo_mixer_set(&m, id, patch);
    ludo_mixer_render(&m, &sound[2 * CUT], 4 * STEP - CUT);
    LUDO_CHECK(all_near(0, 4 * STEP, SLACK, want_by_hand));
}

/* ch6 5.2.5.1, 5.3.1, 5.3.3, 5.10.4.1. */
static void a_patch_changes_the_filter(void) {
    double low[6];
    double lower[6];
    double band[6];
    double band_after[6];
    const ludo_voice_desc desc = filtered_noise(LUDO_FILTER_LOWPASS, 4000.0f, 1.0f);
    cookbook(LUDO_FILTER_LOWPASS, 4000.0, 1.0, low);
    cookbook(LUDO_FILTER_LOWPASS, 500.0, 3.0, lower);
    cookbook(LUDO_FILTER_BANDPASS, 4000.0, 1.0, band);
    cookbook(LUDO_FILTER_BANDPASS, 500.0, 1.0, band_after);
    const ludo_voice_patch numbers = {
        .has_cutoff = true, .cutoff = 500.0f, .has_resonance = true, .resonance = 3.0f};
    changed(&desc, &numbers, low, low, lower);
    /* A type is there at once, and what comes with it ramps. */
    ludo_voice_patch type = {.has_filter = true, .filter = LUDO_FILTER_BANDPASS};
    changed(&desc, &type, low, band, band);
    type.has_cutoff = true;
    type.cutoff = 500.0f;
    changed(&desc, &type, low, band, band_after);
    /* One put on a voice that had none goes on from the samples it had. */
    ludo_voice_desc bare = desc;
    bare.has_filter = false;
    changed(&bare, &type, NULL, band, band_after);
    /* A patch of anything else leaves the filter alone. */
    changed(&desc, &(ludo_voice_patch){.has_pan = true, .pan = -1.0f}, low, low, low);
}

/* ---- Ramps and ends -------------------------------------------------------------- */

static double want_amplitude_ramp(size_t i) { return i < STEP ? (double)i / 800.0 * 0.5 : 0.5; }
static double want_fade(size_t i) {
    return i < STEP ? want_square(i) * (1.0 - (double)i / 800.0) : 0.0;
}

static void changes_ramp_over_one_step(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_id id = play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 0.0f));
    ludo_mixer_set(&m, id, &(ludo_voice_patch){.has_amplitude = true, .amplitude = 0.5f});
    render(&m, 2 * STEP);
    LUDO_CHECK(all_near(0, 2 * STEP, 1e-7f, want_amplitude_ramp));

    /* Only what the patch has moves: the pan crosses over, halfway at half a step. */
    ludo_mixer_set(&m, id, &(ludo_voice_patch){.has_pan = true, .pan = 1.0f});
    render(&m, STEP + 1);
    LUDO_CHECK(left(0) == 0.5f && right(0) == 0.0f);
    LUDO_CHECK(fabsf(left(STEP / 2) - right(STEP / 2)) < 1e-7f);
    LUDO_CHECK(fabsf(right(STEP) - 0.5f) < 1e-7f && fabsf(left(STEP)) < 1e-7f);

    /* Linear in Hz: from 0 to 1200 Hz in 1/60 s is ten cycles, and 20 more in the
       next one. The end is a cycle's start, less what the steps of a sum leave out. */
    m = new_mixer();
    id = play(&m, voice_of(LUDO_WAVEFORM_SAW, 0.0f, 1.0f));
    ludo_mixer_set(&m, id, &(ludo_voice_patch){.has_frequency = true, .frequency = 1200.0f});
    render(&m, 2 * STEP + 1);
    int cycles = 0;
    int first_step = 0;
    for (size_t i = 1; i <= 2 * STEP; i++) {
        if (left(i - 1) < 0.0f && left(i) >= 0.0f) {
            cycles++;
            first_step += i <= STEP + 1;
        }
    }
    LUDO_CHECK(first_step == 10 || first_step == 9);
    LUDO_CHECK(cycles == 29 || cycles == 30);
}

static void stop_fades_over_one_step_and_the_handle_is_gone(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_id id = play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f));
    ludo_mixer_stop(&m, id);
    ludo_mixer_set(&m, id, &(ludo_voice_patch){.has_amplitude = true, .amplitude = 1.0f});
    ludo_mixer_stop(&m, id); /* neither reaches it (ch6 5.3.6) */
    ludo_mixer_stop(&m, LUDO_HANDLE_NONE);
    render(&m, STEP - 1);
    LUDO_CHECK(m.count == 1);
    m = new_mixer();
    ludo_mixer_stop(&m, play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f)));
    render(&m, 2 * STEP);
    LUDO_CHECK(all_near(0, 2 * STEP, 1e-7f, want_fade));
    LUDO_CHECK(m.count == 0);
}

static void a_release_runs_instead_of_the_fade(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 1.0f);
    desc.amplitude_envelope = (ludo_adsr){0.5f, 0.25f, 0.5f, 1.0f};
    ludo_voice_id id = play(&m, desc);
    render(&m, RATE);
    LUDO_CHECK(left(0) == 0.0f && left(RATE / 4) == 0.5f && left(RATE / 2) == 1.0f);
    LUDO_CHECK(left(RATE / 2 + RATE / 8) == 0.75f && left(RATE - 1) == 0.5f);
    ludo_mixer_stop(&m, id);
    render(&m, 2 * RATE);
    LUDO_CHECK(left(0) == 0.5f && left(RATE / 2) == 0.25f && left(RATE - 1) > 0.0f);
    LUDO_CHECK(silent(RATE, 2 * RATE) && m.count == 0);
}

/* ch6 5.3.5.1. */
static void stop_all_cuts_a_release_too(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc slow = voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 0.5f);
    slow.amplitude_envelope.release = 2.0f;
    const ludo_voice_id held = play(&m, slow);
    ludo_mixer_stop(&m, play(&m, slow));
    render(&m, STEP);
    LUDO_CHECK(left(STEP - 1) > 0.9f);
    ludo_mixer_stop_all(&m);
    ludo_mixer_set(&m, held, &(ludo_voice_patch){.has_amplitude = true, .amplitude = 1.0f});
    ludo_mixer_stop(&m, held); /* neither reaches it: its release does not run */
    render(&m, 2 * STEP);
    LUDO_CHECK(left(0) > 0.9f && left(STEP / 2) < 0.5f && left(STEP / 2) > 0.45f);
    LUDO_CHECK(silent(STEP, 2 * STEP) && m.count == 0);
    ludo_mixer_stop_all(&m); /* with nothing to stop */
}

static void every_voice_ends_when_a_program_starts_again(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc slow = voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f);
    slow.amplitude_envelope.release = 2.0f;
    const ludo_voice_id held = play(&m, slow);
    ludo_mixer_stop(&m, play(&m, slow));
    ludo_mixer_stop_all(&m);
    ludo_mixer_set(&m, held, &(ludo_voice_patch){.has_amplitude = true, .amplitude = 1.0f});
    (void)play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 0.25f)); /* the new program's */
    render(&m, 2 * STEP);
    LUDO_CHECK(fabsf(left(0)) == 1.0f); /* and no click */
    LUDO_CHECK(fabsf(left(STEP)) == 0.25f && fabsf(left(2 * STEP - 1)) == 0.25f);
}

/* ch6 5.4.3.1. */
static void a_one_shot_ends_when_it_has_decayed_to_silence(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 1.0f);
    desc.amplitude_envelope = (ludo_adsr){.decay = 0.5f};
    ludo_voice_id id = play(&m, desc);
    render(&m, RATE / 2 - 1);
    LUDO_CHECK(m.count == 1);
    render(&m, RATE);
    LUDO_CHECK(left(0) > 0.0f && silent(1, RATE) && m.count == 0);
    ludo_mixer_set(&m, id, &(ludo_voice_patch){.has_amplitude = true, .amplitude = 1.0f});
    ludo_mixer_stop(&m, id);

    desc.looping = true;
    id = play(&m, desc);
    render(&m, RATE);
    LUDO_CHECK(m.count == 1);
    ludo_mixer_stop(&m, id);
    render(&m, STEP);
    LUDO_CHECK(m.count == 0);

    /* With the default envelope it holds until it is stopped. */
    (void)play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f));
    render(&m, ROOM);
    LUDO_CHECK(m.count == 1 && left(ROOM - 1) == -1.0f);
}

/* ---- A delay and a hold (ch6 5.4.9, 5.4.10) --------------------------------------- */

/* 1 all the way, so that every sample is the voice's level. */
static ludo_voice_desc level(float delay) {
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 1.0f);
    desc.delay = delay;
    return desc;
}

static ludo_voice_desc held_level(float delay, float hold) {
    ludo_voice_desc desc = level(delay);
    desc.has_hold = true;
    desc.hold = hold;
    return desc;
}

static float alone[2 * ROOM];

/* Its silence is whole frames, and the voice after it is the voice, from its first sample. */
static void a_delay_moves_a_voice_and_changes_nothing_else(void) {
    static const struct {
        float seconds;
        size_t frames;
    } delays[] = {{0.05f, 2400}, {0.06f, 2880}, {0.0123f, 590}, {0.00001f, 0}, {0.00002f, 1}};
    for (int waveform = LUDO_WAVEFORM_SINE; waveform <= LUDO_WAVEFORM_NOISE; waveform++) {
        ludo_voice_desc desc = voice_of((ludo_waveform)waveform, 440.0f, 0.5f);
        desc.pan = 0.25f;
        desc.amplitude_envelope = (ludo_adsr){0.01f, 0.03f, 0.5f, 0.02f};
        desc.pitch_envelope = (ludo_pitch_envelope){200.0f, 0.02f};
        desc.has_filter = true;
        desc.cutoff = 2000.0f;
        desc.resonance = 2.0f;
        desc.has_hold = true;
        desc.hold = 0.05f;
        ludo_mixer m = new_mixer();
        (void)play(&m, desc);
        ludo_mixer_render(&m, alone, 10000);
        LUDO_CHECK(m.count == 0);
        for (size_t i = 0; i < sizeof delays / sizeof delays[0]; i++) {
            m = new_mixer();
            desc.delay = delays[i].seconds;
            (void)play(&m, desc);
            render(&m, delays[i].frames + 5000);
            LUDO_CHECK(silent(0, delays[i].frames));
            LUDO_CHECK(memcmp(&sound[2 * delays[i].frames], alone, 2 * 4800 * sizeof *alone) == 0);
        }
    }
}

static bool lasts(const ludo_voice_desc *desc, size_t from, size_t to) {
    ludo_mixer m = new_mixer();
    (void)play(&m, *desc);
    render(&m, to + 2 * STEP);
    /* At its end it falls for one step, whose first sample is still whole. */
    return silent(0, from) && left(from) == 1.0f && left(to) == 1.0f && left(to + 1) < 1.0f &&
           fabsf(left(to + STEP / 2) - 0.5f) < 1e-6f && silent(to + STEP, to + 2 * STEP) &&
           m.count == 0;
}

static void a_hold_ends_a_voice_at_its_sample(void) {
    ludo_voice_desc desc = held_level(0.0f, 0.06f);
    LUDO_CHECK(lasts(&desc, 0, 2880));
    desc = held_level(0.0f, 0.0123f); /* 590.4 frames: neither is a whole step */
    LUDO_CHECK(lasts(&desc, 0, 590));
    desc = held_level(0.0f, 0.0f);
    LUDO_CHECK(lasts(&desc, 0, 0));
    /* 590.4 frames of each: they start at 590 and end at 1181, not at 590 + 590. */
    desc = held_level(0.0123f, 0.0123f);
    LUDO_CHECK(lasts(&desc, 590, 1181));
    desc.looping = true;
    LUDO_CHECK(lasts(&desc, 590, 1181));
    /* Counted from the end of the attack. */
    desc = held_level(0.0f, 0.05f);
    desc.amplitude_envelope.attack = 0.1f;
    ludo_mixer m = new_mixer();
    (void)play(&m, desc);
    render(&m, RATE / 4);
    LUDO_CHECK(fabsf(left(2400) - 0.5f) < 1e-6f && left(4800) == 1.0f && left(7200) == 1.0f);
    LUDO_CHECK(left(7201) < 1.0f && silent(7200 + STEP, RATE / 4));
}

static double want_one_after_the_other(size_t i) {
    return i < 2880          ? 0.25
           : i < 2880 + STEP ? 0.25 * (1.0 - ((double)i - 2880.0) / 800.0) + 0.5
           : i < 5760        ? 0.5
           : i < 5760 + STEP ? 0.5 * (1.0 - ((double)i - 5760.0) / 800.0)
                             : 0.0;
}

/* The second starts on the sample where the first begins to fall. */
static void two_notes_in_a_row_meet(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc first = held_level(0.0f, 0.06f);
    ludo_voice_desc second = held_level(0.06f, 0.06f);
    first.amplitude = 0.25f;
    second.amplitude = 0.5f;
    (void)play(&m, first);
    (void)play(&m, second);
    render(&m, 8000);
    LUDO_CHECK(all_near(0, 8000, 1e-6f, want_one_after_the_other));

    /* At any length, with the times worked out as a program would, in f32: the first to fall and
       the next to climb do it in the same sample. One earlier or later would show as a sample where
       only one of the two moves. */
    static const float lengths[] = {0.0833333f, 0.07f, 0.1f, 0.0181f, 0.3333333f, 0.0213271f};
    for (size_t i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        m = new_mixer();
        for (int note = 0; note < 4; note++) {
            ludo_voice_desc desc = held_level((float)note * lengths[i], lengths[i] - 0.004f);
            desc.amplitude = 0.25f;
            desc.amplitude_envelope.attack = 0.004f; /* 192 frames */
            (void)play(&m, desc);
        }
        render(&m, ROOM / 2);
        size_t met = 0;
        for (size_t frame = 192; met < 3 && frame < ROOM / 2; frame++) {
            if (fabsf(left(frame) - 0.25f) > 1e-6f) {
                LUDO_CHECK(fabs((double)left(frame) - 0.25 * (1.0 + 1.0 / 192.0 - 1.0 / 800.0)) <
                           1e-6);
                met++;
                frame += STEP;
            }
        }
        LUDO_CHECK(met == 3);
    }
}

/* ch6 5.4.10.1: what it does there is what `stop` does. */
static void a_hold_runs_the_release(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = held_level(0.0f, 0.5f);
    desc.amplitude_envelope = (ludo_adsr){0.25f, 0.25f, 0.5f, 0.25f};
    (void)play(&m, desc);
    render(&m, 2 * RATE);
    LUDO_CHECK(left(RATE / 4) == 1.0f && left(3 * RATE / 8) == 0.75f && left(RATE / 2) == 0.5f);
    LUDO_CHECK(left(3 * RATE / 4) == 0.5f && left(7 * RATE / 8) == 0.25f);
    LUDO_CHECK(silent(RATE, 2 * RATE) && m.count == 0);

    /* In the middle of its decay it goes on from the level it has reached. */
    desc.hold = 0.125f;
    (void)play(&m, desc);
    render(&m, RATE);
    LUDO_CHECK(left(3 * RATE / 8) == 0.75f && left(RATE / 2) == 0.375f);
    LUDO_CHECK(silent(5 * RATE / 8, RATE) && m.count == 0);

    /* A one-shot that has decayed to silence has ended (ch6 5.4.3.1), long before its hold. */
    desc.amplitude_envelope = (ludo_adsr){.decay = 0.125f};
    desc.hold = 1.0f;
    const ludo_voice_id gone = play(&m, desc);
    render(&m, RATE / 4);
    LUDO_CHECK(m.count == 0 && !ludo_mixer_is_live(&m, gone));
}

static void a_stop_comes_before_a_hold(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = held_level(0.0f, 0.5f);
    desc.amplitude_envelope.release = 1.0f;
    const ludo_voice_id id = play(&m, desc);
    render(&m, RATE / 4);
    ludo_mixer_stop(&m, id);
    render(&m, RATE);
    /* The end of its hold, a quarter of a second in, does not start the release again. */
    LUDO_CHECK(left(RATE / 4) == 0.75f && left(RATE / 2) == 0.5f && left(3 * RATE / 4) == 0.25f);
    LUDO_CHECK(m.count == 0);
}

/* ch6 5.4.9.2, 5.2.4. */
static void a_waiting_voice_is_there_and_can_be_stopped(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = held_level(0.5f, 0.25f);
    desc.amplitude_envelope.release = 1.0f; /* which it does not run either */
    ludo_voice_id id = play(&m, desc);
    LUDO_CHECK(ludo_mixer_is_live(&m, id) && !ludo_mixer_is_live(&m, id + 1));
    LUDO_CHECK(!ludo_mixer_is_live(&m, LUDO_HANDLE_NONE));
    render(&m, RATE / 2 - 1);
    LUDO_CHECK(silent(0, RATE / 2 - 1) && ludo_mixer_is_live(&m, id));
    ludo_mixer_stop(&m, id); /* a sample before its start */
    LUDO_CHECK(!ludo_mixer_is_live(&m, id));
    render(&m, 2 * RATE);
    LUDO_CHECK(silent(0, 2 * RATE) && m.count == 0);

    id = play(&m, desc);
    render(&m, RATE / 2 - 1);
    ludo_mixer_stop_all(&m);
    LUDO_CHECK(!ludo_mixer_is_live(&m, id));
    render(&m, 2 * RATE);
    LUDO_CHECK(silent(0, 2 * RATE) && m.count == 0);

    /* Its handle is gone from its note-off on, though its release is still heard. */
    id = play(&m, desc);
    render(&m, 3 * RATE / 4);
    LUDO_CHECK(ludo_mixer_is_live(&m, id));
    render(&m, 1);
    LUDO_CHECK(!ludo_mixer_is_live(&m, id) && m.count == 1);
}

static void a_waiting_voice_can_be_changed(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = level(0.5f);
    const ludo_voice_id id = play(&m, desc);
    render(&m, 100);
    ludo_mixer_set(&m, id,
                   &(ludo_voice_patch){
                       .has_amplitude = true, .amplitude = 0.25f, .has_pan = true, .pan = 1.0f});
    render(&m, RATE);
    LUDO_CHECK(silent(0, RATE / 2 - 100)); /* and from there on it has arrived */
    LUDO_CHECK(fabsf(right(RATE / 2 - 100) - 0.25f) < 1e-7f && right(RATE - 1) == right(RATE / 2));
}

static void a_pitch_envelope_decays_to_the_frequency(void) {
    /* 4800 Hz falling to 0 over 0.1 s: 240 cycles, and then it stands still. */
    ludo_mixer m = new_mixer();
    ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SAW, 0.0f, 1.0f);
    desc.pitch_envelope = (ludo_pitch_envelope){4800.0f, 0.1f};
    (void)play(&m, desc);
    render(&m, RATE / 5);
    int cycles = 0;
    for (size_t i = 1; i < RATE / 10; i++) {
        cycles += left(i - 1) < 0.0f && left(i) >= 0.0f;
    }
    LUDO_CHECK(cycles == 239 || cycles == 240);
    LUDO_CHECK(left(RATE / 10 + 1) == left(RATE / 5 - 1));

    /* An offset below the frequency runs the wave backwards, and stays in range. */
    desc.pitch_envelope = (ludo_pitch_envelope){-4800.0f, 0.1f};
    m = new_mixer();
    (void)play(&m, desc);
    render(&m, RATE / 5);
    bool bounded = true;
    for (size_t i = 0; i < RATE / 5; i++) {
        bounded = bounded && left(i) >= -1.0f && left(i) <= 1.0f;
    }
    LUDO_CHECK(bounded && left(1) < 0.0f);
}

/* A program cannot send these (ch6 5.7.8.2). The voice is silent, and the others are not. */
static void a_voice_that_is_not_a_number_is_silent(void) {
    static const ludo_pitch_envelope broken[] = {
        {INFINITY, 0.1f}, {-INFINITY, 0.1f}, {NAN, 0.1f}, {100.0f, INFINITY}, {100.0f, NAN}};
    for (size_t i = 0; i < sizeof broken / sizeof broken[0]; i++) {
        ludo_mixer m = new_mixer();
        ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SINE, 0.0f, 1.0f);
        desc.pitch_envelope = broken[i];
        ludo_voice_id id = play(&m, desc);
        (void)play(&m, voice_of(LUDO_WAVEFORM_SQUARE, 0.0f, 0.25f));
        render(&m, STEP);
        LUDO_CHECK(broken[i].start_offset == 100.0f || left(STEP - 1) == 0.25f);
        LUDO_CHECK(left(STEP - 1) > -1.0f);
        ludo_mixer_stop(&m, id);
        render(&m, STEP);
        LUDO_CHECK(m.count == 1);
    }
}

/* How often the host asks must not be heard. */
static void the_sound_does_not_depend_on_how_it_is_cut(void) {
    static float whole[2 * 5000];
    for (int pass = 0; pass < 2; pass++) {
        ludo_mixer m = new_mixer();
        ludo_voice_desc desc = voice_of(LUDO_WAVEFORM_SINE, 440.0f, 0.5f);
        desc.amplitude_envelope = (ludo_adsr){0.01f, 0.02f, 0.5f, 0.03f};
        desc.has_filter = true;
        desc.cutoff = 2000.0f;
        desc.resonance = 2.0f;
        desc.delay = 0.011f;
        desc.has_hold = true;
        desc.hold = 0.05f;
        ludo_voice_id id = play(&m, desc);
        ludo_mixer_set(&m, id,
                       &(ludo_voice_patch){.has_frequency = true,
                                           .frequency = 660.0f,
                                           .has_pan = true,
                                           .pan = 1,
                                           .has_cutoff = true,
                                           .cutoff = 300.0f});
        if (pass == 0) {
            ludo_mixer_render(&m, whole, 5000);
        } else {
            for (size_t at = 0, n = 0; at < 5000; at += n) {
                n = 1 + (at * 7) % 613;
                n = n < 5000 - at ? n : 5000 - at;
                ludo_mixer_render(&m, &sound[2 * at], n);
            }
        }
    }
    LUDO_CHECK(memcmp(whole, sound, sizeof whole) == 0);
}

LUDO_TEST_MAIN({
    waveforms_are_what_the_clause_says();
    noise_is_xorshift32();
    pan_is_constant_power();
    voices_are_summed_and_the_sum_is_clamped();
    there_is_no_voice_cap();
    a_filter_is_the_cookbooks();
    each_filter_keeps_its_own_part();
    a_patch_changes_the_filter();
    changes_ramp_over_one_step();
    stop_fades_over_one_step_and_the_handle_is_gone();
    a_release_runs_instead_of_the_fade();
    stop_all_cuts_a_release_too();
    every_voice_ends_when_a_program_starts_again();
    a_one_shot_ends_when_it_has_decayed_to_silence();
    a_delay_moves_a_voice_and_changes_nothing_else();
    a_hold_ends_a_voice_at_its_sample();
    two_notes_in_a_row_meet();
    a_hold_runs_the_release();
    a_stop_comes_before_a_hold();
    a_waiting_voice_is_there_and_can_be_stopped();
    a_waiting_voice_can_be_changed();
    a_pitch_envelope_decays_to_the_frequency();
    a_voice_that_is_not_a_number_is_silent();
    the_sound_does_not_depend_on_how_it_is_cut();
    ludo_arena_destroy(&arena);
})
