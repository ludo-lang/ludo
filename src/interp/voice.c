#include "voice.h"

#include <math.h>

/* A NaN fails the comparison, and an amplitude above 1.0 is legal (ch6 5.7.9). */
static bool audible(const ludo_voice_patch *of) {
    return !(of->has_frequency && (!isfinite(of->frequency) || of->frequency < 0.0f)) &&
           !(of->has_amplitude && !(of->amplitude >= 0.0f)) && !(of->has_pan && isnan(of->pan));
}

static const char INAUDIBLE[] =
    "a voice's frequency must be finite and not negative, its amplitude not negative, "
    "and none of its numbers NaN";

/* ch6 5.7.8.2. */
static bool well_shaped(const ludo_voice_desc *desc) {
    const float lengths_and_level[] = {desc->amplitude_envelope.attack,
                                       desc->amplitude_envelope.decay,
                                       desc->amplitude_envelope.sustain,
                                       desc->amplitude_envelope.release, desc->pitch_envelope.time};
    for (size_t i = 0; i < sizeof lengths_and_level / sizeof lengths_and_level[0]; i++) {
        if (!isfinite(lengths_and_level[i]) || lengths_and_level[i] < 0.0f) {
            return false;
        }
    }
    return isfinite(desc->pitch_envelope.start_offset);
}

static const char MISSHAPEN[] =
    "a voice's attack, decay, sustain, release and pitch_time must be finite and not "
    "negative, and its pitch_offset finite";

/* ch6 5.7.8.3, 5.10.6. */
static bool filters(const ludo_voice_patch *of, int32_t sample_rate) {
    const bool cutoff = of->cutoff > 0.0f && (double)of->cutoff < (double)sample_rate / 2.0;
    const bool resonance = of->resonance > 0.0f && isfinite(of->resonance);
    return (cutoff || !of->has_cutoff) && (resonance || !of->has_resonance);
}

static const char UNFILTERABLE[] = "a voice's cutoff must be above 0 and below half the sample "
                                   "rate, and its resonance finite and above 0";

const char *ludo_patch_problem(const ludo_voice_patch *patch, int32_t sample_rate) {
    return !audible(patch) ? INAUDIBLE : !filters(patch, sample_rate) ? UNFILTERABLE : NULL;
}

const char *ludo_voice_problem(const ludo_voice_desc *desc, int32_t sample_rate) {
    const ludo_voice_patch numbers = {.has_frequency = true,
                                      .frequency = desc->frequency,
                                      .has_amplitude = true,
                                      .amplitude = desc->amplitude,
                                      .has_pan = true,
                                      .pan = desc->pan,
                                      .has_cutoff = true,
                                      .cutoff = desc->cutoff,
                                      .has_resonance = true,
                                      .resonance = desc->resonance};
    const char *problem = ludo_patch_problem(&numbers, sample_rate);
    return problem != NULL ? problem : well_shaped(desc) ? NULL : MISSHAPEN;
}
