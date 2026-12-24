/* One-second X350 audio diagnostic. Uses corrected planar PCM; when DAC volume
 * can be read, it temporarily raises it and restores it. GET_MUTE is undocumented. */
#ifdef JX_TARGET_ACT
#include <types.h>
#include "include_case.h"
#include "act_libs.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <ada.h>
#include "act_audio.h"

#define FRAMES 2113
#define BLOCKS 21
#define LOG_PATH "/mnt/card/jellix/audio_tone_test.log"

static FILE *g_log;
static int32_t left[FRAMES], right[FRAMES];
static int16_t interleaved[FRAMES * 2];
static act_audio audio;
static act_sine sine;
static void log_line(const char *s) {
    if (!g_log) g_log = fopen(LOG_PATH, "w");
    if (g_log) { const char *p = s ? s : ""; fwrite(p, 1, strlen(p), g_log); fputc('\n', g_log); fflush(g_log); }
}
static int dac_get(unsigned int *v) {
    FILE *f; int fd, rc;
    if (!v) return -1;
    f = fopen("/dev/ada", "r+"); if (!f) return -1;
    fd = fileno(f); if (fd < 0) { fclose(f); return -1; }
    rc = ioctl(fd, DACIO_GET_VOLUME, (int)(uintptr_t)v);
    fclose(f); if (rc < 0 || *v > 31u) return -1; return 0;
}
static int dac_set(unsigned int v) {
    FILE *f; int fd, rc; unsigned int got = 0;
    if (v > 31u) return -1;
    f = fopen("/dev/ada", "r+"); if (!f) return -1;
    fd = fileno(f); if (fd < 0) { fclose(f); return -1; }
    rc = ioctl(fd, DACIO_SET_MUTE, 0); /* no documented GET_MUTE; test leaves DAC unmuted */
    if (rc >= 0) rc = ioctl(fd, DACIO_SET_VOLUME, (int)v);
    if (rc >= 0) rc = ioctl(fd, DACIO_GET_VOLUME, (int)(uintptr_t)&got);
    fclose(f); return (rc >= 0 && got == v) ? 0 : -1;
}

int main(int argc, char **argv) {
    unsigned int old_volume = 0; int have_volume, volume_rc = -1;
    int init_rc, start_rc, block, i, rc, failed = 0; char line[160];
    log_line("JELLIX planar PCM test start; S16 samples sign-extended into separate int32 L/R arrays; rate=44100; tone=440Hz");
    if (!act_lib_init(log_line)) { log_line("act_lib_init=0"); if (g_log) fclose(g_log); return 2; }
    init_rc = applib_init(argc, (const char **)argv, APP_TYPE_GUI);
    snprintf(line, sizeof line, "applib_init=%d", init_rc); log_line(line);
    if (!init_rc) { act_lib_deinit(); if (g_log) fclose(g_log); return 2; }
    have_volume = dac_get(&old_volume) == 0;
    snprintf(line, sizeof line, "DACIO_GET_VOLUME rc=%d value=%u (range 0..31)", have_volume ? 0 : -1, old_volume); log_line(line);
    if (have_volume) {
        volume_rc = dac_set(31u);
        snprintf(line, sizeof line, "DACIO_SET_MUTE 0 + DACIO_SET_VOLUME 31 rc=%d; temporary max volume, mute cleared", volume_rc); log_line(line);
    } else log_line("DAC volume ioctl unavailable; tone test will use current system volume");

    start_rc = act_audio_start(&audio, log_line);
    snprintf(line, sizeof line, "audio_start=%d handle=%s", start_rc, audio.ao ? "open" : "NULL"); log_line(line);
    if (!audio.ao) { failed = 1; goto done; }
    act_sine_init(&sine);
    for (block = 0; block < BLOCKS; block++) {
        act_sine_fill(&sine, interleaved, FRAMES);
        for (i = 0; i < FRAMES; i++) {
            left[i] = (int32_t)interleaved[i * 2];
            right[i] = (int32_t)interleaved[i * 2 + 1];
        }
        rc = act_audio_data(&audio, left, right, 2, FRAMES);
        if (block == 0 || block == 1 || block == BLOCKS - 1) {
            snprintf(line, sizeof line, "planar block=%d samples_per_channel=%d rc=%d", block, FRAMES, rc); log_line(line);
        }
        if (rc != 0) failed = 1;
        usleep(48000);
    }
    log_line("blocks_submitted=21; duration_expected_about_1s");
done:
    act_audio_stop(&audio, log_line);
    if (have_volume && volume_rc == 0) {
        rc = dac_set(old_volume);
        snprintf(line, sizeof line, "DACIO_RESTORE_VOLUME %u rc=%d; DAC mute remains cleared (SDK has no documented GET_MUTE)", old_volume, rc); log_line(line);
        if (rc != 0) failed = 1;
    }
    log_line(failed ? "JELLIX planar PCM test end; ERROR" : "JELLIX planar PCM test end; calls accepted");
    if (g_log) { fclose(g_log); g_log = NULL; }
    applib_quit();
    return failed ? 1 : 0;
}
#endif
