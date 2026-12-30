/* $.audio (ch6 5): the mixer's sound, handed to an SDL audio stream once a turn.
   Nothing calls back: SDL's device thread only takes what is queued. */
#include "platform.h"

/* What is kept ahead of the device beyond the chunk it takes at once: this turn of
   the loop, and one that comes late. More is latency, and less is gaps. */
enum { STEPS_AHEAD = 2, FILL_FRAMES = 512, FRAME_BYTES = 2 * sizeof(float) };

/* SDL's clock and the device's drift apart. The position runs this much slow, more
   than any two crystals differ, so that what the device takes always corrects it. */
static const double POSITION_PACE = 0.999;

static bool open_device(platform_audio *a) {
    SDL_AudioSpec spec;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return false;
    }
    a->device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (a->device != 0 && SDL_GetAudioDeviceFormat(a->device, &spec, NULL)) {
        const SDL_AudioSpec ours = {.format = SDL_AUDIO_F32, .channels = 2, .freq = spec.freq};
        a->mixer.rate = spec.freq;
        a->stream = SDL_CreateAudioStream(&ours, &ours);
        if (a->stream != NULL && SDL_BindAudioStream(a->device, a->stream)) {
            return true;
        }
    }
    return false;
}

static void close_device(platform_audio *a) {
    SDL_DestroyAudioStream(a->stream);
    SDL_CloseAudioDevice(a->device);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    a->stream = NULL;
    a->device = 0;
}

/* A program is never told that there is no sound, and its cursor must still run
   (ch6 5.7.1), so a machine without a device gets SDL's silent one. */
bool ludo_audio_open(ludo_platform *p) {
    platform_audio *a = &p->audio;
    a->mixer = (ludo_mixer){.arena = &p->arena};
    if (!open_device(a)) {
        ludo_platform_log(p, "no audio device, running silent", SDL_GetError());
        close_device(a);
        (void)SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        bool opened = open_device(a);
        (void)SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
        if (!opened) {
            return false;
        }
    }
    a->position_at = SDL_GetTicksNS();
    return true;
}

void ludo_audio_close(ludo_platform *p) { close_device(&p->audio); }

/* The most the device takes at once, in our frames. Asked every time, because the
   player can change the device. */
static double device_chunk(const platform_audio *a) {
    SDL_AudioSpec spec;
    int frames = 0;
    if (!SDL_GetAudioDeviceFormat(a->device, &spec, &frames) || spec.freq <= 0) {
        return 0.0;
    }
    return (double)frames * a->mixer.rate / spec.freq;
}

/* SDL reports no play cursor (ADR-0057 5), only how much is still queued, which
   falls by a whole chunk at a time. What is heard is somewhere in the last chunk
   taken: at its start just after the device took it, and further on as time passes.
   So the position follows the clock, and is held between the two ends of that chunk.
   False if nothing is queued, when the far end is not known. */
static bool follow_device(platform_audio *a, double chunk) {
    const Uint64 now = SDL_GetTicksNS();
    const int queued = SDL_GetAudioStreamQueued(a->stream) / FRAME_BYTES;
    const double taken = (double)a->written - queued;
    a->position +=
        (double)(now - a->position_at) * a->mixer.rate / SDL_NS_PER_SECOND * POSITION_PACE;
    a->position_at = now;
    a->position = SDL_max(a->position, taken - chunk);
    if (queued <= 0) {
        return false;
    }
    a->position = SDL_min(a->position, taken);
    return true;
}

void ludo_audio_fill(ludo_platform *p) {
    platform_audio *a = &p->audio;
    const double chunk = device_chunk(a);
    if (!follow_device(a, chunk)) {
        /* The device ran out and played silence, which counts (ch6 5.7.2). SDL does not
           say how much. This is the most it can be: too few would leave the cursor
           out of step with the sound from here on. */
        a->written = SDL_max(a->written, (uint64_t)SDL_ceil(a->position + chunk));
    }
    const double ahead = chunk + (double)(STEPS_AHEAD * ludo_mixer_step(&a->mixer));
    const uint64_t until = (uint64_t)(a->position + ahead);
    while (a->written < until) {
        float sound[2 * FILL_FRAMES];
        const size_t frames = (size_t)SDL_min(until - a->written, (uint64_t)FILL_FRAMES);
        ludo_mixer_render(&a->mixer, sound, frames);
        if (!SDL_PutAudioStreamData(a->stream, sound, (int)frames * FRAME_BYTES)) {
            return; /* no memory: these frames are a gap */
        }
        a->written += frames;
    }
}

void ludo_audio_clear(ludo_platform *p) {
    platform_audio *a = &p->audio;
    if (SDL_GetAudioStreamQueued(a->stream) <= 0) {
        a->mixer.count = 0; /* nothing is heard, and a fade would be */
    }
    ludo_mixer_stop_all(&a->mixer);
}

static ludo_voice_id host_play(void *context, const ludo_voice_desc *desc) {
    ludo_platform *p = context;
    return ludo_mixer_play(&p->audio.mixer, desc);
}

static void host_stop(void *context, ludo_voice_id voice) {
    ludo_platform *p = context;
    ludo_mixer_stop(&p->audio.mixer, voice);
}

static void host_stop_all(void *context) {
    ludo_platform *p = context;
    ludo_mixer_stop_all(&p->audio.mixer);
}

static bool host_voice_is_live(void *context, ludo_voice_id voice) {
    ludo_platform *p = context;
    return ludo_mixer_is_live(&p->audio.mixer, voice);
}

static void host_set_voice(void *context, ludo_voice_id voice, const ludo_voice_patch *patch) {
    ludo_platform *p = context;
    ludo_mixer_set(&p->audio.mixer, voice, patch);
}

static uint64_t host_audio_cursor(void *context) {
    ludo_platform *p = context;
    (void)follow_device(&p->audio, device_chunk(&p->audio));
    return (uint64_t)p->audio.position;
}

void ludo_audio_wire(ludo_host *host) {
    host->play = host_play;
    host->stop = host_stop;
    host->stop_all = host_stop_all;
    host->voice_is_live = host_voice_is_live;
    host->set_voice = host_set_voice;
    host->audio_cursor = host_audio_cursor;
}
