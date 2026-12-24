/* jlxl_ui.h — переносимая часть лаунчера Jellix (рисует в RGB565-буфер, файлы через stdio/dirent).
 * Не зависит от ActSDK: на ПК собирается для проверки (host_test.c). */
#ifndef JLXL_UI_H
#define JLXL_UI_H
#include <stdint.h>
#include "../core/jx_gfx.h"

enum { JK_UP = 1, JK_DOWN, JK_LEFT, JK_RIGHT, JK_OK, JK_BACK, JK_PGUP, JK_PGDN, JK_FAV, JK_MENU };

typedef struct { char path[260]; char arg[300]; int is_rom; } jl_launch;

/* root — корень SD ("/mnt/card"), fb — кадр 480x320. */
void jl_init(const char *root, jx_fb *fb);
int  jl_card_ok(void);          /* корень SD открывается */
int  jl_res_try(void);          /* пробует загрузить шрифты; 1 — загружены */
int  jl_res_ok(void);
void jl_start(void);            /* чтение настроек, сканирование, главный экран (можно вызывать повторно) */
int  jl_started(void);
void jl_draw_wait(int secs);    /* заставка ожидания карты/ресурсов */
void jl_draw(void);
/* 1 — нужен запуск (заполнен out). dirty выставляется при любой реакции. */
int  jl_key(int key, jl_launch *out);
void jl_toast_ext(const char *msg);   /* короткое сообщение внизу экрана */
int  jl_dirty(void);
void jl_set_dirty(int v);
int  jl_first_run(jl_launch *out);       /* 1 — при первом запуске надо открыть мастер кнопок (заполнен out) */
void jl_set_hw(void (*f)(int bright, int vol));   /* применить яркость (0..5) и громкость (0..10); -1 = не менять */
void jl_set_present(void (*f)(void));   /* вызывается при долгих операциях (копирование), чтобы обновить экран */
const char *jl_log_line(void);  /* последняя диагностическая строка (для лога) или "" */
void jl_log_header(void);       /* версия, параметры запуска, настройки, системы — в лог (через логгер) */
void jl_wz_start(void);                 /* встроенный мастер кнопок */
int  jl_wz_active(void);
int  jl_wz_key(uint32_t val, uint32_t type, uint32_t now_ms);   /* с удержанием A = пропуск; 0 дальше, 1 готово, 2 отмена */
int  jl_wz_tick(uint32_t now_ms);        /* таймер: полоска удержания; 1/2 — шаг пропущен */
int  jl_wz_progress(void);
int  jl_wz_cancel_progress(void);
void jl_set_battery(int pct, int chg, int mv, unsigned raw, int none);
void jl_set_cpu(int mhz, int level);
void jl_set_redraw_ms(uint32_t ms);
int  jl_wz_feed(uint32_t val);          /* сырой код нажатой кнопки; 0 - дальше, 1 - готово (сохранить), 2 - отмена */
int  jl_wz_n(void); uint32_t jl_wz_val(int i); const char *jl_wz_btn(int i);
#endif
