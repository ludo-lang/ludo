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

const char *ludo_patch_problem(const ludo_voice_patch *patch) {
    return audible(patch) ? NULL : INAUDIBLE;
}

const char *ludo_voice_problem(const ludo_voice_desc *desc) {
    const ludo_voice_patch numbers = {.has_frequency = true,
                                      .frequency = desc->frequency,
                                      .has_amplitude = true,
                                      .amplitude = desc->amplitude,
                                      .has_pan = true,
                                      .pan = desc->pan};
    const char *problem = ludo_patch_problem(&numbers);
    return problem != NULL ? problem : well_shaped(desc) ? NULL : MISSHAPEN;
}
