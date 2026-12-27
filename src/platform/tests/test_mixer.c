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

static void every_voice_ends_when_a_program_starts_again(void) {
    ludo_mixer m = new_mixer();
    ludo_voice_desc slow = voice_of(LUDO_WAVEFORM_SQUARE, 1000.0f, 1.0f);
    slow.amplitude_envelope.release = 2.0f;
    const ludo_voice_id held = play(&m, slow);
    ludo_mixer_stop(&m, play(&m, slow));
    ludo_mixer_fade_all(&m);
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
        ludo_voice_id id = play(&m, desc);
        ludo_mixer_set(&m, id,
                       &(ludo_voice_patch){
                           .has_frequency = true, .frequency = 660.0f, .has_pan = true, .pan = 1});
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
    changes_ramp_over_one_step();
    stop_fades_over_one_step_and_the_handle_is_gone();
    a_release_runs_instead_of_the_fade();
    every_voice_ends_when_a_program_starts_again();
    a_one_shot_ends_when_it_has_decayed_to_silence();
    a_pitch_envelope_decays_to_the_frequency();
    a_voice_that_is_not_a_number_is_silent();
    the_sound_does_not_depend_on_how_it_is_cut();
    ludo_arena_destroy(&arena);
})
