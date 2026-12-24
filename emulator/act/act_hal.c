/* act_hal.c — реализация HAL Jellix поверх ActSDK. См. act_hal.h (метки VERIFIED-SDK / SDK-ONLY / UNVERIFIED). */
#include "act_hal.h"
#include <string.h>

/* ===================== чистая логика (без SDK) ===================== */

int act_hal_map_path(const char *path, char *out, size_t cap) {
    const char *rel; size_t i, root_n;
    if (!path || !out || cap == 0) return -1;
    if (strcmp(path, ACT_SD_VIRT) == 0) rel = "";
    else if (strncmp(path, ACT_SD_VIRT "/", 4) == 0) rel = path + 4;
    else return -1;
    for (i = 0; rel[i]; ++i) {
        if (rel[i] == '\\') return -1;
        if (rel[i] == '.' && (i == 0 || rel[i-1] == '/') &&
            (rel[i+1] == '/' || rel[i+1] == 0 || (rel[i+1] == '.' && (rel[i+2] == '/' || rel[i+2] == 0)))) return -1;
    }
    root_n = strlen(ACT_SD_ROOT);
    if (root_n + (rel[0] ? 1u : 0u) + strlen(rel) + 1u > cap) return -1;
    memcpy(out, ACT_SD_ROOT, root_n);
    if (rel[0]) { out[root_n] = '/'; strcpy(out + root_n + 1, rel); } else out[root_n] = 0;
    return 0;
}

/* Все имена из psp_rel/include/key.h (KEY_NULL=0 опущен). REVERSE3/4/16 пришли на X350 от физических кнопок (T39). */
static int g_raw_mode;
int act_hal_raw_mode(void) { return g_raw_mode; }
void act_test_set_raw(int on) { g_raw_mode = on ? 1 : 0; }
static const struct { const char *name; uint32_t val; } KEYS[] = {
    /* Raw key values captured from launcher_log_v14 on the target console.
     * Keep these aliases first so act_key_name() emits physical names. */
    {"KEY_RAW_R1", 0x0001}, {"KEY_RAW_L1", 0x0002},
    {"KEY_RAW_SELECT", 0x0004}, {"KEY_RAW_START", 0x0008},
    {"KEY_RAW_UP", 0x0010}, {"KEY_RAW_DOWN", 0x0020},
    {"KEY_RAW_LEFT", 0x0100}, {"KEY_RAW_RIGHT", 0x0200},
    {"KEY_RAW_A", 0x0400}, {"KEY_RAW_B", 0x0800},
    {"KEY_RAW_Y", 0x1000}, {"KEY_RAW_X", 0x2000},
    /* SDK symbolic aliases are retained for existing keymap.txt files. */
    {"KEY_PREV", 0x01},
    {"KEY_NEXT", 0x02},
    {"KEY_VOL", 0x04},
    {"KEY_VADD", 0x08},
    {"KEY_VSUB", 0x10},
    {"KEY_MENU", 0x20},
    {"KEY_OK", 0x40},
    {"KEY_RETURN", 0x80},
    {"KEY_TVOUT", 0x100},
    {"KEY_CAMERA", 0x200},
    {"KEY_PLAYBACK", 0x400},
    {"KEY_DELETE", 0x800},
    {"KEY_REVERSE3", 0x1000},
    {"KEY_REVERSE4", 0x2000},
    {"KEY_REVERSE5", 0x4000},
    {"KEY_REVERSE6", 0x8000},
    {"KEY_REVERSE7", 0x10000},
    {"KEY_REVERSE8", 0x20000},
    {"KEY_REVERSE9", 0x40000},
    {"KEY_REVERSE10", 0x80000},
    {"KEY_REVERSE11", 0x100000},
    {"KEY_REVERSE12", 0x200000},
    {"KEY_REVERSE13", 0x400000},
    {"KEY_REVERSE14", 0x800000},
    {"KEY_LOCK", 0x1000000},
    {"KEY_REVERSE16", 0x2000000}
};
#define NKEYS ((int)(sizeof KEYS / sizeof KEYS[0]))
static const char *const BTN_NAMES[JX_NBTN] = {
    "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "START", "SELECT", "VOLUP", "VOLDN"
};

int act_hal_minutes_to_seconds(unsigned minutes, unsigned *seconds) {
    if (!seconds || minutes > 1440u) return -1;
    *seconds = minutes * 60u;
    return 0;
}
int act_hal_volume_to_dac(int v) {
    if (v < 0 || v > 10) return -1;
    return (v * 31 + 5) / 10;
}

const char *act_key_name(uint32_t v) {
    int i; for (i = 0; i < NKEYS; i++) if (KEYS[i].val == v) return KEYS[i].name; return NULL;
}
static int keymap_slot(act_keymap *m, uint32_t v, int create) {
    int i;
    for (i = 0; i < m->n; i++) if (m->e[i].key_val == v) return i;
    if (!create || m->n >= ACT_KEYMAP_MAX) return -1;
    m->e[m->n].key_val = v; m->e[m->n].mask = 0; return m->n++;
}
static void km_add(act_keymap *m, uint32_t v, int btn) { int s = keymap_slot(m, v, 1); if (s >= 0) m->e[s].mask |= JX_BIT(btn); }

void act_keymap_default(act_keymap *m) {
    if (!m) return;
    memset(m, 0, sizeof *m);
    /* Verified raw values from launcher_log_v14.txt (physical console buttons). */
    km_add(m, 0x0010u, JX_UP);     km_add(m, 0x0020u, JX_DOWN);
    if (act_hal_raw_mode()) {
        /* Сырой режим [ПРОВЕРЕНО по логу]: ВЛЕВО=0x40, ВПРАВО=0x80; 0x100/0x200 — плечевые L1/R1 [ГИПОТЕЗА, уточнит мастер]. */
        km_add(m, 0x0040u, JX_LEFT);   km_add(m, 0x0080u, JX_RIGHT);
        km_add(m, 0x0100u, JX_L1);     km_add(m, 0x0200u, JX_R1);
    } else {
        km_add(m, 0x0100u, JX_LEFT);   km_add(m, 0x0200u, JX_RIGHT);
    }
    km_add(m, 0x0400u, JX_A);      km_add(m, 0x0800u, JX_B);
    km_add(m, 0x2000u, JX_X);      km_add(m, 0x1000u, JX_Y);
    km_add(m, 0x0002u, JX_L2);     km_add(m, 0x0001u, JX_R2);   /* VOL-/VOL+ (из лога X350) */
    km_add(m, 0x0008u, JX_START);  km_add(m, 0x0004u, JX_SELECT);
    /* R2/L2 and volume keys remain unassigned until raw values are captured. */
}

static int btn_from(const char *s, size_t n) {
    int i;
    for (i = 0; i < JX_NBTN; i++) if (strlen(BTN_NAMES[i]) == n && memcmp(BTN_NAMES[i], s, n) == 0) return i;
    return -1;
}
int act_keymap_parse(act_keymap *m, const char *t, size_t len) {
    const char *p = t, *end = t + len; int ok = 0; unsigned char seen[40];
    if (!m || (!t && len)) return -1;
    if (!t) return 0;
    memset(seen, 0, sizeof seen);
    while (p < end) {
        const char *ls = p, *le, *eq; int k, b, s;
        while (p < end && *p != '\n') p++;
        le = p; if (p < end) p++;
        if (le > ls && le[-1] == '\r') le--;
        if (ls >= le || *ls == '#') continue;
        for (eq = ls; eq < le && *eq != '='; eq++) {}
        if (eq == le) continue;
        for (k = 0; k < NKEYS; k++) if (strlen(KEYS[k].name) == (size_t)(eq - ls) && memcmp(KEYS[k].name, ls, (size_t)(eq - ls)) == 0) break;
        if (k == NKEYS) continue;
        if (eq + 1 == le) continue;
        if (le - (eq + 1) == 1 && eq[1] == '-') b = -2; else { b = btn_from(eq + 1, (size_t)(le - (eq + 1))); if (b < 0) continue; }
        s = keymap_slot(m, KEYS[k].val, 1); if (s < 0) continue;
        if (!seen[k]) { seen[k] = 1; m->e[s].mask = 0; }   /* строка файла заменяет умолчание для этого ключа */
        if (b >= 0) m->e[s].mask |= JX_BIT(b);
        ok++;
    }
    return ok;
}
uint16_t act_keymap_lookup(const act_keymap *m, uint32_t v) {
    int i; uint16_t r = 0;
    if (!m) return 0;
    for (i = 0; i < m->n; i++) if (m->e[i].key_val == v) r |= m->e[i].mask;
    return r;
}

void act_view_calc(int fb_w, int fb_h, int scr_w, int scr_h, int mode, act_view *v) {
    if (!v) return;
    v->w = fb_w < scr_w ? fb_w : scr_w;
    v->h = fb_h < scr_h ? fb_h : scr_h;
    v->sx = (fb_w - v->w) / 2;                                  /* по горизонтали — всегда по центру */
    v->sy = (mode == ACT_VIEW_CROP_BOTTOM) ? fb_h - v->h : (mode == ACT_VIEW_CROP_CENTER) ? (fb_h - v->h) / 2 : 0;
    v->dx = (scr_w - v->w) / 2; v->dy = (scr_h - v->h) / 2;     /* экран больше кадра -> по центру */
}

void act_input_init(act_input *in) { if (in) memset(in, 0, sizeof *in); }
uint16_t act_input_event(act_input *in, const act_keymap *m, uint32_t val, uint32_t type, uint32_t now) {
    uint16_t bit, edge = 0;
    if (!in || !m) return 0;
    bit = act_keymap_lookup(m, val);
    if (!bit) return 0;
    if (type == ACT_KT_DOWN) { edge = bit; in->raw |= bit;   /* DOWN всегда нажатие: отпускание могло потеряться */ in->last_repeat_ms = now; }
    else if (type == ACT_KT_LONG) { in->raw |= bit; }
    else if (type == ACT_KT_HOLD) { in->raw |= bit; if ((uint32_t)(now - in->last_repeat_ms) >= ACT_REPEAT_MS) { edge = bit; in->last_repeat_ms = now; } }
    else if (type == ACT_KT_SHORT_UP || type == ACT_KT_LONG_UP || type == ACT_KT_HOLD_UP) {
        if (!(in->raw & bit)) edge = bit;      /* пришёл только UP: считаем тапом */
        in->raw = (uint16_t)(in->raw & ~bit);
    }
    return edge;
}

/* ===================== часть, зависящая от SDK ===================== */
#ifdef JX_TARGET_ACT
#include "include_case.h"        /* как в jlxtest.c / calcul_scene.c: тянет include_psp.h, gui, applib */
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <stat.h>
#include <ada.h>
#include <sys/ioctl.h>
#include <pthread.h>

/* Значения констант ядра Jellix для клавиш обязаны совпадать с SDK — иначе ошибка компиляции (отрицательный размер массива). */
typedef char act_chk_kt_down[(ACT_KT_DOWN == KEY_TYPE_DOWN) ? 1 : -1];
typedef char act_chk_kt_long[(ACT_KT_LONG == KEY_TYPE_LONG) ? 1 : -1];
typedef char act_chk_kt_hold[(ACT_KT_HOLD == KEY_TYPE_HOLD) ? 1 : -1];
typedef char act_chk_kt_sup[(ACT_KT_SHORT_UP == KEY_TYPE_SHORT_UP) ? 1 : -1];
typedef char act_chk_kt_lup[(ACT_KT_LONG_UP == KEY_TYPE_LONG_UP) ? 1 : -1];
typedef char act_chk_kt_hup[(ACT_KT_HOLD_UP == KEY_TYPE_HOLD_UP) ? 1 : -1];
typedef char act_chk_k_prev[(ACT_KEY_PREV == KEY_PREV && ACT_KEY_NEXT == KEY_NEXT && ACT_KEY_VADD == KEY_VADD &&
                             ACT_KEY_VSUB == KEY_VSUB && ACT_KEY_MENU == KEY_MENU && ACT_KEY_OK == KEY_OK &&
                             ACT_KEY_RETURN == KEY_RETURN && ACT_KEY_TVOUT == KEY_TVOUT && ACT_KEY_CAMERA == KEY_CAMERA &&
                             ACT_KEY_PLAYBACK == KEY_PLAYBACK && ACT_KEY_DELETE == KEY_DELETE && ACT_KEY_VOL == KEY_VOL) ? 1 : -1];

/* get_ab_timer: в заголовках SDK НЕ объявлена; тип int и единица «мс» — из SDK-макроса DUMP_TIME (launcher.h:29). Заглушка в kmodule_api.a (2,92), есть в CSV.
 * На железе: vd. T35/T36 — используется приложениями, работает (clk_info и др.). */
extern int get_ab_timer(void);

#define ACT_LOG_FILE  ACT_SD_ROOT "/jlx_log.txt"      /* тот же файл, что у jlxtest */
#define ACT_LOG_MAX   262144u

/* ---------- файлы ----------
 * T39: stat() (6,18) НЕ используется для размера и существования: на X350 нет подтверждения раскладки struct stat. Размер — fopen("rb") +
 * fseek(SEEK_END) + ftell (эти вызовы работали на железе в jlxtest). stat остаётся только в fs_mtime (UNVERIFIED). */
static int fsize_fopen(const char *mapped, uint32_t *size) {
    FILE *f; long n;
    f = fopen(mapped, "rb"); if (!f) return -1;                       /* VERIFIED-HW (jlxtest: fopen) */
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }        /* VERIFIED-SDK (6,32) */
    n = ftell(f);                                                    /* VERIFIED-SDK (6,34) */
    fclose(f);
    if (n < 0) return -1;
    *size = (uint32_t)n; return 0;
}
static int fexists_fopen(const char *mapped) { FILE *f = fopen(mapped, "rb"); if (!f) return 0; fclose(f); return 1; }

static void dir_cache_close(act_hal *h) {
    if (h->dir) { closedir((DIR *)h->dir); h->dir = NULL; }
    h->dir_path[0] = 0; h->dir_next = 0;
}

/* Список: index-й элемент каталога без "." и ".." и без метки тома. 1 — есть, 0 — конец, -1 — ошибка.
 * Последовательный обход (index == предыдущий+1) не переоткрывает каталог. Размер файла — fsize_fopen, mtime — d_mtime (формат UNVERIFIED). */
static int fs_list(void *ctx, const char *dir, uint32_t index, char *name, size_t cap, int *is_dir, uint32_t *size, uint32_t *mtime) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX]; DIR *d; struct dirent *e; uint32_t n;
    if (!h || !name || !cap || !is_dir || !size || !mtime || act_hal_map_path(dir, p, sizeof p)) return -1;
    if (h->dir && h->dir_next == index && strcmp(h->dir_path, p) == 0) { d = (DIR *)h->dir; n = index; }
    else {
        dir_cache_close(h);
        d = opendir(p);                                              /* VERIFIED-SDK (6,42) */
        if (!d) return -1;
        n = 0;
        if (strlen(p) < sizeof h->dir_path) { h->dir = d; strcpy(h->dir_path, p); h->dir_next = 0; }
    }
    while ((e = readdir(d)) != NULL) {                               /* VERIFIED-SDK (6,43) */
        char child[ACT_PATH_MAX + 8]; size_t len;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (e->d_attrs & ATTR_VOLUME) continue;
        if (n++ != index) continue;
        len = strlen(e->d_name);
        if (len + 1 > cap) { if (h->dir == d) dir_cache_close(h); else closedir(d); return -1; }
        memcpy(name, e->d_name, len + 1);                            /* UNVERIFIED: кодировка имён (OEM/UTF-8/LFN) */
        *is_dir = (e->d_attrs & ATTR_DIRECTORY) ? 1 : 0;
        *size = 0; *mtime = (uint32_t)e->d_mtime;                    /* UNVERIFIED: формат d_mtime */
        if (!*is_dir && snprintf(child, sizeof child, "%s/%s", p, e->d_name) < (int)sizeof child) fsize_fopen(child, size);
        if (h->dir == d) h->dir_next = index + 1;
        else closedir(d);
        return 1;
    }
    if (h->dir == d) dir_cache_close(h); else closedir(d);
    return 0;
}
static int fs_read(void *ctx, const char *path, uint32_t off, uint8_t *dst, size_t cap, size_t *got) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX]; FILE *f; size_t n;
    if (got) *got = 0;
    if (!h || !dst || !got || act_hal_map_path(path, p, sizeof p)) return -1;
    f = fopen(p, "rb"); if (!f) return -1;                           /* VERIFIED-HW */
    if (off && fseek(f, (long)off, SEEK_SET) != 0) { fclose(f); return -1; }
    n = fread(dst, 1, cap, f);                                       /* VERIFIED-SDK (6,25); ошибку от EOF не отличить */
    fclose(f); *got = n; return 0;
}
static int fs_write(void *ctx, const char *path, const uint8_t *src, size_t n) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX]; FILE *f; int rc = 0;
    if (!h || (!src && n) || act_hal_map_path(path, p, sizeof p)) return -1;
    dir_cache_close(h);
    f = fopen(p, "wb"); if (!f) return -1;
    if (n && fwrite(src, 1, n, f) != n) rc = -1;                     /* VERIFIED-HW (запись лога/SD-теста работала) */
    if (fclose(f) != 0) rc = -1;                                     /* fflush(6,24)/fsync(6,11) не вызываем: нет в таблице прошивки */
    return rc;
}
static int fs_remove(void *ctx, const char *path) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX];
    if (!h || act_hal_map_path(path, p, sizeof p)) return -1;
    dir_cache_close(h);
    return remove(p) == 0 ? 0 : -1;                                  /* VERIFIED-SDK (6,7); для каталогов rmdir (6,16) не вызываем */
}
static int fs_rename(void *ctx, const char *a, const char *b) {
    act_hal *h = (act_hal *)ctx; char pa[ACT_PATH_MAX], pb[ACT_PATH_MAX];
    if (!h || act_hal_map_path(a, pa, sizeof pa) || act_hal_map_path(b, pb, sizeof pb)) return -1;
    dir_cache_close(h);
    /* jx_storage_atomic_write ждёт «rename поверх существующего». На FAT/этой libc такое может не работать (UNVERIFIED),
     * поэтому цель удаляется заранее (существование — через fopen, не stat): окно без файла между remove и rename — не атомарно. */
    if (fexists_fopen(pb) && remove(pb) != 0) return -1;
    return rename(pa, pb) == 0 ? 0 : -1;                             /* VERIFIED-SDK (6,8) */
}
static int fs_size(void *ctx, const char *path, uint32_t *size) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX];
    if (!h || !size || act_hal_map_path(path, p, sizeof p)) return -1;
    return fsize_fopen(p, size);
}
static int fs_mtime(void *ctx, const char *path, uint32_t *mtime) {
    act_hal *h = (act_hal *)ctx; char p[ACT_PATH_MAX]; struct stat st;
    if (!h || !mtime || act_hal_map_path(path, p, sizeof p) || stat(p, &st) != 0) return -1;
    *mtime = (uint32_t)st.st_mtime; return 0;                        /* UNVERIFIED: stat на X350 не проверялся, единица/эпоха неизвестны */
}

/* ---------- init / shutdown ---------- */
int act_hal_init(act_hal *h, int win, int dc, int scr_w, int scr_h) {
    uint8_t kb[1024]; size_t got = 0; uint32_t sz = 0;
    if (!h) return -1;
    memset(h, 0, sizeof *h);
    h->fs.list = fs_list; h->fs.read = fs_read; h->fs.write = fs_write; h->fs.rename = fs_rename;
    h->fs.remove = fs_remove; h->fs.size = fs_size; h->fs.mtime = fs_mtime; h->fs.ctx = h;
    act_keymap_default(&h->keymap); act_input_init(&h->input);
    h->win = win; h->dc = dc; h->scr_w = scr_w; h->scr_h = scr_h; h->view_mode = ACT_VIEW_MODE;
    /* необязательный файл раскладки: «KEY_PREV=UP» и т.д. (его делает мастер кнопок jlxtest6) */
    if (fs_size(h, ACT_SD_VIRT "/jellix/keymap.txt", &sz) == 0 && sz > 0 && sz < sizeof kb &&
        fs_read(h, ACT_SD_VIRT "/jellix/keymap.txt", 0, kb, sizeof kb, &got) == 0)
        act_keymap_parse(&h->keymap, (const char *)kb, got);
    return 0;
}
void act_hal_shutdown(act_hal *h) {
    if (!h) return;
    dir_cache_close(h);
    act_hal_audio_close(h);
    if (h->view_buf) { free(h->view_buf); h->view_buf = NULL; h->view_cap = 0; }
}
void act_hal_load_keymap(act_hal *h) {
    uint8_t kb[1024]; size_t got = 0; uint32_t sz = 0;
    if (!h) return;
    act_keymap_default(&h->keymap);
    if (fs_size(h, ACT_SD_VIRT "/jellix/keymap.txt", &sz) == 0 && sz > 0 && sz < sizeof kb &&
        fs_read(h, ACT_SD_VIRT "/jellix/keymap.txt", 0, kb, sizeof kb, &got) == 0) {
        int frw = 0; size_t i;
        for (i = 0; i + 7 < got; i++) if (!memcmp(kb + i, "# raw=", 6)) { frw = kb[i + 6] == '1'; break; }
        if (frw == g_raw_mode) act_keymap_parse(&h->keymap, (const char *)kb, got);   /* файл от другого режима кнопок не применяем */
    }
}
const jx_fs_ops *act_hal_fs(act_hal *h) { return h ? &h->fs : NULL; }

/* ---------- время / ввод ---------- */
uint32_t act_hal_now_ms(void) { return (uint32_t)get_ab_timer(); }    /* индекс (2,92) в CSV; единица «мс» — по SDK-макросу DUMP_TIME */
void act_hal_sleep_ms(uint32_t ms) { usleep(ms * 1000u); }            /* VERIFIED-SDK (7,132) */
uint16_t act_hal_key_event(act_hal *h, uint32_t key_val, uint32_t key_type) {
    if (!h) return 0;
    if (key_val == 0 && key_type == 0) return 0;                      /* «пустые» события val=0 type=0 приходят на X350 (T39) */
    return act_input_event(&h->input, &h->keymap, key_val, key_type, act_hal_now_ms());
}
uint16_t act_hal_input(const act_hal *h) { return h ? h->input.raw : 0; }

/* ---------- видео ---------- */
/* 0x0000 в gui_dc_draw_bitmap_ext(...,2) работает как прозрачный цвет (GUESS по фото) -> чёрный заменяем на 0x0001 (RGB565, неотличимо). */
int g_hal_fix_black = 1;
uint32_t g_hal_t_pre = 0, g_hal_t_screen = 0, g_hal_t_fix = 0;   /* v1.23: полосы+HUD / чистый gui_screen_update / fix_black */
uint32_t g_hal_t_draw = 0, g_hal_t_upd = 0;   /* накопленное время gui_dc_draw_bitmap_ext и gui_screen_update, мс */
void act_hal_fix_black(void *p, size_t npx) {
    uint32_t *w = (uint32_t *)p; size_t n = npx >> 1, i;
    if (!g_hal_fix_black) return;
    for (i = 0; i < n; i++) {
        uint32_t v = w[i];
        if ((v & 0xffffu) == 0u) v |= 1u;
        if ((v & 0xffff0000u) == 0u) v |= 0x10000u;
        w[i] = v;
    }
}
/* ---- v1.26: вывод кадра через /dev/fb (как штатный emulator.app, см. fbtest v4: ~24 мс на кадр, DMA, процессор свободен) ---- */
extern void *sys_mem_allocate(unsigned int size, unsigned int mem_flag);
extern int sys_mem_free(char *pbuf);
extern void *sys_get_phyaddr(char *pbuf);
#define FBO_SLOT_STRIDE 0x96400u
#define FBO_NSLOT 4
int g_hal_fbo_on = 0; uint16_t *g_hal_cur_slot = 0; int g_hal_cur_slot_w = 480;
static int s_fm_w = 480, s_fm_h = 320, s_fm_ax = 0, s_fm_ay = 0, s_fm_aw = 480, s_fm_ah = 320;
static int s_fbo_fd = -1, s_fbo_blend = 0, s_fbo_video = 0, s_fbo_cur = 0, s_fbo_w = 480, s_fbo_h = 320;
static char *s_fbo_pool = 0; static unsigned s_fbo_phys[FBO_NSLOT]; static int s_fbo_rect[FBO_NSLOT][4];
static void disp_thread_start(void); static void disp_thread_stop(void); extern int g_hal_disp_thread;
static act_hal *s_dt_h = 0; static volatile unsigned s_pend; static int s_dt_on;
#define L_DT(m) act_hal_log(s_dt_h, 0, m)
uint32_t g_hal_sub_wait = 0;
uint32_t g_hal_t_fbo = 0;
int act_hal_fbo_open(act_hal *h) {
    int info[11], bl[9], lst[2], cfg[11], area[4], arg, i, rc;
    if (!h || g_hal_fbo_on) return -1;
    s_fbo_w = h->scr_w > 0 ? h->scr_w : 480; s_fbo_h = h->scr_h > 0 ? h->scr_h : 320;
    if (s_fbo_w != 480 || s_fbo_h != 320) return -2;
    { static uint16_t *z; z = (uint16_t *)malloc(480u * 320u * 2u);                     /* GUI-слой чёрный = прозрачный (как штатный хост) */
      if (z && h->dc) { memset(z, 0, 480u * 320u * 2u); gui_dc_draw_bitmap_ext(h->dc, (unsigned char *)z, 0, 0, 480, 320, 2); gui_screen_update(); }
      if (z) free(z); }
    s_fbo_fd = open("/dev/fb", 2); if (s_fbo_fd < 0) return -3;
    memset(info, 0, sizeof info); rc = ioctl(s_fbo_fd, 0x4662, (int)(uintptr_t)info); if (rc != 0 || info[0] != 480 || info[1] != 320) { close(s_fbo_fd); s_fbo_fd = -1; return -4; }
    memset(bl, 0, sizeof bl); bl[6] = info[0]; bl[7] = info[1];
    rc = ioctl(s_fbo_fd, 0x4675, (int)(uintptr_t)bl); if (rc != 0) { close(s_fbo_fd); s_fbo_fd = -1; return -5; }
    lst[0] = 0; lst[1] = -1; rc = ioctl(s_fbo_fd, 0x4676, (int)(uintptr_t)lst); s_fbo_blend = 1;
    if (rc != 0) goto fail;
    s_fbo_pool = (char *)sys_mem_allocate(FBO_SLOT_STRIDE * FBO_NSLOT, 10); if (!s_fbo_pool) goto fail;
    memset(s_fbo_pool, 0, FBO_SLOT_STRIDE * FBO_NSLOT);
    for (i = 0; i < FBO_NSLOT; i++) { s_fbo_phys[i] = (unsigned)(uintptr_t)sys_get_phyaddr(s_fbo_pool + (size_t)i * FBO_SLOT_STRIDE); s_fbo_rect[i][0] = s_fbo_rect[i][1] = s_fbo_rect[i][2] = s_fbo_rect[i][3] = -1; if (!s_fbo_phys[i]) goto fail; }
    memset(cfg, 0, sizeof cfg); cfg[0] = 480; cfg[1] = 320; cfg[2] = 480; cfg[7] = 1;
    if (ioctl(s_fbo_fd, 0x5012, (int)(uintptr_t)cfg) != 0) goto fail;
    if (ioctl(s_fbo_fd, 0x4660, 0) != 0) goto fail;
    s_fbo_video = 1;
    arg = 3; ioctl(s_fbo_fd, 0x5013, arg);
    area[0] = 0; area[1] = 0; area[2] = 480; area[3] = 320; if (ioctl(s_fbo_fd, 0x5015, (int)(uintptr_t)area) != 0) goto fail;
    s_fbo_cur = 0; g_hal_fbo_on = 1; g_hal_fix_black = 0; s_dt_h = h; disp_thread_start(); return 0;
fail:
    act_hal_fbo_close(h); return -6;
}
void act_hal_fbo_close(act_hal *h) {
    int lst[2];
    (void)h; disp_thread_stop(); g_hal_fbo_on = 0; g_hal_cur_slot = 0; s_fm_w = 480; s_fm_h = 320; s_fm_ax = 0; s_fm_ay = 0; s_fm_aw = 480; s_fm_ah = 320;
    if (s_fbo_fd >= 0) {
        if (s_fbo_video) { ioctl(s_fbo_fd, 0x4661, 0); s_fbo_video = 0; }
        if (s_fbo_blend) { lst[0] = 0; lst[1] = -1; ioctl(s_fbo_fd, 0x4677, (int)(uintptr_t)lst); ioctl(s_fbo_fd, 0x4679, 0); s_fbo_blend = 0; }
    }
    if (s_fbo_pool) { sys_mem_free(s_fbo_pool); s_fbo_pool = 0; }
    if (s_fbo_fd >= 0) { close(s_fbo_fd); s_fbo_fd = -1; }
}
/* v1.27: аппаратное масштабирование: источник sw x sh (pitch=sw) растягивается железом в область {ax,ay,aw,ah} (fbtest v5: работает, ioctl 0 мс при паузе) */
static int fbo_mode(int sw, int sh, int ax, int ay, int aw, int ah) {
    int cfg[11], area[4], arg, i;
    if (sw == s_fm_w && sh == s_fm_h && ax == s_fm_ax && ay == s_fm_ay && aw == s_fm_aw && ah == s_fm_ah) return 0;
    if (s_dt_on) { int n = 0; while (s_pend && n++ < 100) usleep(300); usleep(25000); }   /* дождаться ioctl вывода */
    ioctl(s_fbo_fd, 0x4661, 0);
    memset(cfg, 0, sizeof cfg); cfg[0] = sw; cfg[1] = sh; cfg[2] = sw; cfg[7] = 1;
    if (ioctl(s_fbo_fd, 0x5012, (int)(uintptr_t)cfg) != 0) return -1;
    if (ioctl(s_fbo_fd, 0x4660, 0) != 0) return -1;
    arg = 3; ioctl(s_fbo_fd, 0x5013, arg);
    area[0] = ax; area[1] = ay; area[2] = aw; area[3] = ah;
    if (ioctl(s_fbo_fd, 0x5015, (int)(uintptr_t)area) != 0) return -1;
    s_fm_w = sw; s_fm_h = sh; s_fm_ax = ax; s_fm_ay = ay; s_fm_aw = aw; s_fm_ah = ah;
    for (i = 0; i < FBO_NSLOT; i++) s_fbo_rect[i][0] = s_fbo_rect[i][1] = s_fbo_rect[i][2] = s_fbo_rect[i][3] = -1;
    return 0;
}
static void fbo_submit(void);
extern void (*g_hal_pre_update)(void);
int act_hal_video_present_hw(act_hal *h, const jx_fb *fb, int ax, int ay, int aw, int ah) {
    int r; uint16_t *slot; uint32_t t1, t2, t3;
    if (!h || !g_hal_fbo_on || !fb || !fb->px || fb->w <= 0 || fb->h <= 0 || fb->w > 480 * 2 || fb->h > 480) return -1;
    if ((size_t)fb->w * (size_t)fb->h * 2u > FBO_SLOT_STRIDE) return -1;
    t1 = act_hal_now_ms();
    if (fbo_mode(fb->w, fb->h, ax, ay, aw, ah) != 0) return -1;
    slot = (uint16_t *)(s_fbo_pool + (size_t)s_fbo_cur * FBO_SLOT_STRIDE);
    for (r = 0; r < fb->h; r++) memcpy(slot + (size_t)r * (size_t)fb->w, fb->px + (size_t)r * (size_t)fb->stride, (size_t)fb->w * 2u);
    g_hal_cur_slot = slot; g_hal_cur_slot_w = fb->w;
    t2 = act_hal_now_ms(); g_hal_t_draw += t2 - t1;
    if (g_hal_pre_update) g_hal_pre_update();
    t3 = act_hal_now_ms(); g_hal_t_pre += t3 - t2;
    fbo_submit();
    g_hal_t_screen += act_hal_now_ms() - t3; g_hal_t_upd += act_hal_now_ms() - t2;
    return 0;
}
/* Заполнить следующий слот кадром (rect dx,dy,w,h из src) и вернуть его адрес (для HUD); отправка — act_hal_fbo_submit */
static void fbo_rect_prep(uint16_t *slot, int dx, int dy, int w, int h) {
    if (s_fbo_rect[s_fbo_cur][0] != dx || s_fbo_rect[s_fbo_cur][1] != dy || s_fbo_rect[s_fbo_cur][2] != w || s_fbo_rect[s_fbo_cur][3] != h) {
        if (w < 480 || h < 320) memset(slot, 0, 480u * 320u * 2u);
        s_fbo_rect[s_fbo_cur][0] = dx; s_fbo_rect[s_fbo_cur][1] = dy; s_fbo_rect[s_fbo_cur][2] = w; s_fbo_rect[s_fbo_cur][3] = h;
    }
}
/* v1.36: адрес строки dy в следующем слоте FBO, чтобы масштабировать прямо туда (без промежуточного буфера и копии). 0 — нельзя. */
uint16_t *act_hal_fbo_begin(int dx, int dy, int w, int h) {
    uint16_t *slot;
    if (!g_hal_fbo_on || dx != 0 || w != 480 || dy < 0 || h <= 0 || dy + h > 320) return 0;
    if (fbo_mode(480, 320, 0, 0, 480, 320) != 0) return 0;
    slot = (uint16_t *)(s_fbo_pool + (size_t)s_fbo_cur * FBO_SLOT_STRIDE);
    fbo_rect_prep(slot, dx, dy, w, h);
    return slot + (size_t)dy * 480u + (size_t)dx;
}
static void fbo_fill(const unsigned char *src, const act_view *v) {
    int r; uint16_t *slot = (uint16_t *)(s_fbo_pool + (size_t)s_fbo_cur * FBO_SLOT_STRIDE);
    g_hal_cur_slot = slot; g_hal_cur_slot_w = 480;
    if (src == (const unsigned char *)(slot + (size_t)v->dy * 480u + (size_t)v->dx) && v->w == 480) return;   /* v1.36: кадр уже масштабирован прямо в слот */
    fbo_rect_prep(slot, v->dx, v->dy, v->w, v->h);
    for (r = 0; r < v->h; r++) memcpy(slot + (size_t)(v->dy + r) * 480u + (size_t)v->dx, src + (size_t)r * (size_t)v->w * 2u, (size_t)v->w * 2u);
}
/* v1.38: ioctl 0x4667 блокируется до смены кадра (на NES ~11 мс ожидания на каждый показ). Отправляем его из отдельного потока: поток эмуляции
 * кладёт адрес слота в s_pend и продолжает считать. Слотов 4: показывается N-2, в ioctl N-1, ждёт N, пишется N+1. */
extern uint32_t g_hal_sub_wait;
int g_hal_disp_thread = 1; uint32_t g_hal_dt_sum = 0, g_hal_dt_n = 0, g_hal_dt_max = 0, g_hal_dt_min = 999;
static volatile int s_dt_run = 0, s_dt_exited = 1;
static void *disp_thread_fn(void *arg) {
    (void)arg; s_dt_exited = 0;
    while (s_dt_run) {
        unsigned p = s_pend;
        if (p) { unsigned upd[3]; uint32_t t0, d; upd[0] = p; upd[1] = 0; upd[2] = 0; s_pend = 0; t0 = act_hal_now_ms(); ioctl(s_fbo_fd, 0x4667, (int)(uintptr_t)upd); d = act_hal_now_ms() - t0; g_hal_dt_sum += d; g_hal_dt_n++; if (d > g_hal_dt_max) g_hal_dt_max = d; if (d < g_hal_dt_min) g_hal_dt_min = d; }
        else usleep(300);
    }
    s_dt_exited = 1; return 0;
}
static void disp_thread_start(void) {
    pthread_attr_t at; pthread_t tid; int rc;
    s_dt_on = 0; if (!g_hal_disp_thread) return;
    s_pend = 0; s_dt_run = 1; pthread_attr_init(&at); at.stacksize = 16 * 1024;
    rc = pthread_create(&tid, &at, disp_thread_fn, NULL);
    if (rc != 0) { s_dt_run = 0; L_DT("display thread: create failed -> ioctl in emu thread"); }
    else { s_dt_on = 1; L_DT("display thread started"); }
}
static void disp_thread_stop(void) {
    int n = 0; if (!s_dt_on) return;
    s_dt_run = 0; while (!s_dt_exited && n++ < 200) usleep(2000);
    s_dt_on = 0; s_pend = 0;
}
static void fbo_submit(void) {
    unsigned upd[3]; upd[0] = s_fbo_phys[s_fbo_cur]; upd[1] = 0; upd[2] = 0;
    if (s_dt_on) { int n = 0; uint32_t w0 = act_hal_now_ms(); while (s_pend && n++ < 100) usleep(300); g_hal_sub_wait += act_hal_now_ms() - w0; s_pend = upd[0]; }
    else ioctl(s_fbo_fd, 0x4667, (int)(uintptr_t)upd);
    s_fbo_cur = (s_fbo_cur + 1) % FBO_NSLOT;
}
void (*g_hal_pre_update)(void) = 0;   /* вызывается после отрисовки игры, перед gui_screen_update (поля, счётчик FPS) */
int act_hal_video_present(act_hal *h, const jx_fb *fb) {
    act_view v; const unsigned char *src; int r;
    if (!h || !fb || !fb->px || fb->w <= 0 || fb->h <= 0 || fb->stride < fb->w || h->dc == 0) return -1;
    if (fb->stride != fb->w) return -1;       /* gui_dc_draw_bitmap_ext берёт плотный буфер w*h*2 */
    act_view_calc(fb->w, fb->h, h->scr_w > 0 ? h->scr_w : fb->w, h->scr_h > 0 ? h->scr_h : fb->h, h->view_mode, &v);
    src = (const unsigned char *)fb->px;
    if (v.w != fb->w || v.h != fb->h) {       /* кадр больше экрана: копируем нужный кусок (при 480x320 на 480x320 не происходит) */
        size_t need = (size_t)v.w * (size_t)v.h * 2u;
        if (h->view_cap < need) {
            uint16_t *nb = (uint16_t *)malloc(need);
            if (!nb) return -1;
            if (h->view_buf) free(h->view_buf);
            h->view_buf = nb; h->view_cap = need;
        }
        for (r = 0; r < v.h; r++)
            memcpy(h->view_buf + (size_t)r * (size_t)v.w, fb->px + (size_t)(v.sy + r) * (size_t)fb->stride + (size_t)v.sx, (size_t)v.w * 2u);
        src = (const unsigned char *)h->view_buf;
    }
    if (g_hal_fbo_on) {
        uint32_t t1 = act_hal_now_ms(), t2, t3;
        if (fbo_mode(480, 320, 0, 0, 480, 320) != 0) return -1;
        fbo_fill(src, &v);
        t2 = act_hal_now_ms(); g_hal_t_draw += t2 - t1;
        if (g_hal_pre_update) g_hal_pre_update();
        t3 = act_hal_now_ms(); g_hal_t_pre += t3 - t2;
        fbo_submit();
        g_hal_t_screen += act_hal_now_ms() - t3; g_hal_t_upd += act_hal_now_ms() - t2;
        return 0;
    }
    /* VERIFIED-HW (T35/T36): gui_dc_draw_bitmap_ext(hdc, buffer, x, y, w, h, 2) показывает RGB565-буфер; gui_screen_update (3,60). */
    { uint32_t tf0 = act_hal_now_ms(), t1, t2, t3, t4;
      if ((((uintptr_t)src) & 3u) == 0u) act_hal_fix_black((void *)src, (size_t)v.w * (size_t)v.h);
      t1 = act_hal_now_ms(); g_hal_t_fix += t1 - tf0;
      gui_dc_draw_bitmap_ext(h->dc, (unsigned char *)src, v.dx, v.dy, v.w, v.h, 2);
      t2 = act_hal_now_ms(); g_hal_t_draw += t2 - t1;
      if (g_hal_pre_update) g_hal_pre_update();
      t3 = act_hal_now_ms(); g_hal_t_pre += t3 - t2;
      gui_screen_update();
      t4 = act_hal_now_ms(); g_hal_t_screen += t4 - t3; g_hal_t_upd += t4 - t2; }
    return 0;
}

/* PCM-буферы звука: выровнены по 32 байта, строка кратна 32 байтам (кэш-линия); v1.13 держал их внутри act_hal со сдвигом +4 и звук завис. */
#define AUD_N 2113u
#define AUD_STRIDE 2144u
int g_ao_ring = 1;
static uint32_t s_aud_l[6][AUD_STRIDE] __attribute__((aligned(32)));
static uint32_t s_aud_r[6][AUD_STRIDE] __attribute__((aligned(32)));

/* ---------- звук: см. act_audio.[ch] (T37). Команды прошивки 0x4d414f00+N, НЕ константы sound.h ---------- */
static int32_t s_rs_pl = 0, s_rs_pr = 0;   /* состояние ресемплера; сбрасывается в act_hal_audio_open (идея из ревью ChatGPT 04) */
static void audio_thread_start(act_hal *h);
static void audio_thread_stop(void);
int act_hal_audio_open(act_hal *h, int rate, int channels) {
    int rc;
    if (!h || rate <= 0 || channels != 2) return -1;
    rc = act_audio_start(&h->au, NULL);
    if (rc != 0) { act_audio_stop(&h->au, NULL); return -1; }
    h->audio_rate = (uint32_t)rate;
    h->audio_phase = 0; s_rs_pl = 0; s_rs_pr = 0;
    h->audio_fill = 0;
    h->audio_cur = 0;
    audio_thread_start(h);
    return 0;
}
/* v1.26: звук отдаётся отдельным потоком через кольцо из 6 блоков, чтобы долгие кадры (вывод, ядро) не прерывали звук. */
int g_ao_thread = 1, g_ao_prefill = 3;
uint32_t g_hal_au_under = 0, g_hal_au_drop = 0, g_hal_au_mind = 99, g_hal_au_blk = 0, g_hal_au_gapms = 0, g_hal_au_gapmax = 0; /* v1.31 диагностика звука */
static volatile uint32_t s_at_w = 0, s_at_r = 0; static volatile int s_at_run = 0, s_at_exited = 1;
static act_hal *s_at_h = 0;
static uint32_t s_gap_t0 = 0;
static void *audio_thread_fn(void *arg) {
    int primed = 0; (void)arg; s_at_exited = 0;
    while (s_at_run) {
        uint32_t avail = s_at_w - s_at_r;
        if (!primed) { if (avail >= (uint32_t)g_ao_prefill) primed = 1; else { usleep(2000); continue; } }
        if (avail == 0) { primed = 0; g_hal_au_under++; s_gap_t0 = act_hal_now_ms(); usleep(2000); continue; }
        if (s_gap_t0) { uint32_t gd = act_hal_now_ms() - s_gap_t0; g_hal_au_gapms += gd; if (gd > g_hal_au_gapmax) g_hal_au_gapmax = gd; s_gap_t0 = 0; }
        if (avail < g_hal_au_mind) g_hal_au_mind = avail;
        g_hal_au_blk++;
        { uint32_t sl = s_at_r % 6u, t0 = act_hal_now_ms(), dt; int rc;
          rc = act_audio_data(&s_at_h->au, (const int32_t *)s_aud_l[sl], (const int32_t *)s_aud_r[sl], 2, 2113);
          dt = act_hal_now_ms() - t0; if (dt > s_at_h->audio_ms_max) s_at_h->audio_ms_max = dt;
          s_at_h->audio_calls++; if (rc != 0) s_at_h->audio_dropped += 2113u;
          s_at_r++; }
    }
    s_at_exited = 1; return 0;
}
static void audio_thread_start(act_hal *h) {
    pthread_attr_t at; pthread_t tid; int rc;
    if (!g_ao_thread || s_at_run) return;
    s_at_h = h; s_at_w = s_at_r = 0; s_at_run = 1;
    pthread_attr_init(&at); at.stacksize = 16 * 1024;
    rc = pthread_create(&tid, &at, audio_thread_fn, NULL);
    if (rc != 0) { s_at_run = 0; act_hal_log(h, 0, "audio thread: create failed, звук в основном потоке"); }
    else act_hal_log(h, 0, "audio thread started");
}
static void audio_thread_stop(void) {
    int n = 0; if (!s_at_run) return;
    s_at_run = 0; while (!s_at_exited && n++ < 200) usleep(2000);
}
static void audio_emit(act_hal *h, int32_t l, int32_t r) {
    if (h->audio_fill < 2113u) { s_aud_l[h->audio_cur][h->audio_fill] = (uint32_t)l; s_aud_r[h->audio_cur][h->audio_fill] = (uint32_t)r; h->audio_fill++; }
    if (h->audio_fill == 2113u && s_at_run) {
        if (s_at_w - s_at_r >= 6u) { g_hal_au_drop++; h->audio_fill = 0; }        /* кольцо полно: блок теряем */
        else { s_at_w++; h->audio_cur = s_at_w % 6u; h->audio_fill = 0; }
        return;
    }
    if (h->audio_fill == 2113u) {
        int rc; uint32_t t0 = act_hal_now_ms(), dt;
        if (h->audio_calls < 6u) { char b[120]; snprintf(b, sizeof b, "audiout_data #%u begin L=%p R=%p", (unsigned)h->audio_calls, (void *)s_aud_l[h->audio_cur], (void *)s_aud_r[h->audio_cur]); act_hal_log(h, 0, b); }
        rc = act_audio_data(&h->au, (const int32_t *)s_aud_l[h->audio_cur], (const int32_t *)s_aud_r[h->audio_cur], 2, 2113);
        dt = act_hal_now_ms() - t0; if (dt > h->audio_ms_max) h->audio_ms_max = dt;
        if (h->audio_calls < 6u) { char b[80]; snprintf(b, sizeof b, "audiout_data #%u end rc=%d %ums", (unsigned)h->audio_calls, rc, (unsigned)dt); act_hal_log(h, 0, b); }
        h->audio_calls++;
        if (rc != 0) h->audio_dropped += 2113u;
        h->audio_fill = 0;
        h->audio_cur = (h->audio_cur + 1u) % (uint32_t)(g_ao_ring < 1 ? 1 : (g_ao_ring > 6 ? 6 : g_ao_ring));
    }
}
/* Ресемплер в 44100 Гц с ЛИНЕЙНОЙ интерполяцией (раньше было «ближайший отсчёт» — на 22050/32040 Гц это давало резкий дребезжащий призвук). */
size_t act_hal_audio_submit(act_hal *h, const int16_t *stereo, size_t frames) {
    int32_t pl = s_rs_pl, pr = s_rs_pr; uint32_t pos = h ? h->audio_phase : 0u;
    size_t i; uint32_t step;
    if (!h || !stereo || !h->au.started || h->audio_rate == 0) return 0;
    step = (h->audio_rate * 65536u) / 44100u;
    if (step == 0u) return 0;
    for (i = 0; i < frames; i++) {
        int32_t cl = stereo[i * 2u], cr = stereo[i * 2u + 1u];
        while (pos < 65536u) {
            int32_t f = (int32_t)(pos >> 8);
            audio_emit(h, pl + (((cl - pl) * f) >> 8), pr + (((cr - pr) * f) >> 8));
            pos += step;
        }
        pos -= 65536u; pl = cl; pr = cr;
    }
    h->audio_phase = pos; s_rs_pl = pl; s_rs_pr = pr;
    return frames;
}
static int ada_volume_get_raw(unsigned int *out) {
    FILE *f; int fd, rc;
    if (!out) return -1;
    f = fopen("/dev/ada", "r+");
    if (!f) return -1;
    fd = fileno(f);
    if (fd < 0) { fclose(f); return -1; }
    rc = ioctl(fd, DACIO_GET_VOLUME, (int)(uintptr_t)out);
    fclose(f);
    if (rc < 0 || *out > 31u) return -1;
    return 0;
}
/* Громкость и батарея у штатной прошивки живут в msg_serv.app (он держит /dev/ada и /dev/charge открытыми), поэтому из других приложений
 * они доступны только сообщениями. Номера — из DWARF msg_serv.app: SET_VOLUME 4019, GET_VOLUME 4020, GET_HW_STATUS 4023.
 * Уровень msg_serv: 0..40 (VOICE_MAX_VOLUME в config.bin); наш интерфейс 0..10. */
#define JX_MSG_SET_VOLUME 4019
#define JX_MSG_GET_VOLUME 4020
#define JX_MSG_GET_HW_STATUS 4023
#define JX_MSG_SET_KEY_TONE_ON 4001
#define JX_MSG_SET_KEY_TONE_ENABLE 4002
static int g_ms_logged = 0; static act_hal *g_ms_h = 0;
static int msg_serv_call(int type, const int *in, int nin, int *out, int nout) {
    static const char *const names[2] = { "msg_serv.app", "msg_serv" };
    static int good = -1; int i, lo, hi;
    msg_apps_t msg; msg_reply_t rep; struct timespec to;
    lo = good >= 0 ? good : 0; hi = good >= 0 ? good + 1 : 2;
    for (i = lo; i < hi; i++) {
        memset(&msg, 0, sizeof msg); memset(&rep, 0, sizeof rep);
        msg.type = (msg_apps_type_e)type;
        if (in && nin > 0) memcpy(msg.content, in, (size_t)nin * 4u);
        to.tv_sec = 1; to.tv_nsec = 0;
        if (send_sync_msg(names[i], &msg, &rep, &to)) {
            good = i;
            if (out && nout > 0) memcpy(out, rep.content, (size_t)nout * 4u);
            if (g_ms_logged < 12) { char b[96]; g_ms_logged++; snprintf(b, sizeof b, "msg_serv %d via %s ok reply.type=%d c0=%d", type, names[i], (int)rep.type, out ? out[0] : 0); act_hal_log(g_ms_h, 0, b); }
            return 0;
        }
    }
    if (g_ms_logged < 12) { char b[64]; g_ms_logged++; snprintf(b, sizeof b, "msg_serv %d: no reply", type); act_hal_log(g_ms_h, 0, b); }
    return -1;
}
/* Сервер клавиш msg_serv: msg 4036 с int enable (VERIFIED по msg_key_server_enable штатного эмулятора, 0x688095c8). enable=0 — msg_serv перестаёт читать /dev/key,
 * тогда приложение может читать его само. ОБЯЗАТЕЛЬНО вернуть enable=1 при выходе, иначе кнопки в других приложениях не работают до перезагрузки. */
int act_hal_key_server(act_hal *h, int enable) {
    int v = enable ? 1 : 0, out[2] = { 0, 0 }; if (h) g_ms_h = h;
    return msg_serv_call(4036, &v, 1, out, 1);
}
int act_vol_get(act_hal *h) {
    int lvl = -1; if (h) g_ms_h = h;
    if (msg_serv_call(JX_MSG_GET_VOLUME, NULL, 0, &lvl, 1) == 0 && lvl >= 0 && lvl <= 63) return (lvl * 10 + 20) / 40 > 10 ? 10 : (lvl * 10 + 20) / 40;
    { unsigned int raw = 0; if (ada_volume_get_raw(&raw) == 0) return (int)((raw * 10u + 15u) / 31u); }
    return -1;
}
int act_vol_set(act_hal *h, int v) {
    int lvl, res = 0; if (h) g_ms_h = h;
    if (v < 0) v = 0; if (v > 10) v = 10;
    lvl = v * 4;
    if (msg_serv_call(JX_MSG_SET_VOLUME, &lvl, 1, &res, 1) == 0) return 0;
    {
        FILE *f; int fd, rc, raw; unsigned int got = 0;
        raw = act_hal_volume_to_dac(v); if (raw < 0) return -1;
        f = fopen("/dev/ada", "r+"); if (!f) return -1;
        fd = fileno(f); if (fd < 0) { fclose(f); return -1; }
        rc = ioctl(fd, DACIO_SET_VOLUME, raw); if (rc >= 0) rc = ioctl(fd, DACIO_GET_VOLUME, (int)(uintptr_t)&got);
        fclose(f); return (rc >= 0 && got == (unsigned int)raw) ? 0 : -1;
    }
}
int act_vol_step(act_hal *h, int delta) {
    int v = act_vol_get(h);
    if (v < 0) return -1;
    v += delta; if (v < 0) v = 0; if (v > 10) v = 10;
    return act_vol_set(h, v) == 0 ? v : -1;
}
int act_hal_audio_set_volume(act_hal *h, int v) { return act_vol_set(h, v); }
void act_hal_audio_close(act_hal *h) { audio_thread_stop(); if (h) act_audio_stop(&h->au, NULL); }

/* ---------- лог ---------- */
void (*g_hal_log_hook)(const char *) = 0;
void act_hal_log(act_hal *h, int level, const char *message) {
    FILE *f; char pre[12];
    if (!h || !message) return;
    if (g_hal_log_hook) { g_hal_log_hook(message); return; }
    ++h->log_count;
    if (h->log_bytes >= ACT_LOG_MAX) return;
    f = fopen(ACT_LOG_FILE, "a"); if (!f) return;
    sprintf(pre, "[%d] ", level);
    fputs(pre, f); fputs(message, f); fputs("\n", f);                 /* fputs (6,29): на железе работает (jlxtest/T35 использовали) */
    h->log_bytes += (uint32_t)(strlen(message) + 6u);
    fclose(f);
}


/* ---------- сырые клавиши (отключить системный key mapping) ----------
 * Штатный эмулятор вызывает sys_forbid_key_mapping(1) (syscall 18,185 — в SDK-заголовках его нет).
 * msg_serv переводит часть физических кодов (плечевые L/R приходят как «влево/вправо»); при запрете перевода
 * приходят настоящие коды драйвера /dev/key. */
__asm__(".text\n.set noreorder\n.globl jx_sys_forbid_key_mapping\n.type jx_sys_forbid_key_mapping,@function\n"
        "jx_sys_forbid_key_mapping:\n lui $3,0x12\n ori $3,$3,0xb9\n syscall\n jr $31\n nop\n.set reorder\n");
extern int jx_sys_forbid_key_mapping(int on);
int act_hal_raw_keys(act_hal *h, int on) {
    int rc = jx_sys_forbid_key_mapping(on ? 1 : 0);
    g_raw_mode = on ? 1 : 0;
    if (h) act_hal_load_keymap(h);          /* раскладка зависит от режима */
    return rc;
}

/* ---------- батарея: /dev/charge ---------- */
#include "charge.h"
#ifndef CHARGE_IOGET_BATTERY_SHOW_LOGIC
#define CHARGE_IOGET_BATTERY_SHOW_LOGIC (CHARGE_BASE + 11)
#endif
/* Таблица msg_serv.app (voltage_map): код АЦП -> милливольты (LI325=0x4e ... LI430=0x7b), шаг ~23.5 мВ на код. */
static int adc_to_mv(unsigned code) {
    static const struct { unsigned c; int mv; } T[] = { {0x4e,3250},{0x51,3300},{0x55,3400},{0x59,3500},{0x5d,3600},{0x62,3700},
        {0x66,3800},{0x6a,3900},{0x6e,4000},{0x73,4100},{0x77,4200},{0x7b,4300} };
    int i; const int n = (int)(sizeof T / sizeof T[0]);
    if (code <= T[0].c) return T[0].mv - (int)(T[0].c - code) * 24;
    for (i = 1; i < n; i++) if (code <= T[i].c) return T[i-1].mv + (int)((code - T[i-1].c) * (unsigned)(T[i].mv - T[i-1].mv) / (T[i].c - T[i-1].c));
    return T[n-1].mv + (int)(code - T[n-1].c) * 24;
}
static int act_hal_read_battery_dev(int *percent, int *charging, int *mv, unsigned *raw) {
    act_hal *h = 0;
    FILE *dev; int fd, rc, rc2, rc3; unsigned int logic = 0, adc = 0; charge_status_t state = CHARGE_STOP; (void)h;
    if (!percent || !charging || !mv) return -1;
    dev = fopen("/dev/charge", "r+b"); if (!dev) return -1;
    fd = fileno(dev); if (fd < 0) { (void)fclose(dev); return -1; }
    rc = ioctl(fd, CHARGE_IOGET_BATTERY_SHOW_LOGIC, (int)(uintptr_t)&logic);
    rc2 = ioctl(fd, CHARGE_IOGET_STATE, (int)(uintptr_t)&state);
    rc3 = ioctl(fd, CHARGE_IOGET_BATTERY, (int)(uintptr_t)&adc);
    (void)fclose(dev);
    if (rc2 >= 0 && (state & CHARGE_NO_BATTERY)) return -2;
    if (rc < 0 && rc3 < 0) return -1;
    if (rc >= 0) { if (logic == 0xffu) logic = 100u; if (logic > 100u) logic = 100u; *percent = (int)logic; } else *percent = -1;
    *charging = (rc2 >= 0 && (state & (CHARGE_CHARGING | CHARGE_FULL))) ? 1 : 0;
    *mv = rc3 >= 0 ? adc_to_mv(adc) : 0;
    if (raw) *raw = rc3 >= 0 ? adc : 0xffffffffu;
    return 0;
}
int act_hal_read_battery(act_hal *h, int *percent, int *charging, int *mv, unsigned *raw) {
    int hw[10]; int i; static int logged = 0; if (h) g_ms_h = h;
    if (!percent || !charging || !mv) return -1;
    for (i = 0; i < 10; i++) hw[i] = 0;
    if (msg_serv_call(JX_MSG_GET_HW_STATUS, NULL, 0, hw, 10) == 0) {
        /* msg_serv: [6]=статус зарядки (charge_get_status), [8]=код АЦП напряжения, [9]=«логический» уровень для иконки */
        unsigned code = (unsigned)hw[8];
        if (logged < 4) { char b[160]; logged++; snprintf(b, sizeof b, "hw_status %x %x %x %x %x %x %x %x %x %x", hw[0], hw[1], hw[2], hw[3], hw[4], hw[5], hw[6], hw[7], hw[8], hw[9]); act_hal_log(g_ms_h, 0, b); }
        if (code >= 0x40u && code <= 0x90u) {
            int m = adc_to_mv(code), pc;
            pc = (m - 3500) * 100 / 650; if (pc < 0) pc = 0; if (pc > 100) pc = 100;
            *mv = m; *percent = pc; if (raw) *raw = code;
            *charging = (hw[6] & (0x1 | 0x4)) ? 1 : 0;
            return 0;
        }
    }
    return act_hal_read_battery_dev(percent, charging, mv, raw);
}

/* ---------- яркость / такты / питание ---------- */
int act_hal_set_brightness(act_hal *h, int level) {
    (void)h;
    /* SDK sys_settings.h: sys_set_lcd_backlight; driver lcd_backlight.c sets max_input=5.
     * UI uses 1..5: level 0 is intentionally clamped to 1 (the task forbids a zero setting). */
    if (level < 1) level = 1;
    if (level > 5) level = 5;
    return sys_set_lcd_backlight((unsigned int)level) ? 0 : -1;
}
int act_hal_clk_set(act_hal *h, unsigned min_level, unsigned max_level) {
    clk_domain_t d; (void)h;
    d.min = min_level; d.max = max_level;
    return sys_pm_set_clk_domain(&d) ? 0 : -1;                         /* VERIFIED-SDK (18,143) */
}
int act_hal_clk_clear(act_hal *h, unsigned min_level, unsigned max_level) {
    clk_domain_t d; (void)h;
    d.min = min_level; d.max = max_level;
    return sys_pm_clear_clk_domain(&d) ? 0 : -1;                       /* VERIFIED-SDK (18,144) */
}
int act_hal_clk_get(act_hal *h, int out[5]) {
    sys_clk_info_t ci; (void)h;
    if (!out) return -1;
    /* VERIFIED-HW (T35): sys_pm_get_clk_info работает: corepll=348 cclk=348 sclk=174 pclk=29 level=20. */
    if (!sys_pm_get_clk_info(&ci)) return -1;
    out[0] = ci.corepll; out[1] = ci.cclk; out[2] = ci.sclk; out[3] = ci.pclk; out[4] = ci.clk_level;
    return 0;
}
void act_hal_forbid_sleep(act_hal *h, int forbid) {
    (void)h;
    sys_forbid_screensaver(forbid ? true : false);                     /* VERIFIED-SDK (18,125) */
    sys_forbid_auto_standby(forbid ? true : false);                    /* VERIFIED-SDK (18,128) */
    sys_forbid_timed_shutdown(forbid ? true : false);                  /* SDK-ONLY (18,174) */
}
void act_hal_forbid_auto_standby(act_hal *h, int forbid) {
    (void)h;
    sys_forbid_auto_standby(forbid ? true : false);
}
void act_hal_forbid_screensaver(act_hal *h, int forbid) {
    (void)h;
    sys_forbid_screensaver(forbid ? true : false);
}
int act_hal_set_screensaver_timeout(act_hal *h, unsigned minutes) {
    unsigned seconds;
    (void)h;
    if (act_hal_minutes_to_seconds(minutes, &seconds) != 0) return -1;
    if (minutes == 0u) { sys_forbid_screensaver(true); return 0; }
    if (!sys_set_screensaver_idle_time(seconds)) return -1;
    sys_forbid_screensaver(false);
    return 0;
}
int act_hal_set_auto_standby(act_hal *h, unsigned minutes) {
    unsigned seconds;
    (void)h;
    if (act_hal_minutes_to_seconds(minutes, &seconds) != 0) return -1;
    if (minutes == 0u) {
        /* The SDK does not document 0 as a timeout value; use its explicit forbid switch. */
        sys_forbid_auto_standby(true);
        return 0;
    }
    if (!sys_set_auto_standby_idle_time(seconds)) return -1;
    sys_forbid_auto_standby(false);
    return 0;
}

/* ---------- запуск приложения через manager ---------- */
int act_hal_launch(act_hal *h, const char *app, const char *arg) {
    msg_apps_t m; int n;
    (void)h;
    if (!app || !app[0]) return -1;
    memset(&m, 0, sizeof m);
    m.type = MSG_CREAT_APP;
    n = arg && arg[0] ? snprintf(m.content, sizeof m.content, "%s %s", app, arg) : snprintf(m.content, sizeof m.content, "%s", app);
    if (n < 0 || n >= (int)sizeof m.content) return -1;
    /* ИМЯ manager. T39 (дизассемблер launcher.app ПРОШИВКИ): send_async_msg("manager", &m). SDK-исходник (launcher_scene_launch.c:76-78):
     * send_async_msg(APP_NAME_MANAGER, &m), APP_NAME_MANAGER = ADISK_ROOT"/apps/manager.app". На железе НЕ проверено, какое из двух принимает
     * send_async_msg: по умолчанию "manager" (из прошивки); для варианта SDK собрать с -DACT_MANAGER_NAME=APP_NAME_MANAGER. */
    send_async_msg(ACT_MANAGER_NAME, &m);
    return 0;
}
#endif /* JX_TARGET_ACT */

/* Выключить системный звук нажатия клавиш (msg_serv 4001/4002 из DWARF msg_serv; формат content[0]=0/1 — ПРЕДПОЛОЖЕНИЕ, ответ логируется) */
int act_hal_key_tone(act_hal *h, int on)
{
    int v = on ? 1 : 0, r1, r2; (void)h;
    r1 = msg_serv_call(JX_MSG_SET_KEY_TONE_ENABLE, &v, 1, NULL, 0);
    r2 = msg_serv_call(JX_MSG_SET_KEY_TONE_ON, &v, 1, NULL, 0);
    return (r1 == 0 || r2 == 0) ? 0 : -1;
}
