/* act_hal.h — HAL Jellix поверх ActSDK (µC/OS-II, ATS3603, X350/C350).
 *
 * Файл не включает заголовки SDK: чистую логику (маппинг путей, раскладка кнопок, обработка
 * событий клавиш) можно собрать и проверить на ПК (tests/test_act_hal.c). Всё, что вызывает
 * SDK, живёт в act_hal.c под #ifdef JX_TARGET_ACT.
 *
 * Метки в act_hal.c:  // VERIFIED-SDK  — сигнатура есть в заголовке SDK, индекс syscall есть в
 *                                         SYSCALL_TABLE_X350.csv (снят с прошивки);
 *                     // SDK-ONLY      — сигнатура есть в SDK, но индекса нет в таблице прошивки;
 *                     // UNVERIFIED    — поведение/единицы не подтверждены ничем (нужно железо).
 */
#ifndef JX_ACT_HAL_H
#define JX_ACT_HAL_H
#ifdef JX_TARGET_ACT
#include <types.h>
#endif
#include <stddef.h>
#include <stdint.h>
#include "../core/jx.h"
#include "../core/jx_storage.h"
#include "../core/jx_gfx.h"
#include "act_audio.h"

#define ACT_SD_VIRT   "/sd"        /* виртуальный корень, которым пользуется ядро Jellix */
#define ACT_SD_ROOT   "/mnt/card"  /* реальная точка монтирования SD (jlxtest.c, BOOT_ANALYSIS_NOTES) */
#define ACT_PATH_MAX  384

/* Размер экрана X350/C350: 480x320 — ПОДТВЕРЖДЕНО (T36/T39 на железе: видны обе линии Y272 и Y320; сцены (0,0,480,320) во всех .sty
 * штатных приложений). gui_get_client_rect/gui_wm_get_client_rect на X350 всегда возвращают мусор 0 0 4094 4094 — НЕ ВЫЗЫВАТЬ.
 * Окно создаётся константами (0,0,ACT_SCREEN_W,ACT_SCREEN_H). */
#ifndef ACT_SCREEN_W
#define ACT_SCREEN_W 480
#endif
#ifndef ACT_SCREEN_H
#define ACT_SCREEN_H 320
#endif
/* Как кадр оболочки (480x320) помещается на экран меньшей высоты: обрезка сверху/по центру/снизу (по вертикали). */
#define ACT_VIEW_CROP_TOP    0   /* показать строки 0..H-1 (теряется нижняя полоса оболочки) */
#define ACT_VIEW_CROP_CENTER 1
#define ACT_VIEW_CROP_BOTTOM 2   /* показать нижние H строк (теряется верх) */
#ifndef ACT_VIEW_MODE
#define ACT_VIEW_MODE ACT_VIEW_CROP_TOP
#endif
/* Значения совпадают с key_type_e из case/include/drv_map.h (проверяется _Static в act_hal.c). */
#define ACT_KT_DOWN      0x20000000u
#define ACT_KT_LONG      0x10000000u
#define ACT_KT_HOLD      0x08000000u
#define ACT_KT_SHORT_UP  0x04000000u
#define ACT_KT_LONG_UP   0x02000000u
#define ACT_KT_HOLD_UP   0x01000000u
#define ACT_KT_ALL_UP    (ACT_KT_SHORT_UP | ACT_KT_LONG_UP | ACT_KT_HOLD_UP)
#define ACT_REPEAT_MS    120u      /* минимум между автоповторами (KEY_TYPE_HOLD) */

/* Значения совпадают с key_val_e из psp_rel/include/key.h. */
#define ACT_KEY_PREV     0x01u
#define ACT_KEY_NEXT     0x02u
#define ACT_KEY_VOL      0x04u
#define ACT_KEY_VADD     0x08u
#define ACT_KEY_VSUB     0x10u
#define ACT_KEY_MENU     0x20u
#define ACT_KEY_OK       0x40u
#define ACT_KEY_RETURN   0x80u
#define ACT_KEY_TVOUT    0x100u
#define ACT_KEY_CAMERA   0x200u
#define ACT_KEY_PLAYBACK 0x400u
#define ACT_KEY_DELETE   0x800u

/* ---------- чистая логика (без SDK) ---------- */

/* "/sd" -> ACT_SD_ROOT, "/sd/a/b" -> ACT_SD_ROOT"/a/b". Отказ (-1): другой префикс, "\\", компоненты "." и "..",
 * не помещается в cap. */
int act_hal_map_path(const char *jx_path, char *out, size_t cap);

#define ACT_KEYMAP_MAX 48
typedef struct { uint32_t key_val; uint16_t mask; } act_keymap_entry;   /* mask — биты JX_BIT(JX_*) */
typedef struct { act_keymap_entry e[ACT_KEYMAP_MAX]; int n; } act_keymap;

/* Раскладка по умолчанию: 8 кнопок из комментария emulator_play.c (SDK) + UNVERIFIED-догадки для Y/X. */
void act_keymap_default(act_keymap *m);
/* Текст "KEY_PREV=UP" по строке, '#' — комментарий; несколько строк с одним ключом складываются (ИЛИ).
 * Строка "KEY_X=-" снимает все привязки ключа. Возвращает число принятых строк, -1 — плохие аргументы. */
int act_keymap_parse(act_keymap *m, const char *text, size_t len);
uint16_t act_keymap_lookup(const act_keymap *m, uint32_t key_val);
const char *act_key_name(uint32_t key_val);    /* "KEY_PREV" ... или NULL */

typedef struct { uint16_t raw; uint32_t last_repeat_ms; } act_input;
void act_input_init(act_input *in);
/* Одно событие GUI-клавиши (key_event_t.val/.type). Возвращает маску кнопок, ДЛЯ КОТОРЫХ НАДО СДЕЛАТЬ
 * ОДНО нажатие в оболочке (jxh_input): фронт DOWN, автоповтор HOLD (не чаще ACT_REPEAT_MS), либо «тап»,
 * если пришёл только *_UP без DOWN. in->raw — удерживаемые сейчас кнопки. */
uint16_t act_input_event(act_input *in, const act_keymap *m, uint32_t key_val, uint32_t key_type, uint32_t now_ms);

/* Какой кусок кадра fb_w x fb_h выводить на экран scr_w x scr_h: из (sx,sy) размером w x h в точку (dx,dy). */
typedef struct { int sx, sy, dx, dy, w, h; } act_view;
void act_view_calc(int fb_w, int fb_h, int scr_w, int scr_h, int mode, act_view *v);

/* ---------- HAL ---------- */
typedef struct act_hal {
    jx_fs_ops   fs;
    act_keymap  keymap;
    act_input   input;
    int         win, dc;            /* hwin / hdc из gui_wm_create_window / gui_dc_get */
    int         scr_w, scr_h;       /* размер экрана/окна (центрирование и обрезка кадра) */
    int         view_mode;          /* ACT_VIEW_CROP_* */
    uint16_t   *view_buf;           /* буфер обрезанного кадра (malloc, освобождается в shutdown) */
    size_t      view_cap;
    act_audio   au;                 /* вывод звука (act_audio.h, команды 0x4d414f00+N) */
    uint64_t    audio_dropped;      /* input frames lost after an audio syscall error */
    uint32_t    audio_rate;         /* source/core rate; device output is fixed at 44100 Hz */
    uint32_t    audio_phase;        /* rational resampler phase */
    uint32_t    audio_fill;         /* samples currently accumulated per channel */
    uint32_t    audio_cur;          /* index of the PCM buffer pair being filled (ring of 6: libsound may keep our pointers after audiout_data) */
    uint32_t    audio_calls;        /* number of audiout_data calls */
    uint32_t    audio_ms_max;       /* longest audiout_data call, ms */
    uint32_t    log_count, log_bytes;
    void       *dir;                /* кэш DIR* для fs.list (последовательный обход) */
    char        dir_path[ACT_PATH_MAX];
    uint32_t    dir_next;
} act_hal;

/* win/dc могут быть 0 (тогда video_present вернёт -1): удобно для проверки только fs/ввода. */
int  act_hal_init(act_hal *h, int win, int dc, int scr_w, int scr_h);
void act_hal_shutdown(act_hal *h);
const jx_fs_ops *act_hal_fs(act_hal *h);
void act_hal_load_keymap(act_hal *h);   /* перечитать /sd/jellix/keymap.txt (после появления карты) */
uint32_t act_hal_now_ms(void);                       /* get_ab_timer(), мс */
void act_hal_sleep_ms(uint32_t ms);                  /* usleep */
uint16_t act_hal_key_event(act_hal *h, uint32_t key_val, uint32_t key_type);   /* см. act_input_event */
uint16_t act_hal_input(const act_hal *h);            /* удерживаемые сейчас кнопки (JX_BIT) */
extern int g_hal_fix_black;
extern void (*g_hal_pre_update)(void);
extern int g_ao_thread, g_ao_prefill; extern uint32_t g_hal_au_under, g_hal_au_drop, g_hal_au_mind, g_hal_au_blk, g_hal_au_gapms, g_hal_au_gapmax;
uint16_t *act_hal_fbo_begin(int dx, int dy, int w, int h);
extern int g_hal_fbo_on; extern uint16_t *g_hal_cur_slot; extern int g_hal_cur_slot_w;
int act_hal_video_present_hw(act_hal *h, const jx_fb *fb, int ax, int ay, int aw, int ah);
int act_hal_fbo_open(act_hal *h); void act_hal_fbo_close(act_hal *h);
extern uint32_t g_hal_t_draw, g_hal_t_upd, g_hal_t_pre, g_hal_t_screen, g_hal_t_fix;
int  act_hal_key_server(act_hal *h, int enable);
void act_hal_fix_black(void *p, size_t npx);
int  act_hal_video_present(act_hal *h, const jx_fb *fb);   /* 0 / -1 */
int  act_hal_audio_open(act_hal *h, int rate, int channels);     /* делегирует act_audio_start (T37), см. act_audio.h */
size_t act_hal_audio_submit(act_hal *h, const int16_t *stereo, size_t frames);   /* interleaved S16 input -> planar int32 PCM at 44100 Hz */
int  act_hal_audio_set_volume(act_hal *h, int v);
int  act_hal_volume_to_dac(int v); /* UI 0..10 -> DAC 0..31; -1 invalid */
int  act_vol_get(act_hal *h);       /* current UI level 0..10, -1 on error */
int  act_hal_key_tone(act_hal *h, int on);   /* 0 = ответ получен */
int  act_vol_set(act_hal *h, int v);/* set UI level 0..10, 0 success */
int  act_vol_step(act_hal *h, int delta); /* new level 0..10, -1 on error */
void act_hal_audio_close(act_hal *h);
void act_hal_log(act_hal *h, int level, const char *message);
int  act_hal_set_brightness(act_hal *h, int level);  /* sys_set_lcd_backlight */
int  act_hal_clk_set(act_hal *h, unsigned min_level, unsigned max_level);   /* CLK_LOAD_* */
int  act_hal_clk_clear(act_hal *h, unsigned min_level, unsigned max_level);
int  act_hal_clk_get(act_hal *h, int out[5]);
int  act_hal_raw_keys(act_hal *h, int on);
int  act_hal_raw_mode(void);                        /* 1, если сырой режим сейчас включён */          /* 1: запретить системный key mapping (сырые коды L/R) */
int  act_hal_read_battery(act_hal *h, int *percent, int *charging, int *mv, unsigned *raw);   /* 0 ок; -2 нет батареи */        /* corepll, cclk, sclk, pclk, clk_level */
void act_hal_forbid_sleep(act_hal *h, int forbid);   /* screensaver + auto standby (+ timed shutdown) */
int  act_hal_set_auto_standby(act_hal *h, unsigned minutes); /* 0 = never; 1..1440 minutes */
int  act_hal_minutes_to_seconds(unsigned minutes, unsigned *seconds);
int  act_hal_set_screensaver_timeout(act_hal *h, unsigned minutes); /* 0 = never; 1..1440 minutes */
void act_hal_forbid_auto_standby(act_hal *h, int forbid);
void act_hal_forbid_screensaver(act_hal *h, int forbid);
#ifndef ACT_MANAGER_NAME
#define ACT_MANAGER_NAME "manager"      /* имя из дизассемблера launcher.app (T39); вариант SDK: APP_NAME_MANAGER */
#endif
/* Запуск приложения через manager: send_async_msg(manager, MSG_CREAT_APP, "<app> [arg]"), возврат сразу. 0 = сообщение отправлено, -1 = ошибка
 * аргументов. НЕ ПРОВЕРЕНО на железе. Формат content у штатного launcher для эмулятора (T39 п.6, по дизассемблеру, НЕ проверено): "<app> playing \"<путь к игре>\"" — вызывающий
 * передаёт arg = "playing \"/путь/игра.gb\"". */
int  act_hal_launch(act_hal *h, const char *app, const char *arg);
#endif
