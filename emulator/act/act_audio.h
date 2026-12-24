/* act_audio.h — Actions X350 audio output wrapper.
 * The command sequence and planar PCM descriptor are derived from stock libgb1.so.
 * Accepted ioctl/syscall requests are not proof of audible hardware playback; verify on device.
 */
#ifndef ACT_AUDIO_H
#define ACT_AUDIO_H
#include <stddef.h>
#include <stdint.h>

#define AO_X_INIT   0x4d414f01u
#define AO_X_PLAY   0x4d414f02u
#define AO_X_PAUSE  0x4d414f03u
#define AO_X_P32    0x4d414f32u
#define AO_X_P33    0x4d414f33u
#define AO_X_QUERY  0x4d414f45u

typedef void (*act_audio_log_fn)(const char *line);
typedef struct act_audio {
    void *lib;
    void *ao;
    int started;
} act_audio;

int act_audio_start(act_audio *a, act_audio_log_fn log);
int act_audio_query(act_audio *a, int *rc, int *v);
/* Submit planar stereo: left/right each contain frames signed S16 values sign-extended to int32. */
int act_audio_data(act_audio *a, const int32_t *left, const int32_t *right, int d6, int frames);
void act_audio_stop(act_audio *a, act_audio_log_fn log);
typedef struct { uint32_t phase; } act_sine;
#define ACT_SINE_INC_440_44100 42852281U   /* round(440 * 2^32 / 44100) */
void act_sine_init(act_sine *s);
void act_sine_fill(act_sine *s, int16_t *dst, int frames);
#endif
