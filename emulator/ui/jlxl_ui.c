/* jlxl_ui.c — лаунчер Jellix: главный экран, списки игр/файлов/приложений, избранное/недавние, обложки и слоты,
 * настройки, выбор эмуляторов, резервные копии, просмотр текста/hex/картинок.
 * Ресурсы: <root>/jellix/assets/improved/... (.jxf шрифты, .jxi иконки). Без шрифтов работает запасной шрифт 5x7. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "jlxl_ui.h"
#include "jlxl_core.h"
#include "../act/act_font5x7.h"

#ifdef JLXL_HOST
#define IS_DIR(e) ((e)->d_type == DT_DIR)
#else
#define IS_DIR(e) (((e)->d_attrs & 0x0010) != 0)
#endif

#define SW 480
#define SH 320
#define MAXE 400
#define MAXH 48
#define MAXAPP 48
#define NICON 64
#define COVMAX 19200            /* пикселей в миниатюре (до 160x120) */
#define K_BG g_c.bg
#define K_ROW g_c.row
#define K_ROWE g_c.row_edge
#define K_SEL g_c.sel
#define K_SELE g_c.sel_edge
#define K_PANEL g_c.panel
#define K_PANELE g_c.panel_e
#define K_BAR g_c.bar
#define K_TEXT g_c.text
#define K_DIM g_c.dim
#define K_ACC g_c.accent

typedef struct { char label[44]; char icon[72]; int kind; char a[220]; char b[100]; int sys; } hent;
typedef struct { char name[60]; char path[PATHN]; uint8_t dir, fav; int8_t sys; } lit;
typedef struct { char label[44]; char path[220]; char arg[100]; } aent;
typedef struct { char name[72]; jx_img im; uint8_t *buf; int ok; } icn;

enum { H_GAME = 1, H_FILES, H_APPS, H_SET, H_CONT, H_APP, H_FAV, H_REC };
enum { S_HOME = 0, S_LIST, S_SET, S_EMU, S_ABOUT, S_TEXT, S_HEX, S_IMG, S_SLOTS, S_BAK, S_WIZ, S_DEV };
enum { L_GAME = 0, L_FILES, L_APPS, L_FAV, L_REC };
enum { R_BRIGHT = 0, R_VOL, R_LANG, R_THEME, R_THUMB, R_TFAV, R_TREC, R_TCONT, R_SORT, R_FAVFIRST, R_HIDEEXT, R_VERB,
       R_SAVER, R_STANDBY, R_STATS, R_CPU, R_EVIEW, R_KEYRAW, R_EMU, R_BAK, R_RESTORE, R_WIZ, R_DEV, R_ABOUT, R_COUNT };
enum { MK_NONE = 0, MK_GAME, MK_RESTORE, MK_ADDAPP, MK_HOME };

static jx_fb *g_fb;
static jx_font g_f12, g_f16;
static uint8_t *g_fbuf12, *g_fbuf16;
static int g_cap[2][2];                 /* [0=h12,1=h16]: верхняя строка прописных, высота прописных */
static int g_hasf = 0, g_started = 0, g_dirty = 1;
static char g_emu[220], g_zapps[200], g_logl[200], g_toast[100], g_cfgemu[220];
static int g_scr = S_HOME;
static void (*g_present)(void);

static hent g_h[MAXH]; static int g_nh, g_hsel;
static lit g_li[MAXE]; static short g_ord[MAXE]; static int g_nli, g_lsel, g_ltop;
static aent g_ap[MAXAPP]; static int g_nap;
static int g_lmode, g_lsys = -1; static char g_cwd[PATHN], g_base[PATHN], g_exts[100], g_ltitle[44];
static icn g_ic[NICON]; static int g_nic;
static int g_jump;                      /* буква последнего прыжка (для подсказки) */
static int g_bv_open, g_bv_row;         /* панель яркости/громкости */
static void copy_text(char *out, size_t cap, const char *in) {
    size_t n;
    if (!out || !cap) return;
    if (!in) { out[0] = 0; return; }
    n = strlen(in); if (n >= cap) n = cap - 1u;
    memcpy(out, in, n); out[n] = 0;
}
static int path_join2(char *out, size_t cap, const char *a, const char *b) {
    size_t na, nb;
    if (!out || !cap || !a || !b) return 0;
    na = strlen(a); nb = strlen(b);
    if (na + 1u + nb >= cap) { out[0] = 0; return 0; }
    memcpy(out, a, na); out[na] = '/'; memcpy(out + na + 1u, b, nb + 1u);
    return 1;
}
static int path_join3(char *out, size_t cap, const char *a, const char *b, const char *c) {
    char tmp[PATHN * 2];
    if (!path_join2(tmp, sizeof tmp, a, b)) { if (out && cap) out[0] = 0; return 0; }
    return path_join2(out, cap, tmp, c);
}
static void (*g_hw)(int bright, int vol);

#define LI(i) (g_li[g_ord[i]])
#define S(ru, en) (g_hasf && !g_set.lang ? (ru) : (en))

/* ---------------- ресурсы ---------------- */
static int load_font(const char *name, jx_font *f, uint8_t **keep) {
    char p[300]; size_t n; uint8_t *b;
    snprintf(p, sizeof p, "%s/jellix/assets/improved/font_v2/%s", g_root, name);
    b = jl_slurp(p, &n, 3000000);
    if (!b) return 0;
    if (jx_font_parse(b, n, f)) { free(b); return 0; }
    *keep = b; return 1;
}
static void cap_metrics(const jx_font *f, int *top, int *h) {   /* верх и высота прописной «H» по самим пикселям шрифта */
    int i; *top = 0; *h = f->line_h * 2 / 3;
    for (i = 0; i < f->n; i++) {
        const uint8_t *g = f->chars + i * 12;
        if ((g[0] | (g[1] << 8)) == 'H') {
            int gx = g[2] | (g[3] << 8), gy = g[4] | (g[5] << 8), gw = g[6], gh = g[7], yo = (int8_t)g[9], j, k, t = -1, b = -1;
            for (j = 0; j < gh; j++) {
                int solid = 0;
                for (k = 0; k < gw; k++) if (f->atlas[(size_t)(gy + j) * f->aw + gx + k] > 128) { solid = 1; break; }
                if (solid) { if (t < 0) t = j; b = j; }
            }
            if (t >= 0) { *top = yo + t; *h = b - t + 1; }
            return;
        }
    }
}
int jl_card_ok(void) { return jl_is_dir(g_root); }
int jl_res_try(void) {
    if (g_hasf) return 1;
    if (!load_font("jlx_font_h16.jxf", &g_f16, &g_fbuf16)) return 0;
    if (!load_font("jlx_font_h12.jxf", &g_f12, &g_fbuf12)) g_f12 = g_f16;
    cap_metrics(&g_f12, &g_cap[0][0], &g_cap[0][1]); cap_metrics(&g_f16, &g_cap[1][0], &g_cap[1][1]);
    g_hasf = 1; return 1;
}
int jl_res_ok(void) { return g_hasf; }

static const jx_img *icon(const char *rel) {   /* rel: "platform_icons/icon_gba_36" */
    int i; char p[320]; size_t n; uint8_t *b;
    if (!g_hasf || !rel || !rel[0]) return NULL;
    for (i = 0; i < g_nic; i++) if (!strcmp(g_ic[i].name, rel)) return g_ic[i].ok ? &g_ic[i].im : NULL;
    if (g_nic >= NICON) return NULL;
    memset(&g_ic[g_nic], 0, sizeof g_ic[g_nic]);
    strncpy(g_ic[g_nic].name, rel, sizeof g_ic[g_nic].name - 1);
    snprintf(p, sizeof p, "%s/jellix/assets/improved/%s.jxi", g_root, rel);
    b = jl_slurp(p, &n, 400000);
    if (b && jx_img_parse(b, n, &g_ic[g_nic].im) == 0) { g_ic[g_nic].buf = b; g_ic[g_nic].ok = 1; }
    else if (b) free(b);
    return g_ic[g_nic++].ok ? &g_ic[g_nic - 1].im : NULL;
}

/* ---------------- текст: всё ставится по одной базовой линии ---------------- */
static int tw(int big, const char *s) {
    if (g_hasf) return jx_text_width(big ? &g_f16 : &g_f12, s);
    return (int)strlen(s) * (big ? 12 : 6);
}
static void T(int x, int y, uint16_t c, int big, const char *s, int maxw) {   /* y — верх строки шрифта */
    if (g_hasf) { jx_text_fit(g_fb, big ? &g_f16 : &g_f12, x, y, c, s, maxw); return; }
    {
        act_canvas cv; int n = (int)strlen(s), cw = big ? 12 : 6;
        cv.px = g_fb->px; cv.w = g_fb->w; cv.h = g_fb->h;
        if (n * cw > maxw) n = maxw / cw;
        act_cv_textn(&cv, x, big ? y + 2 : y, big ? 2 : 1, c, s, n);
    }
}
/* текст по центру плашки высотой ph: середина ПРОПИСНЫХ букв совпадает с серединой плашки */
static int ty_mid(int big, int py, int ph) {
    int top = g_hasf ? g_cap[big ? 1 : 0][0] : 0, ch = g_hasf ? g_cap[big ? 1 : 0][1] : (big ? 14 : 7);
    return py + (ph - ch) / 2 - top;
}
static void Tm(int x, int py, int ph, uint16_t c, int big, const char *s, int maxw) { T(x, ty_mid(big, py, ph), c, big, s, maxw); }
static void Tmc(int cx, int py, int ph, uint16_t c, int big, const char *s, int maxw) {
    int w = tw(big, s); if (w > maxw) w = maxw;
    T(cx - w / 2, ty_mid(big, py, ph), c, big, s, maxw);
}
static void Tmr(int rx, int py, int ph, uint16_t c, int big, const char *s, int maxw) {   /* по правому краю */
    int w = tw(big, s); if (w > maxw) w = maxw;
    T(rx - w, ty_mid(big, py, ph), c, big, s, maxw);
}
static void tile_label(int cx, int y, const char *label) {
    char a[40], b[40]; const char *split = NULL; size_t n, cut = 0;
    if (tw(0, label) <= 84) { Tmc(cx, y + 32, 18, K_TEXT, 0, label, 86); return; }
    if (!strcmp(label, "Mega Drive")) split = label + 5;
    else if (!strcmp(label, "PlayStation")) split = label + 4;
    else if (!strcmp(label, "Приложения")) split = label + 12; /* after six Cyrillic letters */
    else {
        const char *p = label, *mid = label; size_t cps = 0, target;
        while (*p) { unsigned char c = (unsigned char)*p; p += c < 0x80 ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4)); cps++; }
        target = (cps + 1u) / 2u; p = label;
        while (*p && cut < target) { unsigned char c = (unsigned char)*p; p += c < 0x80 ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4)); cut++; }
        mid = p;
        { const char *q = label; while (q < mid) { if (*q == ' ') split = q; q++; } }
        if (!split) split = mid;
    }
    n = (size_t)(split - label); if (n >= sizeof a) n = sizeof a - 1;
    memcpy(a, label, n); a[n] = 0;
    while (*split == ' ') split++;
    strncpy(b, split, sizeof b - 1); b[sizeof b - 1] = 0;
    Tmc(cx, y + 28, 12, K_TEXT, 0, a, 86);
    Tmc(cx, y + 40, 12, K_TEXT, 0, b, 86);
}

static void draw_star(int x, int y, uint16_t c) {   /* звёздочка 9x9 */
    static const char *const R[9] = { "....#....", "....#....", "...###...", "#########", ".#######.", "..#####..", "..#####..", ".###.###.", ".##...##." };
    int i, j;
    for (j = 0; j < 9; j++) for (i = 0; i < 9; i++) if (R[j][i] == '#') jx_fill(g_fb, x + i, y + j, 1, 1, c);
}

/* ---------------- ресурсы запуска ---------------- */
static void find_zapps(void) {
    DIR *d = opendir(g_root); struct dirent *e;
    g_zapps[0] = 0; if (!d) return;
    while ((e = readdir(d))) if (IS_DIR(e) && jl_has_prefix_i(e->d_name, "zapps")) { if (path_join2(g_zapps, sizeof g_zapps, g_root, e->d_name)) break; }
    closedir(d);
}
static void find_emulator(void) {
    char p[300];
    g_emu[0] = 0;
    if (g_cfgemu[0] && jl_fexists(g_cfgemu)) { strcpy(g_emu, g_cfgemu); return; }
    if (g_zapps[0]) { snprintf(p, sizeof p, "%s/emulator/emulator.app", g_zapps); if (jl_fexists(p)) { strcpy(g_emu, p); return; } }
    snprintf(p, sizeof p, "%s/jellix/emulator/emulator.app", g_root); if (jl_fexists(p)) { strcpy(g_emu, p); return; }
    snprintf(p, sizeof p, "%s/emulator/emulator.app", g_root); if (jl_fexists(p)) { strcpy(g_emu, p); return; }
    if (jl_fexists("/mnt/diska/apps/emulator/emulator.app")) strcpy(g_emu, "/mnt/diska/apps/emulator/emulator.app");
}

/* ---------------- приложения (автопоиск) ---------------- */
static void add_app(const char *label, const char *path, const char *arg) {
    aent *a; int i; if (g_nap >= MAXAPP) return;
    for (i = 0; i < g_nap; i++) if (!strcmp(g_ap[i].path, path)) return;
    a = &g_ap[g_nap++]; memset(a, 0, sizeof *a);
    strncpy(a->label, label, sizeof a->label - 1); strncpy(a->path, path, sizeof a->path - 1);
    strncpy(a->arg, arg ? arg : "", sizeof a->arg - 1);
}
static void app_label(const char *dir, const char *def, char *out, size_t cap) {   /* name.txt в папке приложения: первая строка */
    char p[PATHN + 20]; uint8_t *b; size_t i = 0;
    copy_text(out, cap, def);
    if (!path_join2(p, sizeof p, dir, "name.txt")) return;
    b = jl_slurp(p, NULL, 200); if (!b) return;
    while (b[i] && b[i] != '\n' && b[i] != '\r' && i + 1 < cap) { out[i] = (char)b[i]; i++; }
    if (i) out[i] = 0;
    free(b);
}
static int is_app(const char *n) { size_t l = strlen(n); return l > 4 && !jl_icmp(n + l - 4, ".app"); }
static void scan_apps(void) {
    char p[PATHN], q[PATHN + 60]; DIR *d; struct dirent *e; int i;
    static const char *const st[][3] = {
        { "setting", "Системные настройки", "SYSTEM SETTINGS" }, { "music", "Музыка", "MUSIC" }, { "video", "Видео", "VIDEO" },
        { "photo", "Фото", "PHOTO" }, { "ebook", "Книги", "BOOKS" } };
    g_nap = 0;
    snprintf(p, sizeof p, "%s/jellix/apps", g_root);
    d = opendir(p);
    if (d) {
        while ((e = readdir(d))) {
            DIR *d2; struct dirent *e2;
            if (e->d_name[0] == '.') continue;
            if (!IS_DIR(e)) {                       /* jellix/apps/<имя>.app прямо в папке */
                if (is_app(e->d_name)) { char nm[44]; if (path_join2(q, sizeof q, p, e->d_name)) { jl_noext(e->d_name, nm, sizeof nm); add_app(nm, q, ""); } }
                continue;
            }
            if (!jl_icmp(e->d_name, "keywizard")) continue;
            if (!path_join2(q, sizeof q, p, e->d_name)) continue;
            d2 = opendir(q); if (!d2) continue;
            while ((e2 = readdir(d2))) if (!IS_DIR(e2) && is_app(e2->d_name)) {
                char full[PATHN + 120], lab[44]; if (!path_join2(full, sizeof full, q, e2->d_name)) continue;
                app_label(q, e->d_name, lab, sizeof lab); add_app(lab, full, ""); break;
            }
            closedir(d2);
        }
        closedir(d);
    }
    if (g_zapps[0])
        for (i = 0; i < 5; i++) {
            snprintf(p, sizeof p, "%s/%s/%s.app", g_zapps, st[i][0], st[i][0]);
            if (jl_fexists(p)) add_app(S(st[i][1], st[i][2]), p, "");
        }
}

/* ---------------- домашний экран ---------------- */
static void add_h(const char *label, const char *ic, int kind, const char *a, const char *b, int sys) {
    hent *h; if (g_nh >= MAXH) return;
    h = &g_h[g_nh++]; memset(h, 0, sizeof *h);
    strncpy(h->label, label, sizeof h->label - 1); strncpy(h->icon, ic ? ic : "", sizeof h->icon - 1);
    h->kind = kind; strncpy(h->a, a ? a : "", sizeof h->a - 1); strncpy(h->b, b ? b : "", sizeof h->b - 1); h->sys = sys;
}
static hent g_custom[8]; static int g_ncustom; static aent g_customapp[8]; static int g_ncustomapp;
static void load_launcher_cfg(void) {   /* старый launcher.cfg: свои плитки game|, приложения app|, emulator= */
    char p[300], *cur, *ln; uint8_t *buf; g_ncustom = g_ncustomapp = 0; g_cfgemu[0] = 0;
    snprintf(p, sizeof p, "%s/jellix/launcher.cfg", g_root);
    buf = jl_slurp(p, NULL, 20000); if (!buf) return;
    cur = (char *)buf;
    while ((ln = jl_nextline(&cur))) {
        char *f[6]; int n;
        if (!ln[0] || ln[0] == '#') continue;
        if (!strncmp(ln, "emulator=", 9)) { strncpy(g_cfgemu, ln + 9, sizeof g_cfgemu - 1); continue; }
        if (!strncmp(ln, "lang=", 5)) continue;
        n = jl_split(ln, f, 5);
        if (!strcmp(f[0], "game") && n >= 5 && g_ncustom < 8) {
            hent *h = &g_custom[g_ncustom++]; memset(h, 0, sizeof *h);
            strncpy(h->label, f[1], sizeof h->label - 1); strncpy(h->icon, f[2], sizeof h->icon - 1); h->kind = H_GAME;
            strncpy(h->a, f[3], sizeof h->a - 1); strncpy(h->b, f[4], sizeof h->b - 1); h->sys = -1;
        } else if (!strcmp(f[0], "app") && n >= 4 && g_ncustomapp < 8) {
            aent *a = &g_customapp[g_ncustomapp++]; memset(a, 0, sizeof *a);
            strncpy(a->label, f[1], sizeof a->label - 1); strncpy(a->path, f[3], sizeof a->path - 1); if (n >= 5) strncpy(a->arg, f[4], sizeof a->arg - 1);
        }
    }
    free(buf);
}
static int sys_dir(int si, char *out, size_t cap) {   /* первая существующая папка системы: game/<dir> */
    const char *p = g_sys[si].dirs; char d[40], full[PATHN];
    while (*p) {
        size_t m = 0; while (p[m] && p[m] != ',' && m + 1 < sizeof d) { d[m] = p[m]; m++; }
        d[m] = 0;
        snprintf(full, sizeof full, "%s/game/%s", g_root, d);
        if (jl_is_dir(full)) { jl_cat(out, cap, full, "", ""); return 1; }
        p += m; if (*p == ',') p++;
    }
    return 0;
}
static int dir_has_roms(const char *dir, const char *exts, int depth) {   /* есть ли хоть один подходящий файл */
    DIR *d = opendir(dir); struct dirent *e; int found = 0;
    if (!d) return 0;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (IS_DIR(e)) { char sub[PATHN]; if (depth > 0 && path_join2(sub, sizeof sub, dir, e->d_name)) found = dir_has_roms(sub, exts, depth - 1); }
        else if (jl_ext_in(e->d_name, exts)) found = 1;
    }
    closedir(d); return found;
}
static void build_home(void) {
    char last[240] = "", path[PATHN]; int i; size_t n; uint8_t *b;
    g_nh = 0;
    snprintf(path, sizeof path, "%s/jellix/last.txt", g_root);
    b = jl_slurp(path, &n, 400);
    if (b) { size_t k; for (k = 0; k < n && k + 1 < sizeof last && b[k] != '\n' && b[k] != '\r'; k++) last[k] = (char)b[k]; last[k] = 0; free(b); }
    if (g_set.tile_cont && last[0] && jl_fexists(last)) add_h(S("Продолжить", "CONTINUE"), "genre_icons/genre_arcade_36", H_CONT, last, jl_base(last), -1);
    if (g_set.tile_fav) add_h(S("Избранное", "FAVORITES"), "genre_icons/genre_star_36", H_FAV, "", "", -1);
    if (g_set.tile_rec) add_h(S("Недавние", "RECENT"), "genre_icons/genre_coin_36", H_REC, "", "", -1);
    for (i = 0; i < g_nsys; i++) if (sys_dir(i, path, sizeof path) && dir_has_roms(path, g_sys[i].exts, 2)) add_h(g_sys[i].name, g_sys[i].icon, H_GAME, path, g_sys[i].exts, i);
    for (i = 0; i < g_ncustom; i++) if (g_nh < MAXH - 3) { g_h[g_nh++] = g_custom[i]; }
    add_h(S("Файлы", "FILES"), "emulator_icons/emu_linux_36", H_FILES, g_root, "", -1);
    add_h(S("Приложения", "APPS"), "genre_icons/genre_app_36", H_APPS, "", "", -1);
    add_h(S("Настройки", "SETTINGS"), "platform_icons/icon_settings_36", H_SET, "", "", -1);
}

/* ---------------- списки ---------------- */
static int lcmp(const lit *a, const lit *b) {
    int r;
    if (a->dir != b->dir) return (int)b->dir - (int)a->dir;
    if (g_set.fav_first && a->fav != b->fav) return (int)b->fav - (int)a->fav;
    r = jl_icmp(a->name, b->name);
    return g_set.sort_desc ? -r : r;
}
static void sort_ord(int from, int to) {   /* вставки по индексам: структуры не двигаем */
    int i, j; short t;
    for (i = from + 1; i < to; i++) {
        t = g_ord[i]; j = i - 1;
        while (j >= from && lcmp(&g_li[g_ord[j]], &g_li[t]) > 0) { g_ord[j + 1] = g_ord[j]; j--; }
        g_ord[j + 1] = t;
    }
}
static void add_li(const char *name, const char *path, int dir, int sys) {
    lit *e; size_t n;
    if (g_nli >= MAXE || strlen(path) >= PATHN) return;
    e = &g_li[g_nli]; memset(e, 0, sizeof *e);
    n = strlen(name); if (n >= sizeof e->name) { n = sizeof e->name - 1; while (n && (name[n] & 0xC0) == 0x80) n--; }
    memcpy(e->name, name, n); e->name[n] = 0;
    strcpy(e->path, path); e->dir = (uint8_t)dir; e->sys = (int8_t)sys;
    e->fav = (uint8_t)(!dir && jl_fav_has(path));
    g_ord[g_nli] = (short)g_nli; g_nli++;
}
static int at_base(void) {
    char gm[PATHN]; const char *sl;
    if (!strcmp(g_cwd, g_base)) return 1;
    snprintf(gm, sizeof gm, "%s/game", g_root);
    sl = strrchr(g_cwd, '/');
    return sl && (size_t)(sl - g_cwd) == strlen(gm) && !strncmp(g_cwd, gm, strlen(gm));
}
static void scan_one(const char *dir, int from_sys) {
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return;
    while ((e = readdir(d)) && g_nli < MAXE) {
        int isd = IS_DIR(e); char full[PATHN];
        if (e->d_name[0] == '.') continue;
        if (!isd && g_lmode == L_GAME && !jl_ext_in(e->d_name, g_exts)) continue;
        if (!path_join2(full, sizeof full, dir, e->d_name)) continue;
        add_li(e->d_name, full, isd, isd ? -1 : from_sys);
    }
    closedir(d);
}
static void list_dir(void) {
    int from = 0;
    g_nli = 0; g_lsel = 0; g_ltop = 0; g_jump = 0;
    if (!at_base()) { add_li("..", "", 1, -1); from = 1; }
    scan_one(g_cwd, g_lmode == L_GAME ? g_lsys : -1);
    if (g_lmode == L_GAME && g_lsys >= 0 && !strcmp(g_cwd, g_base)) {   /* остальные папки-синонимы системы */
        const char *p = g_sys[g_lsys].dirs; char d[40], full[PATHN];
        while (*p) {
            size_t m = 0; while (p[m] && p[m] != ',' && m + 1 < sizeof d) { d[m] = p[m]; m++; }
            d[m] = 0;
            snprintf(full, sizeof full, "%s/game/%s", g_root, d);
            if (strcmp(full, g_base) && jl_is_dir(full)) scan_one(full, g_lsys);
            p += m; if (*p == ',') p++;
        }
    }
    sort_ord(from, g_nli);
}
static void open_list_dir(int mode, const char *dir, const char *exts, const char *title, int sys) {
    g_lmode = mode; g_lsys = sys; strncpy(g_base, dir, sizeof g_base - 1); g_base[sizeof g_base - 1] = 0; strcpy(g_cwd, g_base);
    strncpy(g_exts, exts ? exts : "", sizeof g_exts - 1); g_exts[sizeof g_exts - 1] = 0;
    strncpy(g_ltitle, title, sizeof g_ltitle - 1); g_ltitle[sizeof g_ltitle - 1] = 0;
    list_dir(); g_scr = S_LIST;
}
static void open_virtual(int mode) {   /* избранное / недавние */
    int i;
    g_lmode = mode; g_lsys = -1; g_nli = 0; g_lsel = 0; g_ltop = 0; g_jump = 0; g_cwd[0] = g_base[0] = 0;
    strncpy(g_ltitle, mode == L_FAV ? S("Избранное", "FAVORITES") : S("Недавние", "RECENT"), sizeof g_ltitle - 1);
    if (mode == L_FAV) { for (i = 0; i < g_nfav; i++) if (jl_fexists(g_fav[i])) add_li(jl_base(g_fav[i]), g_fav[i], 0, jl_sys_of_path(g_fav[i])); sort_ord(0, g_nli); }
    else for (i = 0; i < g_nrec; i++) if (jl_fexists(g_rec[i])) add_li(jl_base(g_rec[i]), g_rec[i], 0, jl_sys_of_path(g_rec[i]));
    g_scr = S_LIST;
}
static void apps_help_file(char *out, size_t cap) {
    uint8_t *old; size_t n;
    snprintf(out, cap, "%s/jellix/apps/ПРОЧТИ_МЕНЯ.txt", g_root);
    if (jl_fexists(out)) return;
    (void)old; (void)n;
    jl_write(out,
        "Как добавить своё приложение\n\n"
        "1. Создайте папку jellix/apps/<имя>/ и положите в неё файл <имя>.app (любое имя файла с .app).\n"
        "2. По желанию создайте рядом файл name.txt: в первой строке название, которое будет в списке.\n"
        "3. Откройте Приложения. Список обновляется при каждом открытии.\n\n"
        "Можно положить .app и прямо в jellix/apps/.\n"
        "Приложения запускаются по полному пути, переименовывать их в setting.app не нужно.\n",
        strlen("Как добавить своё приложение\n\n1. Создайте папку jellix/apps/<имя>/ и положите в неё файл <имя>.app (любое имя файла с .app).\n2. По желанию создайте рядом файл name.txt: в первой строке название, которое будет в списке.\n3. Откройте Приложения. Список обновляется при каждом открытии.\n\nМожно положить .app и прямо в jellix/apps/.\nПриложения запускаются по полному пути, переименовывать их в setting.app не нужно.\n"));
}
static void open_apps(void) {
    int i; scan_apps();
    for (i = 0; i < g_ncustomapp; i++) add_app(g_customapp[i].label, g_customapp[i].path, g_customapp[i].arg);
    add_app(S("+ Добавить приложение", "+ ADD AN APP"), "@help", "");
    g_lmode = L_APPS; g_lsys = -1; g_nli = 0; g_lsel = 0; g_ltop = 0;
    strncpy(g_ltitle, S("Приложения", "APPS"), sizeof g_ltitle - 1);
    for (i = 0; i < g_nap; i++) { copy_text(g_li[g_nli].name, sizeof g_li[0].name, g_ap[i].label); g_li[g_nli].dir = 0; g_li[g_nli].fav = 0; g_ord[g_nli] = (short)g_nli; g_nli++; }
    g_scr = S_LIST;
}
static void disp_name(const lit *e, char *out, size_t cap) {
    if (g_set.hide_ext && !e->dir && g_lmode != L_FILES && g_lmode != L_APPS) jl_noext(e->name, out, cap);
    else { strncpy(out, e->name, cap - 1); out[cap - 1] = 0; }
}
static int letter_of(int i) {
    char n[64]; const char *p; int c;
    disp_name(&LI(i), n, sizeof n); p = n; c = jl_fold(jl_u8(&p));
    if ((c >= 'a' && c <= 'z') || (c >= 0x430 && c <= 0x44F) || c == 0x451) return c;
    return '#';
}
static void jump_letter(int dir) {   /* L1/R1: к началу следующей/предыдущей буквы */
    int cur, i;
    if (g_nli < 2) return;
    cur = letter_of(g_lsel);
    if (dir > 0) { for (i = g_lsel + 1; i < g_nli; i++) if (letter_of(i) != cur) { g_lsel = i; break; } }
    else {
        i = g_lsel; while (i > 0 && letter_of(i - 1) == cur) i--;
        if (i == g_lsel && i > 0) { int pl = letter_of(i - 1); while (i > 0 && letter_of(i - 1) == pl) i--; }
        g_lsel = i;
    }
    g_jump = letter_of(g_lsel);
}

/* ---------------- миниатюры (обложки, слоты) ---------------- */
static uint16_t g_cov[COVMAX]; static int g_cw, g_ch, g_cok; static char g_ckey[PATHN + 8];
static uint16_t g_slp[8][COVMAX]; static int g_slw[8], g_slh[8], g_slok[8];

static int load_thumb(const char *path, uint16_t *dst, int *w, int *h) {   /* JTH1 или JXI */
    size_t n; uint8_t *b = jl_slurp(path, &n, 8 + COVMAX * 2 + 64), ok = 0;
    if (!b) { jx_img im; size_t n2; b = jl_slurp(path, &n2, 400000); if (b && jx_img_parse(b, n2, &im) == 0 && im.w * im.h <= COVMAX) { memcpy(dst, im.px, (size_t)im.w * im.h * 2); *w = im.w; *h = im.h; ok = 1; } free(b); return ok; }
    if (n >= 8 && b[0] == 'J' && b[1] == 'T' && b[2] == 'H' && b[3] == '1') {
        int tw_ = b[4] | (b[5] << 8), th_ = b[6] | (b[7] << 8);
        if (tw_ > 0 && th_ > 0 && tw_ * th_ <= COVMAX && n >= (size_t)(8 + tw_ * th_ * 2)) { memcpy(dst, b + 8, (size_t)tw_ * th_ * 2); *w = tw_; *h = th_; ok = 1; }
    } else if (n >= 12 && b[0] == 'J' && b[1] == 'X' && b[2] == 'I') {
        jx_img im;
        if (jx_img_parse(b, n, &im) == 0 && im.w * im.h <= COVMAX) { memcpy(dst, im.px, (size_t)im.w * im.h * 2); *w = im.w; *h = im.h; ok = 1; }
    }
    free(b); return ok;
}
static void cover_for(const lit *e) {   /* обложка: своя в covers/, иначе скриншот сохранения (если включено) */
    char p[PATHN + 40], key[PATHN + 8]; int k;
    snprintf(key, sizeof key, "%d%s", g_set.thumb, e->path);
    if (!strcmp(key, g_ckey)) return;
    strcpy(g_ckey, key); g_cok = 0;
    if (e->dir || e->sys < 0) return;
    jl_path_cover(e->sys, e->path, "jth", p, sizeof p); if (jl_fexists(p) && load_thumb(p, g_cov, &g_cw, &g_ch)) { g_cok = 1; return; }
    jl_path_cover(e->sys, e->path, "jxi", p, sizeof p); if (jl_fexists(p) && load_thumb(p, g_cov, &g_cw, &g_ch)) { g_cok = 1; return; }
    if (!g_set.thumb) return;
    for (k = 0; k < 8; k++) { jl_path_state(e->sys, e->path, k, p, sizeof p); if (jl_fexists(p) && load_thumb(p, g_cov, &g_cw, &g_ch)) { g_cok = 1; return; } }
}
static void blit_fit(const uint16_t *px, int w, int h, int x, int y, int bw, int bh) {   /* вписать с сохранением пропорций, по центру */
    int dw = bw, dh = bh;
    if (w * bh > h * bw) dh = h * bw / w; else dw = w * bh / h;
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    jx_blit_scaled(g_fb, px, w, h, x + (bw - dw) / 2, y + (bh - dh) / 2, dw, dh);
}

/* ---------------- состояние экранов ---------------- */
static char g_rom[PATHN]; static int g_rom_sys = -1;                    /* игра для слотов/меню */
static int g_slot_sel;
static int g_set_sel, g_set_top;
static int g_emu_sel; static char g_capp[NSYS][NCAND][PATHN], g_clib[NSYS][NCAND][PATHN]; static int g_ncapp[NSYS], g_nclib[NSYS];
static int g_bak_sel;
static char g_mn_txt[6][44]; static int g_mn_n, g_mn_sel, g_mn_kind, g_mn_ctx; static char g_mn_title[96];
static void add_app_dialog(void) {
    g_mn_kind = MK_ADDAPP; g_mn_n = 2; g_mn_sel = 0;
    snprintf(g_mn_title, sizeof g_mn_title, "%s", S("Добавить приложение", "ADD APPLICATION"));
    snprintf(g_mn_txt[0], sizeof g_mn_txt[0], "%s", S("Обновить список", "REFRESH APP LIST"));
    snprintf(g_mn_txt[1], sizeof g_mn_txt[1], "%s", S("Инструкция", "HOW TO ADD"));
}
static void home_menu(void) {
    g_mn_kind = MK_HOME; g_mn_n = 3; g_mn_sel = 0;
    snprintf(g_mn_title, sizeof g_mn_title, "%s", S("Меню лаунчера", "LAUNCHER MENU"));
    snprintf(g_mn_txt[0], sizeof g_mn_txt[0], "%s", S("Настройки", "SETTINGS"));
    snprintf(g_mn_txt[1], sizeof g_mn_txt[1], "%s", S("Приложения", "APPLICATIONS"));
    snprintf(g_mn_txt[2], sizeof g_mn_txt[2], "%s", S("Обновить плитки", "REFRESH TILES"));
}
/* viewers */
static char *g_tx; static size_t g_txn; static int g_tl[4000], g_nl, g_ttop; static char g_vtitle[60];
static char g_hxp[PATHN]; static long g_hxsize, g_hxoff;
static uint16_t *g_imgpx; static int g_imgw, g_imgh;

static int g_toast_ok;
static void toast(const char *a, int ok) { snprintf(g_toast, sizeof g_toast, "%s", a); g_toast_ok = ok; }
static void flush_now(void) { if (g_present) g_present(); }
static void prog_cb(const char *what) {
    char t[100];
    snprintf(t, sizeof t, "%s: %s", S("Копирование", "COPYING"), what);
    toast(t, 1); jl_draw(); flush_now();
}

/* ---------- текст-вьюер ---------- */
static int valid_utf8(const uint8_t *b, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint8_t c = b[i];
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0 && i + 1 < n && (b[i + 1] & 0xC0) == 0x80) { i += 2; continue; }
        if ((c & 0xF0) == 0xE0 && i + 2 < n && (b[i + 1] & 0xC0) == 0x80 && (b[i + 2] & 0xC0) == 0x80) { i += 3; continue; }
        return 0;
    }
    return 1;
}
static void tx_free(void) { if (g_tx) { free(g_tx); g_tx = NULL; } g_txn = 0; g_nl = 0; }
static int cpw(int cp) {
    char t[5]; int n = 0;
    if (cp == '\t') cp = ' ';
    if (cp < 0x80) t[n++] = (char)cp; else if (cp < 0x800) { t[n++] = (char)(0xC0 | (cp >> 6)); t[n++] = (char)(0x80 | (cp & 0x3F)); } else { t[n++] = (char)(0xE0 | (cp >> 12)); t[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[n++] = (char)(0x80 | (cp & 0x3F)); }
    t[n] = 0; return tw(0, t) + (cp == ' ' ? 0 : 0);
}
static void tx_wrap(void) {
    static uint8_t wc[128]; static int wok;
    const char *p = g_tx, *end = g_tx + g_txn; int x = 0, brk = -1;
    if (!wok) { int c; for (c = 0; c < 128; c++) wc[c] = (uint8_t)(c < 32 && c != '\t' ? 0 : cpw(c)); wok = g_hasf; }
    g_nl = 0; g_tl[g_nl++] = 0;
    while (p < end && g_nl < 3990) {
        const char *q = p; int cp = jl_u8(&q), w;
        if (cp == '\r') { p = q; continue; }
        if (cp == '\n') { p = q; g_tl[g_nl++] = (int)(p - g_tx); x = 0; brk = -1; continue; }
        w = cp < 128 && wok ? wc[cp] : cpw(cp);
        if (cp == '\t') w *= 4;
        if (x + w > 452 && x > 0) {
            int at = brk >= 0 ? brk : (int)(p - g_tx);
            g_tl[g_nl++] = at; x = 0; brk = -1;
            if (at < (int)(p - g_tx)) { const char *r = g_tx + at; while (r < p) { int c2 = jl_u8(&r); x += c2 < 128 && wok ? wc[c2] : cpw(c2); } }
        }
        x += w;
        if (cp == ' ') brk = (int)(q - g_tx);
        p = q;
    }
}
static int open_text(const char *path) {
    size_t n, i; uint8_t *b = jl_slurp(path, &n, 120000);
    if (!b) { toast(S("Не удалось открыть (файл большой?)", "CANNOT OPEN (TOO BIG?)"), 0); return 0; }
    tx_free();
    if (valid_utf8(b, n)) { g_tx = (char *)b; g_txn = n; }
    else {   /* CP1251 -> UTF-8 */
        char *o = (char *)malloc(n * 2 + 4); size_t k = 0;
        if (!o) { free(b); return 0; }
        for (i = 0; i < n; i++) {
            unsigned c = b[i];
            if (c < 0x80) o[k++] = (char)c;
            else {
                int cp = (c >= 0xC0) ? (int)(0x410 + c - 0xC0) : (c == 0xA8 ? 0x401 : (c == 0xB8 ? 0x451 : '?'));
                if (cp == '?') o[k++] = '?'; else { o[k++] = (char)(0xC0 | (cp >> 6)); o[k++] = (char)(0x80 | (cp & 0x3F)); }
            }
        }
        o[k] = 0; free(b); g_tx = o; g_txn = k;
    }
    tx_wrap(); g_ttop = 0;
    snprintf(g_vtitle, sizeof g_vtitle, "%s", jl_base(path));
    g_scr = S_TEXT; return 1;
}
static void draw_text(void) {
    int i, rows = 16; char t[24], ln[200];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    snprintf(t, sizeof t, "%d/%d", g_ttop + 1, g_nl);
    jx_fill(g_fb, 0, 0, SW, 34, K_BAR); jx_fill(g_fb, 0, 34, SW, 1, K_ROWE);
    Tm(12, 0, 34, K_ACC, 1, g_vtitle, 330); Tmr(SW - 12, 0, 34, K_DIM, 0, t, 110);
    for (i = 0; i < rows && g_ttop + i < g_nl; i++) {
        int a = g_tl[g_ttop + i], b = g_ttop + i + 1 < g_nl ? g_tl[g_ttop + i + 1] : (int)g_txn, k = 0;
        while (a < b && k < (int)sizeof ln - 2) { char c = g_tx[a++]; if (c == '\r' || c == '\n') continue; ln[k++] = c == '\t' ? ' ' : c; }
        ln[k] = 0;
        Tm(14, 38 + i * 16, 16, K_TEXT, 0, ln, 452);
    }
    jx_fill(g_fb, 0, 298, SW, 22, K_BAR); jx_fill(g_fb, 0, 298, SW, 1, K_ROWE);
    Tm(12, 298, 22, K_DIM, 0, S("вверх/вниз: строка   вбок: страница   B назад", "UP/DOWN: LINE   LEFT/RIGHT: PAGE   B BACK"), SW - 24);
}

/* ---------- hex-вьюер ---------- */
static int open_hex(const char *path) {
    long n = jl_fsize(path);
    if (n < 0) return 0;
    strncpy(g_hxp, path, sizeof g_hxp - 1); g_hxp[sizeof g_hxp - 1] = 0; g_hxsize = n; g_hxoff = 0;
    snprintf(g_vtitle, sizeof g_vtitle, "%s", jl_base(path));
    g_scr = S_HEX; return 1;
}
static void draw_hex(void) {
    uint8_t buf[256]; size_t got = 0; FILE *f; int r, c; char t[40]; static const char H[] = "0123456789ABCDEF";
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    jx_fill(g_fb, 0, 0, SW, 34, K_BAR); jx_fill(g_fb, 0, 34, SW, 1, K_ROWE);
    Tm(12, 0, 34, K_ACC, 1, g_vtitle, 300);
    snprintf(t, sizeof t, "%ld B", g_hxsize); Tmr(SW - 12, 0, 34, K_DIM, 0, t, 140);
    f = fopen(g_hxp, "rb");
    if (f) { fseek(f, g_hxoff, SEEK_SET); got = fread(buf, 1, sizeof buf, f); fclose(f); }
    for (r = 0; r < 16; r++) {
        char o[12]; long off = g_hxoff + r * 16;
        if ((size_t)(r * 16) >= got) break;
        snprintf(o, sizeof o, "%06lX", off);
        Tm(10, 38 + r * 16, 16, K_DIM, 0, o, 64);
        for (c = 0; c < 16 && (size_t)(r * 16 + c) < got; c++) {
            char h[3]; uint8_t v = buf[r * 16 + c];
            h[0] = H[v >> 4]; h[1] = H[v & 15]; h[2] = 0;
            Tm(76 + c * 23, 38 + r * 16, 16, (v >= 32 && v < 127) ? K_TEXT : K_ACC, 0, h, 22);
        }
    }
    jx_fill(g_fb, 0, 298, SW, 22, K_BAR); jx_fill(g_fb, 0, 298, SW, 1, K_ROWE);
    Tm(12, 298, 22, K_DIM, 0, S("вверх/вниз: строка   вбок: страница   B назад", "UP/DOWN: ROW   LEFT/RIGHT: PAGE   B BACK"), SW - 24);
}

/* ---------- картинка ---------- */
static int open_img(const char *path) {
    if (g_imgpx) { free(g_imgpx); g_imgpx = NULL; }
    {
        size_t n; uint8_t *b = jl_slurp(path, &n, 400000);
        if (!b) return 0;
        if (n >= 8 && b[0] == 'J' && b[1] == 'T' && b[2] == 'H' && b[3] == '1') {
            int w = b[4] | (b[5] << 8), h = b[6] | (b[7] << 8);
            if (w > 0 && h > 0 && n >= (size_t)(8 + w * h * 2)) { g_imgpx = (uint16_t *)malloc((size_t)w * h * 2); if (g_imgpx) { memcpy(g_imgpx, b + 8, (size_t)w * h * 2); g_imgw = w; g_imgh = h; } }
        } else { jx_img im; if (jx_img_parse(b, n, &im) == 0) { g_imgpx = (uint16_t *)malloc((size_t)im.w * im.h * 2); if (g_imgpx) { memcpy(g_imgpx, im.px, (size_t)im.w * im.h * 2); g_imgw = im.w; g_imgh = im.h; } } }
        free(b);
    }
    if (!g_imgpx) { toast(S("Не удалось показать картинку", "CANNOT SHOW IMAGE"), 0); return 0; }
    snprintf(g_vtitle, sizeof g_vtitle, "%s", jl_base(path)); g_scr = S_IMG; return 1;
}
static void draw_img(void) {
    char t[32];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    jx_fill(g_fb, 0, 0, SW, 34, K_BAR); jx_fill(g_fb, 0, 34, SW, 1, K_ROWE);
    Tm(12, 0, 34, K_ACC, 1, g_vtitle, 330);
    snprintf(t, sizeof t, "%dx%d", g_imgw, g_imgh); Tmr(SW - 12, 0, 34, K_DIM, 0, t, 110);
    if (g_imgpx) blit_fit(g_imgpx, g_imgw, g_imgh, 8, 40, SW - 16, 254);
    jx_fill(g_fb, 0, 298, SW, 22, K_BAR); jx_fill(g_fb, 0, 298, SW, 1, K_ROWE);
    Tm(12, 298, 22, K_DIM, 0, S("B назад", "B BACK"), SW - 24);
}

/* ---------------- батарея и состояние (Nokia, 5 сегментов) ---------------- */
static int g_bat_pct = -1, g_bat_chg, g_bat_mv, g_bat_none, g_cpu_mhz, g_cpu_lvl; static unsigned g_bat_raw = 0xffffffffu;
static uint32_t g_redraw_ms, g_redraw_max;
void jl_set_battery(int pct, int chg, int mv, unsigned raw, int none) { if (g_bat_pct != pct || g_bat_chg != chg || g_bat_mv / 20 != mv / 20 || g_bat_none != none) g_dirty = 1; g_bat_pct = pct; g_bat_chg = chg; g_bat_mv = mv; g_bat_raw = raw; g_bat_none = none; }
void jl_set_cpu(int mhz, int level) { if (g_cpu_mhz != mhz) g_dirty = 1; g_cpu_mhz = mhz; g_cpu_lvl = level; }
void jl_set_redraw_ms(uint32_t ms) { g_redraw_ms = ms; if (ms > g_redraw_max) g_redraw_max = ms; }
static void draw_battery(int x, int y) {
    int i, n, w = 40, h = 16;
    uint16_t on = (g_bat_pct >= 0 && g_bat_pct < 15 && !g_bat_chg) ? JX_RGB(240, 90, 80) : K_ACC;
    if (g_bat_none) { Tm(x, y, h, K_DIM, 0, "USB", 40); return; }
    jx_rrect(g_fb, x, y, w, h, 3, K_BAR, K_DIM);
    jx_fill(g_fb, x + w, y + 4, 3, h - 8, K_DIM);
    n = g_bat_pct < 0 ? 0 : (g_bat_pct * 5 + 50) / 100; if (g_bat_pct >= 3 && n < 1) n = 1; if (n > 5) n = 5;
    for (i = 0; i < 5; i++) jx_fill(g_fb, x + 3 + i * 7, y + 3, 6, h - 6, i < n ? on : K_ROW);
    if (g_bat_chg) { int bx = x - 9; jx_fill(g_fb, bx + 3, y + 1, 2, 6, K_ACC); jx_fill(g_fb, bx + 1, y + 7, 6, 2, K_ACC); jx_fill(g_fb, bx + 3, y + 9, 2, 6, K_ACC); }
}
static void stats_text(char *o, size_t cap) {
    char a[24] = "", b[24] = "";
    if (g_cpu_mhz > 0) snprintf(a, sizeof a, "%dMHz", g_cpu_mhz);
    if (g_bat_mv > 0) snprintf(b, sizeof b, "%d.%02dV", g_bat_mv / 1000, (g_bat_mv % 1000) / 10);
    snprintf(o, cap, "%s%s%s", a, a[0] && b[0] ? "  " : "", b);
}

/* ---------------- отрисовка общих частей ---------------- */
static void bar(const char *title, const char *right) {
    jx_fill(g_fb, 0, 0, SW, 34, K_BAR); jx_fill(g_fb, 0, 34, SW, 1, K_ROWE);
    Tm(12, 0, 34, K_ACC, 1, title, 300);
    if (right && right[0]) Tmr(364, 0, 34, K_DIM, 0, right, 120);
    draw_battery(SW - 58, 9);
}
static void hint(const char *s) {
    char st[48] = ""; int w = SW - 24;
    jx_fill(g_fb, 0, 298, SW, 22, K_BAR); jx_fill(g_fb, 0, 298, SW, 1, K_ROWE);
    if (g_set.show_stats) { stats_text(st, sizeof st); if (st[0]) { Tmr(SW - 10, 298, 22, K_ACC, 0, st, 150); w = SW - 24 - 150; } }
    Tm(12, 298, 22, K_DIM, 0, s, w);
}
static void draw_toast(void) {
    if (!g_toast[0]) return;
    if (g_toast_ok) jx_rrect(g_fb, 40, 120, 400, 70, 8, K_PANEL, K_SELE);
    else jx_rrect(g_fb, 40, 120, 400, 70, 8, JX_RGB(70, 30, 30), JX_RGB(230, 110, 110));
    Tmc(240, 120, 70, g_toast_ok ? K_TEXT : JX_RGB(240, 240, 240), 1, g_toast, 380);
}
static void draw_menu(void) {
    int i, h = g_mn_n * 30 + 26 + (g_mn_title[0] ? 28 : 0), y0 = (SH - h) / 2, y;
    if (!g_mn_n) return;
    jx_rrect(g_fb, 90, y0, 300, h, 8, K_PANEL, K_SELE);
    y = y0 + 10;
    if (g_mn_title[0]) { Tmc(240, y, 22, K_ACC, 0, g_mn_title, 280); y += 28; }
    for (i = 0; i < g_mn_n; i++, y += 30) {
        int sel = i == g_mn_sel;
        jx_rrect(g_fb, 102, y, 276, 28, 6, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        Tm(114, y, 28, K_TEXT, 1, g_mn_txt[i], 252);
    }
}
static const char *file_icon(const lit *e) {
    if (e->dir) return !strcmp(e->name, "..") ? "ui_icons/icon16_folder_up" : "ui_icons/icon16_folder";
    if (g_lmode == L_APPS || is_app(e->name)) return "ui_icons/icon16_chip";
    if (jl_sys_of_path(e->path) >= 0 && g_lmode != L_FILES) return "ui_icons/icon16_file_rom";
    if (jl_sys_of_path(e->path) >= 0) return "ui_icons/icon16_file_rom";
    if (jl_ext_in(e->name, "txt,cfg,log,ini,md,csv,xml,json,lua,c,h,cpp,py,bat,sh,inf,nfo,lst,m3u")) return "ui_icons/icon16_file_text";
    if (jl_ext_in(e->name, "jth,jxi")) return "ui_icons/icon16_file_image";
    return "ui_icons/icon16_file";
}

/* ---------------- яркость и громкость ---------------- */
static int bright_now(void) { return g_set.bright >= 1 ? g_set.bright : 3; }
static int vol_now(void) { return g_set.vol >= 0 ? g_set.vol : 5; }
static void hw_apply(void) { if (g_hw) g_hw(g_set.bright, g_set.vol); }
static void bv_change(int row, int d) {
    int v;
    if (row == 0) { v = bright_now() + d; if (v < 1) v = 1; if (v > 5) v = 5; g_set.bright = v; }   /* 0 гасит экран совсем — не допускаем */
    else { v = vol_now() + d; if (v < 0) v = 0; if (v > 10) v = 10; g_set.vol = v; }
    hw_apply(); jl_set_save(); jl_logu(row ? "volume set" : "brightness set", (unsigned)v);
}
static const jx_img *ring_icon(void) { char n[40]; snprintf(n, sizeof n, "status/brightness_ring_%02d", (bright_now() * 12 + 2) / 5); return icon(n); }
static const jx_img *vol_icon(void) { int v = vol_now(); char n[24]; snprintf(n, sizeof n, "status/volume_%d", v == 0 ? 0 : v < 4 ? 1 : v < 8 ? 2 : 3); return icon(n); }
/* значок, вписанный в квадрат sz x sz (ближайший сосед, с альфой) */
static int g_nsl_gen = 0;
static void icon_fit(const jx_img *im, int x, int y, int sz) {
    int dx, dy, w, h, ox, oy;
    if (!im || !im->w || !im->h) return;
    if (im->w <= sz && im->h <= sz) { jx_blit(g_fb, im, x + (sz - im->w) / 2, y + (sz - im->h) / 2); return; }
    if (im->w >= im->h) { w = sz; h = im->h * sz / im->w; } else { h = sz; w = im->w * sz / im->h; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    ox = x + (sz - w) / 2; oy = y + (sz - h) / 2;
    for (dy = 0; dy < h; dy++) for (dx = 0; dx < w; dx++) {
        int sx = dx * im->w / w, sy = dy * im->h / h, o = sy * im->w + sx, X = ox + dx, Y = oy + dy;
        unsigned al = im->a ? im->a[o] : 255, c = (unsigned)im->px[o * 2] | ((unsigned)im->px[o * 2 + 1] << 8);
        uint16_t *d;
        if (!al || X < 0 || Y < 0 || X >= g_fb->w || Y >= g_fb->h) continue;
        d = g_fb->px + Y * g_fb->stride + X;
        if (al >= 250) *d = (uint16_t)c;
        else {
            unsigned b = *d, ia = 255 - al;
            unsigned tr = ((c >> 11) & 31) * al + ((b >> 11) & 31) * ia + 128u, tg = ((c >> 5) & 63) * al + ((b >> 5) & 63) * ia + 128u, tb = (c & 31) * al + (b & 31) * ia + 128u;
            unsigned r = (tr + (tr >> 8)) >> 8, g = (tg + (tg >> 8)) >> 8, bl = (tb + (tb >> 8)) >> 8;
            *d = (uint16_t)((r << 11) | (g << 5) | bl);
        }
    }
}
static void draw_segments(int x, int y, int n, int on, int w, int h) {
    int i;
    for (i = 0; i < n; i++) jx_rrect(g_fb, x + i * (w + 4), y, w, h, 3, i < on ? K_ACC : K_ROW, i < on ? K_ACC : K_ROWE);
}
static void draw_bv(void) {
    const jx_img *a = ring_icon(), *b = vol_icon(); int r;
    jx_rrect(g_fb, 50, 76, 380, 166, 10, K_PANEL, K_SELE);
    Tmc(240, 82, 26, K_ACC, 0, S("Яркость и громкость", "BRIGHTNESS AND VOLUME"), 360);
    for (r = 0; r < 2; r++) {
        int y = 116 + r * 52, sel = r == g_bv_row; const jx_img *im = r ? b : a;
        jx_rrect(g_fb, 62, y, 356, 46, 8, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        icon_fit(im, 76, y + 7, 32);
        if (r == 0) draw_segments(122, y + 14, 6, bright_now(), 44, 18);
        else draw_segments(122, y + 14, 10, vol_now(), 24, 18);
    }
    Tmc(240, 220, 14, K_DIM, 0, S("влево/вправо изменить  вверх/вниз выбор", "LEFT/RIGHT CHANGE  UP/DOWN SELECT"), 370);
}

/* ---------------- мастер кнопок (встроен в лаунчер) ---------------- */
#define WZN 14
static const char *const WZ_BTN[WZN] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L1", "R1", "START", "SELECT", "R2", "L2" };
static const char *const WZ_RU[WZN] = { "ВВЕРХ", "ВНИЗ", "ВЛЕВО", "ВПРАВО", "A (ОК)", "B (НАЗАД)", "X (ИЗБРАННОЕ)", "Y (МЕНЮ)", "L1 (СТРАНИЦА ВВЕРХ)", "R1 (СТРАНИЦА ВНИЗ)", "START", "SELECT", "VOL+ (R2 В ИГРАХ)", "VOL- (L2 В ИГРАХ)" };
static const char *const WZ_EN[WZN] = { "UP", "DOWN", "LEFT", "RIGHT", "A (OK)", "B (BACK)", "X (FAVORITE)", "Y (MENU)", "L1 (PAGE UP)", "R1 (PAGE DOWN)", "START", "SELECT", "VOL+ (R2 IN GAMES)", "VOL- (L2 IN GAMES)" };
static int g_wz_on, g_wz_step, g_wz_skip, g_wz_dup; static uint32_t g_wz_val[WZN], g_wz_dupv, g_wz_last; static uint8_t g_wz_need[WZN]; static int g_wz_reask;
void jl_wz_start(void) { int i; g_wz_on = 1; g_wz_step = 0; g_wz_skip = 0; g_wz_dup = 0; g_wz_dupv = 0; g_wz_last = 0; g_wz_reask = 0; for (i = 0; i < WZN; i++) { g_wz_val[i] = 0; g_wz_need[i] = 0; } g_scr = S_WIZ; jl_log("key wizard: start"); g_dirty = 1; }
int jl_wz_active(void) { return g_wz_on; }
int jl_wz_n(void) { return WZN; }
uint32_t jl_wz_val(int i) { return i >= 0 && i < WZN ? g_wz_val[i] : 0; }
const char *jl_wz_btn(int i) { return i >= 0 && i < WZN ? WZ_BTN[i] : ""; }
/* val — «сырой» код кнопки (нажатие). 0 — продолжаем; 1 — готово (сохранить); 2 — отмена.
 * Занятая кнопка: первое нажатие — предупреждение с именем действия, второе подряд — кнопка переходит к новому
 * действию, а прежнее действие будет спрошено заново в конце. */
#define WZ_SKIPKEY 0x400u         /* кнопка A (код драйвера); удержание пропускает шаг */
#define WZ_CANCELKEY 0x800u       /* кнопка B; удержание 2 с — выход без сохранения */
#define WZ_HOLD_MS 1200u
#define WZ_CANCEL_MS 2000u
static uint32_t g_wz_pend, g_wz_t0, g_wz_bpend, g_wz_bt0; static int g_wz_prog, g_wz_bprog;
int jl_wz_progress(void) { return g_wz_pend ? g_wz_prog : 0; }
int jl_wz_cancel_progress(void) { return g_wz_bpend ? g_wz_bprog : 0; }
static int wz_do_skip(void) {
    g_dirty = 1; g_wz_pend = 0; g_wz_prog = 0; g_wz_dup = 0; g_wz_dupv = 0;
    jl_log2("wizard step skipped by A hold: ", g_wz_step < WZN ? WZ_BTN[g_wz_step] : "?");
    g_wz_val[g_wz_step] = 0; g_wz_need[g_wz_step] = 0; g_wz_step++;
    if (g_wz_reask) g_wz_step = WZN;
    if (g_wz_step >= WZN) {
        int i; for (i = 0; i < WZN; i++) if (g_wz_need[i]) { g_wz_step = i; g_wz_need[i] = 0; g_wz_reask = 1; return 0; }
        g_wz_on = 0; g_scr = S_HOME; return 1;
    }
    return 0;
}
static void wz_do_cancel(void) { g_wz_pend = g_wz_bpend = 0; g_wz_prog = g_wz_bprog = 0; g_wz_on = 0; g_scr = S_HOME; g_dirty = 1; jl_log("key wizard: cancelled (B hold)"); }
static int wz_feed_inner(uint32_t val);
/* type: KEY_TYPE_*. A: нажатие откладывается — короткое нажатие записывает кнопку, удержание >=1.2 с пропускает шаг.
 * B: так же, удержание >=2 с — выход без сохранения. Возврат: 0 — ждём; 1 — готово (сохранить); 2 — отмена. */
int jl_wz_key(uint32_t val, uint32_t type, uint32_t now) {
    if (type == 0x20000000u) {
        if (val == WZ_SKIPKEY && !g_wz_pend) { g_wz_pend = val; g_wz_t0 = now ? now : 1; g_wz_prog = 0; g_dirty = 1; return 0; }
        if (val == WZ_CANCELKEY && !g_wz_bpend) { g_wz_bpend = val; g_wz_bt0 = now ? now : 1; g_wz_bprog = 0; g_dirty = 1; return 0; }
        if (g_wz_pend) { uint32_t pv = g_wz_pend; g_wz_pend = 0; g_wz_prog = 0; { int r = wz_feed_inner(pv); if (r) return r; } }
        if (g_wz_bpend) { uint32_t pv = g_wz_bpend; g_wz_bpend = 0; g_wz_bprog = 0; { int r = wz_feed_inner(pv); if (r) return r; } }
        return wz_feed_inner(val);
    }
    if (g_wz_pend && val == g_wz_pend && (type & 0x07000000u)) {      /* отпускание A */
        uint32_t pv = g_wz_pend, el = now - g_wz_t0; g_wz_pend = 0; g_wz_prog = 0; g_dirty = 1;
        if (el >= WZ_HOLD_MS) return 0;
        return wz_feed_inner(pv);
    }
    if (g_wz_bpend && val == g_wz_bpend && (type & 0x07000000u)) {    /* отпускание B */
        uint32_t pv = g_wz_bpend, el = now - g_wz_bt0; g_wz_bpend = 0; g_wz_bprog = 0; g_dirty = 1;
        if (el >= WZ_CANCEL_MS) { wz_do_cancel(); return 2; }
        return wz_feed_inner(pv);
    }
    if (g_wz_pend && val == g_wz_pend && (type == 0x10000000u || type == 0x08000000u)) { if (now - g_wz_t0 >= WZ_HOLD_MS) return wz_do_skip(); }
    if (g_wz_bpend && val == g_wz_bpend && (type == 0x10000000u || type == 0x08000000u)) { if (now - g_wz_bt0 >= WZ_CANCEL_MS) { wz_do_cancel(); return 2; } }
    return 0;
}
/* вызывается таймером: обновляет полоски удержания. Возврат: 0 — ничего; 1 — готово (сохранить); 2 — перерисовать/отмена (проверить jl_wz_active) */
int jl_wz_tick(uint32_t now) {
    uint32_t el; int p;
    if (!g_wz_on) return 0;
    if (g_wz_pend) {
        el = now - g_wz_t0;
        if (el >= 4000u) { g_wz_pend = 0; g_wz_prog = 0; g_dirty = 1; return 2; }   /* потеряно отпускание: сбросить */
        p = (int)(el * 100u / WZ_HOLD_MS); if (p > 100) p = 100;
        if (p != g_wz_prog) { g_wz_prog = p; g_dirty = 1; }
        if (el >= WZ_HOLD_MS) return wz_do_skip() ? 1 : 2;
    }
    if (g_wz_bpend) {
        el = now - g_wz_bt0;
        if (el >= 6000u) { g_wz_bpend = 0; g_wz_bprog = 0; g_dirty = 1; return 2; }
        p = (int)(el * 100u / WZ_CANCEL_MS); if (p > 100) p = 100;
        if (p != g_wz_bprog) { g_wz_bprog = p; g_dirty = 1; }
        if (el >= WZ_CANCEL_MS) { wz_do_cancel(); return 2; }
    }
    return 0;
}
int jl_wz_feed(uint32_t val) { return wz_feed_inner(val); }
static int wz_feed_inner(uint32_t val) {
    int i; g_dirty = 1; g_wz_dup = 0;
    {
        for (i = 0; i < WZN; i++) if (i != g_wz_step && g_wz_val[i] == val && val) break;
        if (i < WZN) {
            char t[64];
            snprintf(t, sizeof t, "wizard dup 0x%x held by %s (want %s)", (unsigned)val, WZ_BTN[i], WZ_BTN[g_wz_step]); jl_log(t);
            if (g_wz_dupv == val) { g_wz_val[i] = 0; g_wz_need[i] = 1; g_wz_dupv = 0; }   /* второй раз подряд — забрать кнопку */
            else { g_wz_dup = i + 1; g_wz_dupv = val; return 0; }
        }
        g_wz_dupv = 0; g_wz_skip = 0; g_wz_val[g_wz_step] = val; g_wz_need[g_wz_step] = 0; g_wz_step++;
        { char t[48]; snprintf(t, sizeof t, "wizard %s = 0x%x", WZ_BTN[g_wz_step - 1], (unsigned)val); jl_log(t); }
    }
    if (g_wz_reask) g_wz_step = WZN;      /* переспрашивали забранную кнопку — назад к проверке остальных */
    if (g_wz_step >= WZN) {
        for (i = 0; i < WZN; i++) if (g_wz_need[i]) { g_wz_step = i; g_wz_need[i] = 0; g_wz_reask = 1; return 0; }   /* переспросить забранные кнопки */
        g_wz_on = 0; g_scr = S_HOME; return 1;
    }
    return 0;
}
static void draw_wiz(void) {
    int i; char t[60];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    bar(S("Мастер кнопок", "KEY WIZARD"), "");
    snprintf(t, sizeof t, "%d/%d", g_wz_step + 1 > WZN ? WZN : g_wz_step + 1, WZN); Tmr(364, 0, 34, K_DIM, 0, t, 80);
    Tmc(240, 50, 26, K_DIM, 0, S("Нажмите кнопку для действия:", "PRESS THE BUTTON FOR:"), 440);
    jx_rrect(g_fb, 40, 84, 400, 70, 10, K_PANEL, K_SELE);
    Tmc(240, 84, 70, K_ACC, 1, g_wz_step < WZN ? S(WZ_RU[g_wz_step], WZ_EN[g_wz_step]) : "", 380);
    for (i = 0; i < WZN; i++) jx_rrect(g_fb, 40 + i * 28, 170, 25, 14, 3, i < g_wz_step ? (g_wz_val[i] ? K_ACC : K_ROWE) : K_ROW, i == g_wz_step ? K_TEXT : K_ROWE);
    if (g_wz_dup) { char d[100]; snprintf(d, sizeof d, "%s %s", S("Занята:", "USED BY:"), WZ_BTN[g_wz_dup - 1]);
        Tmc(240, 190, 22, JX_RGB(240, 140, 120), 0, d, 440);
        Tmc(240, 214, 22, JX_RGB(240, 140, 120), 0, S("Нажмите ещё раз - забрать кнопку", "PRESS AGAIN TO TAKE IT"), 440); }
    else Tmc(240, 196, 22, K_DIM, 0, S("Нажмите нужную кнопку на консоли", "PRESS THE BUTTON ON THE CONSOLE"), 440);
    {   /* полоска «пропустить»: удерживайте A; полоска «выход»: удерживайте B */
        int pr = g_wz_pend ? g_wz_prog : 0, cp = g_wz_bpend ? g_wz_bprog : 0, bx = 90, bw = 300;
        Tmc(240, 222, 20, pr ? K_ACC : K_DIM, 0, S("Пропустить шаг: удерживайте A", "SKIP STEP: HOLD A"), 440);
        jx_rrect(g_fb, bx, 244, bw, 14, 5, K_ROW, K_ROWE);
        if (pr > 0) jx_rrect(g_fb, bx + 2, 246, (bw - 4) * pr / 100 > 6 ? (bw - 4) * pr / 100 : 6, 10, 4, K_ACC, K_ACC);
        Tmc(240, 262, 20, cp ? JX_RGB(240, 140, 120) : K_DIM, 0, S("Выйти без сохранения: удерживайте B", "EXIT WITHOUT SAVING: HOLD B"), 440);
        jx_rrect(g_fb, bx, 284, bw, 14, 5, K_ROW, K_ROWE);
        if (cp > 0) jx_rrect(g_fb, bx + 2, 286, (bw - 4) * cp / 100 > 6 ? (bw - 4) * cp / 100 : 6, 10, 4, JX_RGB(240, 140, 120), JX_RGB(240, 140, 120));
    }
    hint(S("A - пропуск, B - выход (удерживать)", "HOLD A: SKIP   HOLD B: EXIT"));
}

/* ---------------- главный экран ---------------- */
static void draw_home(void) {
    int i, per = 20, page = g_hsel / per, first = page * per, pages = (g_nh + per - 1) / per; char t[40];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    bar("JELLIX", jl_card_ok() ? "" : S("нет карты", "NO SD"));
    {
        const jx_img *a = ring_icon(), *b = vol_icon(); int x = SW - 12;
        x = 416; x -= 22; icon_fit(b, x, 6, 22); x -= 26; icon_fit(a, x, 6, 22);
    }
    for (i = 0; i < per && first + i < g_nh; i++) {
        int idx = first + i, col = i % 5, row = i / 5, x = 6 + col * 94, y = 42 + row * 58, sel = idx == g_hsel;
        const jx_img *im = icon(g_h[idx].icon);
        jx_rrect(g_fb, x, y, 90, 54, 6, sel ? K_SEL : K_PANEL, sel ? K_SELE : K_PANELE);
        jx_rrect(g_fb, x + 29, y + 2, 32, 30, 6, sel ? g_c.sel : K_BG, sel ? K_SELE : K_ROWE);
        if (im) jx_blit(g_fb, im, x + 45 - im->w / 2, y + 17 - im->h / 2);
        tile_label(x + 45, y, g_h[idx].label);
    }
    if (pages > 1) { snprintf(t, sizeof t, "%d/%d", page + 1, pages); Tmr(362, 0, 34, K_DIM, 0, t, 50); }
    hint(S("A открыть  Y меню  X избранное", "A OPEN  Y MENU  X FAVORITE"));
    draw_toast();
}

/* ---------------- списки ---------------- */
static void draw_list(void) {
    int i, rows = 8, panel = (g_lmode == L_GAME || g_lmode == L_FAV || g_lmode == L_REC), lw = panel ? 300 : 448; char t[40];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    snprintf(t, sizeof t, "%d/%d", g_nli ? g_lsel + 1 : 0, g_nli);
    bar(g_ltitle, t);
    if (g_jump && panel) { char l[8]; int c = g_jump; if (c >= 0x430 && c <= 0x44F) c -= 0x20; else if (c == 0x451) c = 0x401; else if (c >= 'a' && c <= 'z') c -= 32;
        if (c < 0x80) { l[0] = (char)c; l[1] = 0; } else { l[0] = (char)(0xC0 | (c >> 6)); l[1] = (char)(0x80 | (c & 0x3F)); l[2] = 0; }
        Tmr(SW - 70, 0, 34, K_TEXT, 1, g_jump == '#' ? "#" : l, 30); }
    if (!g_nli) Tmc(240, 120, 60, K_DIM, 1, S("Здесь пусто", "EMPTY"), 400);
    for (i = 0; i < rows && g_ltop + i < g_nli; i++) {
        int idx = g_ltop + i, y = 40 + i * 32, sel = idx == g_lsel; const lit *e = &LI(idx); char nm[64]; const jx_img *im;
        jx_rrect(g_fb, 8, y, lw, 30, 6, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        im = g_lmode == L_APPS ? icon("ui_icons/icon16_chip") : icon(file_icon(e));
        if (im) jx_blit(g_fb, im, 16, y + 7);
        disp_name(e, nm, sizeof nm);
        if (e->dir && strcmp(e->name, "..")) { size_t n = strlen(nm); if (n + 2 < sizeof nm) { nm[n] = '/'; nm[n + 1] = 0; } }
        Tm(40, y, 30, e->dir ? K_ACC : K_TEXT, 1, nm, lw - 56 - (e->fav ? 16 : 0));
        if (e->fav) draw_star(8 + lw - 20, y + 10, K_ACC);
    }
    if (g_nli > rows) {
        int h = 256 * rows / g_nli, y; if (h < 16) h = 16;
        y = 40 + (256 - h) * g_ltop / (g_nli - rows);
        jx_fill(g_fb, 462, 40, 4, 256, K_PANEL); jx_fill(g_fb, 462, y, 4, h, K_SELE);
    }
    if (panel && g_nli) {   /* правая панель: обложка/скриншот, система, избранное */
        const lit *e = &LI(g_lsel); int px = 316, pw = 144;
        jx_rrect(g_fb, px, 40, pw, 100, 6, K_PANEL, K_PANELE);
        cover_for(e);
        if (g_cok) blit_fit(g_cov, g_cw, g_ch, px + 4, 44, pw - 8, 92);
        else Tmc(px + pw / 2, 40, 100, K_DIM, 0, e->dir ? "" : S("нет скриншота", "NO PICTURE"), pw - 8);
        if (e->sys >= 0) Tm(px, 146, 22, K_ACC, 0, g_sys[e->sys].name, pw);
        if (!e->dir) {
            if (e->fav) { draw_star(px, 174, K_ACC); Tm(px + 14, 168, 22, K_TEXT, 0, S("в избранном", "FAVORITE"), pw - 14); }
            else Tm(px, 168, 22, K_DIM, 0, S("X: в избранное", "X: FAVORITE"), pw);
            {   /* сколько слотов с миниатюрами */
                static char nsl_key[PATHN + 8]; static int nsl_val = -1, nsl_gen = -1, nsl_sys = -2;
                int k, nsl = 0; char p[PATHN + 40], s[40];
                if (nsl_gen == g_nsl_gen && nsl_sys == e->sys && !strcmp(e->path, nsl_key)) nsl = nsl_val;
                else {
                    if (e->sys >= 0) for (k = 0; k < 8; k++) { jl_path_state(e->sys, e->path, k, p, sizeof p); if (jl_fexists(p)) nsl++; }
                    strncpy(nsl_key, e->path, sizeof nsl_key - 1); nsl_key[sizeof nsl_key - 1] = 0;
                    nsl_val = nsl; nsl_gen = g_nsl_gen; nsl_sys = e->sys;
                }
                snprintf(s, sizeof s, "%s: %d", S("Сохранений", "SAVES"), nsl);
                Tm(px, 192, 22, K_DIM, 0, s, pw);
            }
        }
    }
    if (g_lmode == L_APPS) hint(S("A запустить   B назад", "A RUN   B BACK"));
    else if (panel) hint(S("A игра  X избр.  Y меню  L1/R1 буква  B назад", "A PLAY  X FAV  Y MENU  L1/R1 LETTER  B BACK"));
    else hint(S("A открыть   B назад   L1/R1 буква", "A OPEN   B BACK   L1/R1 LETTER"));
    draw_toast();
}

/* ---------------- слоты ---------------- */
static void open_slots(const char *rom, int sys) {
    int k;
    g_nsl_gen++;
    if (rom != g_rom) { strncpy(g_rom, rom, sizeof g_rom - 1); g_rom[sizeof g_rom - 1] = 0; }
    g_rom_sys = sys; g_slot_sel = 0;
    for (k = 0; k < 8; k++) {
        char p[PATHN + 40]; g_slok[k] = 0;
        jl_path_state(sys, rom, k, p, sizeof p);
        if (jl_fexists(p) && load_thumb(p, g_slp[k], &g_slw[k], &g_slh[k])) g_slok[k] = 1;
    }
    g_scr = S_SLOTS;
}
static void draw_slots(void) {
    int k; char nm[64], t[24];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    jl_noext(jl_base(g_rom), nm, sizeof nm);
    bar(nm, g_rom_sys >= 0 ? g_sys[g_rom_sys].name : "");
    for (k = 0; k < 8; k++) {
        int col = k % 4, row = k / 4, x = 10 + col * 118, y = 42 + row * 126, sel = k == g_slot_sel;
        jx_rrect(g_fb, x, y, 112, 118, 6, sel ? K_SEL : K_PANEL, sel ? K_SELE : K_PANELE);
        jx_fill(g_fb, x + 4, y + 4, 104, 78, K_BG);
        if (g_slok[k]) blit_fit(g_slp[k], g_slw[k], g_slh[k], x + 4, y + 4, 104, 78);
        else Tmc(x + 56, y + 4, 78, K_DIM, 0, S("пусто", "EMPTY"), 100);
        if (k == 0) snprintf(t, sizeof t, "%s", S("Авто", "AUTO")); else snprintf(t, sizeof t, "%s %d", S("Слот", "SLOT"), k);
        Tmc(x + 56, y + 86, 28, sel ? K_TEXT : K_DIM, 0, t, 104);
    }
    hint(S("A играть   B назад   (скриншоты пишет эмулятор)", "A PLAY   B BACK   (SCREENSHOTS COME FROM THE EMULATOR)"));
}

/* ---------------- настройки ---------------- */
static const char *onoff_txt(int v) { return v ? S("Вкл", "ON") : S("Выкл", "OFF"); }
static void set_row(int id, char *lab, size_t lc, char *val, size_t vc) {
    const char *l = "", *v = ""; char buf[60]; val[0] = 0;
    switch (id) {
    case R_BRIGHT: l = S("Яркость экрана", "BRIGHTNESS"); snprintf(buf, sizeof buf, "%d / 5", bright_now()); v = buf; break;
    case R_VOL: l = S("Громкость", "VOLUME"); snprintf(buf, sizeof buf, "%d / 10", vol_now()); v = buf; break;
    case R_LANG: l = S("Язык", "LANGUAGE"); v = g_set.lang ? "English" : (g_hasf ? "Русский" : "Russian"); break;
    case R_THEME: l = S("Тема", "THEME"); v = g_set.theme; break;
    case R_THUMB: l = S("Значок из скриншота", "SCREENSHOT AS ICON"); v = onoff_txt(g_set.thumb); break;
    case R_TFAV: l = S("Плитка «Избранное»", "FAVORITES TILE"); v = onoff_txt(g_set.tile_fav); break;
    case R_TREC: l = S("Плитка «Недавние»", "RECENT TILE"); v = onoff_txt(g_set.tile_rec); break;
    case R_TCONT: l = S("Плитка «Продолжить»", "CONTINUE TILE"); v = onoff_txt(g_set.tile_cont); break;
    case R_SORT: l = S("Сортировка игр", "SORT GAMES"); v = g_set.sort_desc ? S("Я..А", "Z..A") : S("А..Я", "A..Z"); break;
    case R_FAVFIRST: l = S("Избранное сверху", "FAVORITES FIRST"); v = onoff_txt(g_set.fav_first); break;
    case R_HIDEEXT: l = S("Скрывать расширения", "HIDE EXTENSIONS"); v = onoff_txt(g_set.hide_ext); break;
    case R_VERB: l = S("Подробный лог", "VERBOSE LOG"); v = onoff_txt(g_set.verbose); break;
    case R_EMU: l = S("Эмуляторы и .so", "EMULATORS AND .SO"); v = ">"; break;
    case R_BAK: l = S("Создать резервную копию", "CREATE BACKUP"); v = ">"; break;
    case R_RESTORE: l = S("Загрузить резервную копию", "RESTORE BACKUP"); v = ">"; break;
    case R_WIZ: l = S("Мастер кнопок", "KEY WIZARD"); v = ">"; break;
    case R_SAVER: l = S("Экран гаснет через", "SCREEN DIM AFTER"); { static const int T[5] = {0, 1, 2, 5, 10};
        int ix = g_set.saver_idx; if (ix < 0 || ix > 4) ix = 0;
        if (T[ix]) snprintf(buf, sizeof buf, "%d %s", T[ix], S("мин", "MIN")); else snprintf(buf, sizeof buf, "%s", S("никогда", "NEVER")); v = buf; } break;
    case R_STANDBY: l = S("Автовыключение", "AUTO STANDBY"); { static const int T[7] = {0,1,2,5,10,30,60}; int ix = g_set.standby_idx; if (ix < 0 || ix > 6) ix = 0; if (T[ix]) snprintf(buf, sizeof buf, "%d %s", T[ix], S("мин", "MIN")); else snprintf(buf, sizeof buf, "%s", S("никогда", "NEVER")); v = buf; } break;
    case R_STATS: l = S("Строка состояния внизу", "STATUS LINE"); v = onoff_txt(g_set.show_stats); break;
    case R_EVIEW: l = S("Экран в играх", "GAME SCREEN"); v = g_set.emu_view == 2 ? S("на весь экран", "STRETCH") : g_set.emu_view == 0 ? S("по высоте, рамки", "FIT HEIGHT") : S("целый масштаб", "INTEGER"); break;
    case R_CPU: l = S("Скорость процессора", "CPU SPEED"); v = g_set.cpu_idx == 2 ? S("максимум", "MAX") : g_set.cpu_idx == 1 ? S("быстрый", "FAST") : S("авто", "AUTO"); break;
    case R_KEYRAW: l = S("Сырые кнопки (L1/R1)", "RAW KEYS (L1/R1)"); v = onoff_txt(g_set.key_raw); break;
    case R_DEV: l = S("Страница разработчика", "DEVELOPER PAGE"); v = ">"; break;
    case R_ABOUT: l = S("О системе", "ABOUT"); v = ">"; break;
    }
    copy_text(lab, lc, l); copy_text(val, vc, v);
}
static void draw_settings(void) {
    int i, rows = 8; char lab[70], val[40], t[24];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    snprintf(t, sizeof t, "%d/%d", g_set_sel + 1, R_COUNT);
    bar(S("Настройки", "SETTINGS"), t);
    for (i = 0; i < rows && g_set_top + i < R_COUNT; i++) {
        int id = g_set_top + i, y = 40 + i * 32, sel = id == g_set_sel;
        jx_rrect(g_fb, 8, y, 448, 30, 6, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        set_row(id, lab, sizeof lab, val, sizeof val);
        Tm(18, y, 30, K_TEXT, 1, lab, 300);
        Tmr(446, y, 30, sel ? K_TEXT : K_ACC, 1, val, 130);
    }
    {
        int h = 256 * rows / R_COUNT, y; if (h < 16) h = 16;
        y = 40 + (256 - h) * g_set_top / (R_COUNT - rows);
        jx_fill(g_fb, 462, 40, 4, 256, K_PANEL); jx_fill(g_fb, 462, y, 4, h, K_SELE);
    }
    hint(S("A или вправо: изменить   влево: назад   B назад", "A OR RIGHT: CHANGE   LEFT: PREVIOUS   B BACK"));
    draw_toast(); draw_menu();
}

/* ---------------- эмуляторы ---------------- */
static void emu_scan(void) {
    int i;
    for (i = 0; i < g_nsys; i++) {
        char dir[PATHN]; DIR *d; struct dirent *e;
        g_ncapp[i] = 1; g_clib[i][0][0] = 0; g_capp[i][0][0] = 0; g_nclib[i] = 1;
        {   /* собственный Jellix-эмулятор: есть ядро jellix/cores/<id>.so - предлагаем его в выборе */
            char a[PATHN], c[PATHN];
            if (!path_join2(a, sizeof a, g_root, "jellix/emulator.app") || !path_join3(c, sizeof c, g_root, "jellix/cores", g_sys[i].id)) continue;
            { size_t cn = strlen(c); if (cn + 3u < sizeof c) { memcpy(c + cn, ".so", 4u); } else c[0] = 0; }
            if (jl_fexists(a) && jl_fexists(c)) {
                snprintf(g_capp[i][g_ncapp[i]], PATHN, "jellix/emulator.app"); g_ncapp[i]++;
                snprintf(g_clib[i][g_nclib[i]], PATHN, "jellix/cores/%.11s.so", g_sys[i].id); g_nclib[i]++;
            }
        }
        if (!path_join3(dir, sizeof dir, g_root, "jellix/emu", g_sys[i].id)) continue;
        d = opendir(dir); if (!d) continue;
        while ((e = readdir(d))) {
            size_t n = strlen(e->d_name);
            if (IS_DIR(e) || e->d_name[0] == '.' || n < 4 || n > 60) continue;
            if (is_app(e->d_name) && g_ncapp[i] < NCAND) { if (path_join3(g_capp[i][g_ncapp[i]], PATHN, "jellix/emu", g_sys[i].id, e->d_name)) g_ncapp[i]++; }
            else if (!jl_icmp(e->d_name + n - 3, ".so") && g_nclib[i] < NCAND) { if (path_join3(g_clib[i][g_nclib[i]], PATHN, "jellix/emu", g_sys[i].id, e->d_name)) g_nclib[i]++; }
        }
        closedir(d);
    }
}
static int cand_index(char (*c)[PATHN], int n, const char *cur) { int k; for (k = 1; k < n; k++) if (!strcmp(c[k], cur)) return k; return 0; }
static void emu_change(int si, int what, int dir) {   /* what 0 = приложение, 1 = библиотека */
    int n = what ? g_nclib[si] : g_ncapp[si], k;
    char *cur = what ? g_set.lib[si] : g_set.emu[si];
    k = cand_index(what ? g_clib[si] : g_capp[si], n, cur);
    k = (k + dir + n) % n;
    strcpy(cur, (what ? g_clib[si] : g_capp[si])[k]);
    jl_set_save(); jl_log2(what ? "lib select" : "emu select", cur[0] ? cur : "(default)");
}
static void short_name(const char *p, char *out, size_t cap, const char *def) { if (p && p[0]) snprintf(out, cap, "%s", jl_base(p)); else snprintf(out, cap, "%s", def); }
static void draw_emus(void) {
    int i, rows = 8, top = g_emu_sel >= rows ? g_emu_sel - rows + 1 : 0; char t[24], a[60], l[60];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    snprintf(t, sizeof t, "%d/%d", g_emu_sel + 1, g_nsys);
    bar(S("Эмуляторы и библиотеки", "EMULATORS AND LIBRARIES"), t);
    for (i = 0; i < rows && top + i < g_nsys; i++) {
        int s = top + i, y = 40 + i * 32, sel = s == g_emu_sel;
        jx_rrect(g_fb, 8, y, 448, 30, 6, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        short_name(g_set.emu[s][0] ? g_set.emu[s] : (strcmp(g_sys[s].app, "stock") ? g_sys[s].app : ""), a, sizeof a, S("штатный", "STOCK"));
        short_name(g_set.lib[s][0] ? g_set.lib[s] : g_sys[s].lib_src, l, sizeof l, S("штатная", "STOCK"));
        Tm(18, y, 30, K_TEXT, 0, g_sys[s].name, 140);
        Tm(164, y, 30, K_ACC, 0, a, 140);
        Tm(312, y, 30, K_TEXT, 0, l, 138);
    }
    {
        int si = g_emu_sel; char b[120];
        snprintf(b, sizeof b, "%s: jellix/emu/%s/ (.app %d, .so %d)", S("Свои файлы", "YOUR FILES"), g_sys[si].id, g_ncapp[si] - 1, g_nclib[si] - 1);
        Tm(12, 276, 20, K_DIM, 0, b, 456);
    }
    hint(S("A: эмулятор   L1/R1: библиотека .so   B назад", "A: EMULATOR   L1/R1: LIBRARY   B BACK"));
    draw_toast();
}

/* ---------------- резервные копии ---------------- */
static void draw_bak(void) {
    int i; char inf[40], t[80];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    bar(S("Загрузить резервную копию", "RESTORE BACKUP"), "");
    for (i = 0; i < NBAK; i++) {
        int y = 40 + i * 40, sel = i == g_bak_sel, ok = jl_bak_info(i, inf, sizeof inf);
        jx_rrect(g_fb, 8, y, 448, 36, 6, sel ? K_SEL : K_ROW, sel ? K_SELE : K_ROWE);
        if (inf[0]) snprintf(t, sizeof t, "%s %d: %s %s", S("Копия", "BACKUP"), i + 1, S("файлов", "FILES"), inf);
        else snprintf(t, sizeof t, "%s %d: %s", S("Копия", "BACKUP"), i + 1, S("пусто", "EMPTY"));
        (void)ok;
        Tm(18, y, 36, inf[0] ? K_TEXT : K_DIM, 1, t, 430);
    }
    Tm(12, 170, 40, K_DIM, 0, S("В копию входят настройки, избранное, недавние, раскладка кнопок", "BACKUP HOLDS SETTINGS, FAVORITES, RECENT, KEYMAP"), 456);
    Tm(12, 188, 20, K_DIM, 0, S("и папки saves и states (сохранения и скриншоты).", "AND THE saves AND states FOLDERS."), 456);
    hint(S("A загрузить   B назад", "A RESTORE   B BACK"));
    draw_toast(); draw_menu();
}

/* ---------------- о системе ---------------- */
static void draw_about(void) {
    char t[300]; int y = 44;
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    bar(S("О системе", "ABOUT"), "");
#define ROWL(lbl, val) do { Tm(14, y, 20, K_DIM, 0, lbl, 190); Tm(210, y, 20, K_TEXT, 0, val, 262); y += 21; } while (0)
    snprintf(t, sizeof t, "Jellix launcher %s (%s)", JL_VERSION, __DATE__); ROWL(S("Версия", "VERSION"), t);
    ROWL(S("Карта SD", "SD CARD"), jl_card_ok() ? S("доступна", "OK") : S("нет", "NO"));
    ROWL(S("Шрифты", "FONTS"), g_hasf ? "OK" : S("нет", "MISSING"));
    ROWL(S("Тема", "THEME"), g_set.theme);
    ROWL(S("Штатные приложения", "STOCK APPS"), g_zapps[0] ? g_zapps + strlen(g_root) + 1 : S("не найдены", "NOT FOUND"));
    ROWL(S("Штатный эмулятор", "STOCK EMULATOR"), g_emu[0] ? g_emu + strlen(g_root) : S("не найден", "NOT FOUND"));
    snprintf(t, sizeof t, "%d", g_nsys); ROWL(S("Систем", "SYSTEMS"), t);
    snprintf(t, sizeof t, "%d / %d", g_nfav, g_nrec); ROWL(S("Избранное / недавние", "FAVORITES / RECENT"), t);
    snprintf(t, sizeof t, "%d / %d", g_nh, g_nap); ROWL(S("Плиток / приложений", "TILES / APPS"), t);
    ROWL(S("Настройки", "SETTINGS"), "jellix/settings.cfg");
    ROWL(S("Эмуляторы", "EMULATORS"), "jellix/emulators.cfg");
    ROWL(S("Лог", "LOG"), "jellix/launcher_log.txt");
    hint(S("B назад   A повторное сканирование", "B BACK   A RESCAN"));
}

/* ---------------- страница разработчика ---------------- */
static int file_has(const char *rel) { char p[220]; FILE *f; snprintf(p, sizeof p, "%s/%s", g_root, rel); f = fopen(p, "rb"); if (f) { fclose(f); return 1; } return 0; }
static void draw_dev(void) {
    char t[200], buf[1400]; int y = 40, n = 0, i; FILE *f; char p[220];
    jx_fill(g_fb, 0, 0, SW, SH, K_BG);
    bar(S("Разработчик", "DEVELOPER"), "");
#define DR(lbl, ok) do { Tm(14, y, 18, K_DIM, 0, lbl, 150); Tm(170, y, 18, (ok) ? K_TEXT : K_ACC, 0, (ok) ? "OK" : S("нет", "MISSING"), 60); y += 17; } while (0)
    DR("emulator.app", file_has("jellix/emulator.app")); DR("nes.so", file_has("jellix/cores/nes.so"));
    DR("gb.so", file_has("jellix/cores/gb.so")); DR("chip8.so", file_has("jellix/cores/chip8.so"));
    DR("keymap.txt", file_has("jellix/keymap.txt")); DR("emulators.cfg", file_has("jellix/emulators.cfg"));
    DR(S("Карта SD", "SD CARD"), jl_card_ok());
#undef DR
    snprintf(t, sizeof t, "%s %s", S("Версия", "VERSION"), JL_VERSION); Tm(250, 40, 18, K_TEXT, 0, t, 220);
    snprintf(t, sizeof t, "%s %d", S("Систем", "SYSTEMS"), g_nsys); Tm(250, 57, 18, K_TEXT, 0, t, 220);
    snprintf(t, sizeof t, "%s %d/%d", S("Избр./недавн.", "FAV/REC"), g_nfav, g_nrec); Tm(250, 74, 18, K_TEXT, 0, t, 220);
    snprintf(t, sizeof t, "BAT %d%% %dmV raw=%x", g_bat_pct, g_bat_mv, g_bat_raw); Tm(250, 91, 18, K_TEXT, 0, t, 220);
    snprintf(t, sizeof t, "CPU %dMHz lvl=%d  draw %u/%ums", g_cpu_mhz, g_cpu_lvl, (unsigned)g_redraw_ms, (unsigned)g_redraw_max); Tm(250, 108, 18, K_TEXT, 0, t, 220);
    snprintf(p, sizeof p, "%s/jellix/launcher_log.txt", g_root); f = fopen(p, "rb");
    Tm(14, y + 4, 18, K_ACC, 0, S("Конец лога:", "LOG TAIL:"), 200); y += 22;
    if (f) {
        long sz; fseek(f, 0, SEEK_END); sz = ftell(f); if (sz > 1300) sz = 1300; fseek(f, -sz, SEEK_END);
        n = (int)fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
        {   char *ln[16]; int nl = 0; char *c = buf;
            for (i = 0; i < n; i++) if (buf[i] == '\n') { buf[i] = 0; if (nl < 16) ln[nl++] = c; c = buf + i + 1; }
            { int from = nl > 8 ? nl - 8 : 0; if (from < 1 && nl > 1) from = 1;
              for (i = from; i < nl && y < SH - 28; i++) { Tm(14, y, 16, K_DIM, 0, ln[i], 452); y += 16; } }
        }
    } else Tm(14, y, 16, K_DIM, 0, S("лог пока не создан", "NO LOG YET"), 400);
    hint(S("B назад", "B BACK"));
}

void jl_toast_ext(const char *m) { toast(m, 0); g_dirty = 1; }

void jl_draw(void) {
    if (!g_fb) return;
    switch (g_scr) {
    case S_HOME: draw_home(); break;
    case S_LIST: draw_list(); break;
    case S_SET: draw_settings(); break;
    case S_EMU: draw_emus(); break;
    case S_TEXT: draw_text(); break;
    case S_HEX: draw_hex(); break;
    case S_IMG: draw_img(); break;
    case S_SLOTS: draw_slots(); draw_toast(); break;
    case S_BAK: draw_bak(); break;
    case S_WIZ: draw_wiz(); break;
    case S_DEV: draw_dev(); break;
    default: draw_about(); break;
    }
    if (g_mn_n) draw_menu();
    if (g_bv_open) draw_bv();
}
void jl_draw_wait(int secs) {
    act_canvas cv; char b[64]; int card = jl_card_ok();
    cv.px = g_fb->px; cv.w = g_fb->w; cv.h = g_fb->h;
    act_cv_fill(&cv, 0, 0, SW, SH, ACT_RGB565(6, 12, 14));
    act_cv_text(&cv, 120, 90, 6, ACT_RGB565(92, 225, 184), "JELLIX");
    act_cv_text(&cv, 120, 170, 2, ACT_RGB565(230, 236, 236), "LOADING");
    (void)b; (void)card;
    { int k; for (k = 0; k < 6; k++) act_cv_fill(&cv, 120 + k * 22, 206, 16, 8, k <= (secs % 6) ? ACT_RGB565(92, 225, 184) : ACT_RGB565(30, 50, 52)); }
    if (secs >= 15) act_cv_text(&cv, 40, 250, 1, ACT_RGB565(255, 200, 80),
        card ? "NO /JELLIX/ASSETS FOLDER ON THE CARD" : "CHECK THE SD CARD (JELLIX FOLDER)");
}

/* ---------------- запуск ---------------- */
int jl_dirty(void) { return g_dirty; }
void jl_set_dirty(int v) { g_dirty = v; }
const char *jl_log_line(void) { return g_logl; }
void jl_set_present(void (*f)(void)) { g_present = f; }
void jl_set_hw(void (*f)(int, int)) { g_hw = f; }

void jl_log_header(void) {
    char t[400]; int i;
    snprintf(t, sizeof t, "Jellix launcher %s build %s %s", JL_VERSION, __DATE__, __TIME__); jl_log(t);
    jl_log2("root", g_root); jl_log2("zapps", g_zapps[0] ? g_zapps : "(none)"); jl_log2("stock emulator", g_emu[0] ? g_emu : "(none)");
    snprintf(t, sizeof t, "settings lang=%s theme=%s thumb=%d tile_fav=%d tile_rec=%d tile_cont=%d sort=%s fav_first=%d hide_ext=%d verbose=%d",
             g_set.lang ? "en" : "ru", g_set.theme, g_set.thumb, g_set.tile_fav, g_set.tile_rec, g_set.tile_cont, g_set.sort_desc ? "desc" : "asc", g_set.fav_first, g_set.hide_ext, g_set.verbose); jl_log(t);
    snprintf(t, sizeof t, "themes=%d systems=%d favorites=%d recent=%d tiles=%d apps=%d fonts=%d", g_nth, g_nsys, g_nfav, g_nrec, g_nh, g_nap, g_hasf); jl_log(t);
    for (i = 0; i < g_nsys; i++) {
        char gd[PATHN] = "-"; char app[PATHN];
        sys_dir(i, gd, sizeof gd);
        jl_emu_resolve(i, app, sizeof app, g_emu);
        snprintf(t, sizeof t, "sys %.16s exts=%.32s dir=%.48s app=%.48s lib=%.48s -> %.48s", g_sys[i].id, g_sys[i].exts, gd, app[0] ? app : "(none)",
                 g_set.lib[i][0] ? g_set.lib[i] : (g_sys[i].lib_src[0] ? g_sys[i].lib_src : "stock"), g_sys[i].lib_dst); jl_log(t);
    }
}

void jl_init(const char *root, jx_fb *fb) {
    g_fb = fb; if (root) { strncpy(g_root, root, sizeof g_root - 1); g_root[sizeof g_root - 1] = 0; }
}
void jl_start(void) {
    int i;
    g_nsl_gen++;
    g_nh = 0; g_nap = 0;
    jl_cfg_load_all();
    load_launcher_cfg();
    find_zapps(); find_emulator();
    jl_set_progress(prog_cb);
    jl_dirs_ensure();
    scan_apps();
    for (i = 0; i < g_ncustomapp; i++) add_app(g_customapp[i].label, g_customapp[i].path, g_customapp[i].arg);
    build_home();
    g_hsel = 0; g_scr = S_HOME; g_started = 1; g_dirty = 1; g_toast[0] = 0; g_mn_n = 0; g_ckey[0] = 0;
    snprintf(g_logl, sizeof g_logl, "%s", g_emu[0] ? "emulator found" : "emulator NOT found");
}
int jl_started(void) { return g_started; }

/* Первый запуск свежей прошивки: один раз запускаем мастер кнопок (если раскладки ещё нет). */
int jl_first_run(jl_launch *out) {
    char km[PATHN], fl[PATHN];
    (void)out;
    snprintf(km, sizeof km, "%s/jellix/keymap.txt", g_root);
    snprintf(fl, sizeof fl, "%s/jellix/firstrun.done", g_root);
    { size_t n = 0; uint8_t *b = jl_slurp(fl, &n, 16); int cur = b && n >= 2 && b[0] == '1' && b[1] == '7'; if (b) free(b); if (cur) return 0; }
    (void)km;
    jl_write(fl, "17\n", 3);              /* флаг: если пропустить мастер, он больше не навязывается (запуск - из настроек) */
    jl_wz_start(); jl_log("first run: key wizard");
    return 0;
}

static int launch_rom(const char *rom, int sys, jl_launch *out) {
    char app[PATHN];
    if (!jl_fexists(rom)) { toast(S("Файл не найден", "FILE NOT FOUND"), 0); return 0; }
    if (sys < 0) sys = jl_sys_of_path(rom);
    jl_emu_resolve(sys, app, sizeof app, g_emu);
    if (!app[0]) { toast(S("Эмулятор не найден", "EMULATOR NOT FOUND"), 0); jl_log("launch: no emulator"); return 0; }
    strncpy(out->path, app, sizeof out->path - 1); out->path[sizeof out->path - 1] = 0;
    if (strstr(app, "/jellix/emulator.app")) {      /* собственный Jellix-эмулятор: --core <ядро.so> --rom "<ROM>" */
        char core[PATHN], t[PATHN];
        const char *cs = sys >= 0 && g_set.lib[sys][0] ? g_set.lib[sys] : (sys >= 0 ? g_sys[sys].lib_src : "");
        if (!cs[0] && sys >= 0) { snprintf(t, sizeof t, "jellix/cores/%s.so", g_sys[sys].id); cs = t; }
        if (cs[0] == '/') { if (strlen(cs) >= sizeof core) core[0] = 0; else strcpy(core, cs); } else if (!path_join2(core, sizeof core, g_root, cs)) core[0] = 0;
        if (!jl_fexists(core)) { toast(S("Ядро не найдено", "CORE NOT FOUND"), 0); jl_log2("launch: core missing", core); return 0; }
        snprintf(out->arg, sizeof out->arg, "--core %s --rom \"%s\"", core, rom);
    } else {
        if (!jl_lib_stage(sys)) { toast(S("Не удалось подложить библиотеку .so", "CANNOT STAGE .SO LIBRARY"), 0); return 0; }
        snprintf(out->arg, sizeof out->arg, "playing \"%s\"", rom);
    }
    out->is_rom = 1;
    jl_rec_push(rom);
    { char p[300]; snprintf(p, sizeof p, "%s/jellix/last.txt", g_root); { char t[PATHN + 2]; snprintf(t, sizeof t, "%s\n", rom); jl_write(p, t, strlen(t)); } }
    jl_log2("launch rom", rom); jl_log2("  emulator", app); jl_log2("  system", sys >= 0 ? g_sys[sys].id : "?");
    return 1;
}
static int open_file(const lit *e, jl_launch *out) {
    if (is_app(e->name)) { strncpy(out->path, e->path, sizeof out->path - 1); out->path[sizeof out->path - 1] = 0; out->arg[0] = 0; out->is_rom = 0; jl_log2("launch app", e->path); return 1; }
    { int sys = jl_sys_of_path(e->path); if (sys >= 0 && jl_ext_in(e->name, g_sys[sys].exts)) return launch_rom(e->path, sys, out); }
    if (jl_ext_in(e->name, "txt,cfg,log,ini,md,csv,xml,json,lua,c,h,cpp,py,bat,sh,inf,nfo,lst,m3u")) { open_text(e->path); return 0; }
    if (jl_ext_in(e->name, "jth,jxi")) { open_img(e->path); return 0; }
    open_hex(e->path); return 0;
}

/* ---------------- меню/диалоги ---------------- */
static void menu_game(const lit *e) {
    strncpy(g_rom, e->path, sizeof g_rom - 1); g_rom_sys = e->sys;
    g_mn_kind = MK_GAME; g_mn_n = 0; g_mn_sel = 0; g_mn_title[0] = 0;
    snprintf(g_mn_txt[g_mn_n++], 44, "%s", S("Запустить", "PLAY"));
    snprintf(g_mn_txt[g_mn_n++], 44, "%s", jl_fav_has(e->path) ? S("Убрать из избранного", "REMOVE FAVORITE") : S("В избранное", "ADD TO FAVORITES"));
    snprintf(g_mn_txt[g_mn_n++], 44, "%s", S("Сохранения (скриншоты)", "SAVES (SCREENSHOTS)"));
    snprintf(g_mn_txt[g_mn_n++], 44, "%s", S("Отмена", "CANCEL"));
}
static void toggle_fav(lit *e) {
    int now = jl_fav_toggle(e->path); e->fav = (uint8_t)now;
    jl_vlog2(now ? "favorite add" : "favorite remove", e->path);
    if (g_lmode == L_FAV && !now) {   /* пересобрать виртуальный список */
        int sel = g_lsel; open_virtual(L_FAV); g_lsel = sel < g_nli ? sel : (g_nli ? g_nli - 1 : 0);
    }
}
static void fix_scroll(void) {
    if (g_lsel < g_ltop) g_ltop = g_lsel;
    if (g_lsel >= g_ltop + 8) g_ltop = g_lsel - 7;
}

static int set_change(int id, int dir, jl_launch *out) {
    int i; (void)out;
    switch (id) {
    case R_BRIGHT: bv_change(0, dir); return 0;
    case R_VOL: bv_change(1, dir); return 0;
    case R_LANG: g_set.lang = !g_set.lang; break;
    case R_THEME: i = jl_theme_index(); i = (i + dir + g_nth) % g_nth; jl_theme_apply(g_th[i].name); break;
    case R_THUMB: g_set.thumb = !g_set.thumb; g_ckey[0] = 0; break;
    case R_TFAV: g_set.tile_fav = !g_set.tile_fav; break;
    case R_TREC: g_set.tile_rec = !g_set.tile_rec; break;
    case R_TCONT: g_set.tile_cont = !g_set.tile_cont; break;
    case R_SORT: g_set.sort_desc = !g_set.sort_desc; break;
    case R_FAVFIRST: g_set.fav_first = !g_set.fav_first; break;
    case R_HIDEEXT: g_set.hide_ext = !g_set.hide_ext; break;
    case R_VERB: g_set.verbose = !g_set.verbose; break;
    case R_EMU: emu_scan(); g_emu_sel = 0; g_scr = S_EMU; return 0;
    case R_BAK:
        toast(S("Создаю копию...", "BACKING UP..."), 1); jl_draw(); flush_now();
        { int okb = jl_bak_make(); toast(okb ? S("Копия создана", "BACKUP DONE") : S("Ошибка копирования", "BACKUP FAILED"), okb); }; return 0;
    case R_RESTORE: g_bak_sel = 0; g_scr = S_BAK; return 0;
    case R_WIZ: jl_wz_start(); return 0;
    case R_SAVER: g_set.saver_idx = (g_set.saver_idx + dir + 5) % 5; break;
    case R_STANDBY: g_set.standby_idx = (g_set.standby_idx + dir + 7) % 7; break;
    case R_STATS: g_set.show_stats = !g_set.show_stats; break;
    case R_CPU: g_set.cpu_idx = (g_set.cpu_idx + dir + 3) % 3; break;
    case R_EVIEW: g_set.emu_view = (g_set.emu_view + dir + 3) % 3; break;
    case R_KEYRAW: g_set.key_raw = !g_set.key_raw; toast(S("Перезапустите мастер кнопок", "RERUN THE KEY WIZARD"), 1); break;
    case R_DEV: g_scr = S_DEV; return 0;
    case R_ABOUT: g_scr = S_ABOUT; return 0;
    }
    jl_set_save();
    if (id == R_LANG || id == R_TFAV || id == R_TREC || id == R_TCONT) { int sel = g_set_sel; build_home(); scan_apps(); g_set_sel = sel; }
    if (id == R_SORT || id == R_FAVFIRST) { /* применится при открытии списка */ }
    return 0;
}

/* ---------------- управление ---------------- */
int jl_key(int k, jl_launch *out) {
    g_dirty = 1;
    if (g_wz_on) return 0;
    if (g_toast[0]) { g_toast[0] = 0; if (k != JK_OK) return 0; }
    if (g_mn_n) {   /* открытое меню/диалог */
        switch (k) {
        case JK_UP: g_mn_sel = (g_mn_sel + g_mn_n - 1) % g_mn_n; break;
        case JK_DOWN: g_mn_sel = (g_mn_sel + 1) % g_mn_n; break;
        case JK_BACK: g_mn_n = 0; break;
        case JK_OK: {
            int s = g_mn_sel, kind = g_mn_kind; g_mn_n = 0;
            if (kind == MK_GAME) {
                if (s == 0) return launch_rom(g_rom, g_rom_sys, out);
                if (s == 1) { lit *e = &LI(g_lsel); toggle_fav(e); }
                if (s == 2) open_slots(g_rom, g_rom_sys);
            } else if (kind == MK_RESTORE && s == 0) {
                toast(S("Загружаю копию...", "RESTORING..."), 1); jl_draw(); flush_now();
                if (jl_bak_restore(g_mn_ctx)) { int sc = g_scr; jl_start(); g_scr = sc; toast(S("Копия загружена", "BACKUP RESTORED"), 1); }
                else toast(S("Ошибка загрузки копии", "RESTORE FAILED"), 0);
            } else if (kind == MK_ADDAPP) {
                if (s == 0) open_apps();
                else { char hp[PATHN]; apps_help_file(hp, sizeof hp); open_text(hp); }
            } else if (kind == MK_HOME) {
                if (s == 0) { g_set_sel = 0; g_set_top = 0; g_scr = S_SET; }
                else if (s == 1) open_apps();
                else { build_home(); scan_apps(); g_scr = S_HOME; }
            }
            break; }
        }
        return 0;
    }
    if (g_bv_open) {
        switch (k) {
        case JK_LEFT: bv_change(g_bv_row, -1); break;
        case JK_RIGHT: bv_change(g_bv_row, 1); break;
        case JK_UP: if (g_bv_row == 0) g_bv_open = 0; else g_bv_row = 0; break;
        case JK_DOWN: if (g_bv_row == 1) g_bv_open = 0; else g_bv_row = 1; break;
        case JK_OK: case JK_BACK: g_bv_open = 0; break;
        }
        return 0;
    }
    if (g_scr == S_HOME) {
        int n = g_nh;
        switch (k) {
        case JK_LEFT: g_hsel = (g_hsel + n - 1) % n; break;
        case JK_RIGHT: g_hsel = (g_hsel + 1) % n; break;
        case JK_UP: if (g_hsel >= 5) g_hsel -= 5; break;
        case JK_DOWN: g_hsel = g_hsel + 5 < n ? g_hsel + 5 : g_hsel; break;
        case JK_PGUP: g_hsel = g_hsel >= 20 ? g_hsel - 20 : 0; break;
        case JK_PGDN: g_hsel = g_hsel + 20 < n ? g_hsel + 20 : n - 1; break;
        case JK_MENU: home_menu(); break;
        case JK_OK: {
            hent *h = &g_h[g_hsel];
            jl_vlog2("open tile", h->label);
            switch (h->kind) {
            case H_GAME: open_list_dir(L_GAME, h->a, h->b, h->label, h->sys); break;
            case H_FILES: open_list_dir(L_FILES, h->a, "", h->label, -1); break;
            case H_APPS: open_apps(); break;
            case H_FAV: open_virtual(L_FAV); break;
            case H_REC: open_virtual(L_REC); break;
            case H_SET: g_set_sel = 0; g_set_top = 0; g_scr = S_SET; break;
            case H_CONT: return launch_rom(h->a, -1, out);
            case H_APP: strncpy(out->path, h->a, sizeof out->path - 1); strncpy(out->arg, h->b, sizeof out->arg - 1); out->is_rom = 0; return 1;
            }
            break; }
        }
    } else if (g_scr == S_LIST) {
        int rows = 8, virt = (g_lmode == L_FAV || g_lmode == L_REC);
        switch (k) {
        case JK_UP: if (g_lsel > 0) g_lsel--; g_jump = 0; break;
        case JK_DOWN: if (g_lsel + 1 < g_nli) g_lsel++; g_jump = 0; break;
        case JK_LEFT: g_lsel = g_lsel >= rows ? g_lsel - rows : 0; g_jump = 0; break;
        case JK_RIGHT: g_lsel = g_lsel + rows < g_nli ? g_lsel + rows : (g_nli ? g_nli - 1 : 0); g_jump = 0; break;
        case JK_PGUP: if (g_lmode != L_APPS) jump_letter(-1); break;
        case JK_PGDN: if (g_lmode != L_APPS) jump_letter(1); break;
        case JK_FAV: if (g_nli && g_lmode != L_APPS && g_lmode != L_FILES && !LI(g_lsel).dir) toggle_fav(&LI(g_lsel)); break;
        case JK_MENU: if (g_nli && g_lmode != L_APPS && g_lmode != L_FILES && !LI(g_lsel).dir) menu_game(&LI(g_lsel)); break;
        case JK_BACK:
            if (g_lmode != L_APPS && !virt && !at_base()) { char *sl = strrchr(g_cwd, '/'); if (sl) *sl = 0; list_dir(); }
            else g_scr = S_HOME;
            break;
        case JK_OK:
            if (!g_nli) break;
            if (g_lmode == L_APPS) {
                aent *a = &g_ap[g_ord[g_lsel]];
                if (!strcmp(a->path, "@help")) { add_app_dialog(); break; }
                strncpy(out->path, a->path, sizeof out->path - 1); strncpy(out->arg, a->arg, sizeof out->arg - 1); out->is_rom = 0;
                jl_log2("launch app", a->path);
                return 1;
            } else if (LI(g_lsel).dir) {
                if (!strcmp(LI(g_lsel).name, "..")) { char *sl = strrchr(g_cwd, '/'); if (sl) *sl = 0; }
                else strcpy(g_cwd, LI(g_lsel).path);
                list_dir();
            } else if (g_lmode == L_FILES) return open_file(&LI(g_lsel), out);
            else return launch_rom(LI(g_lsel).path, LI(g_lsel).sys, out);
            break;
        }
        fix_scroll();
    } else if (g_scr == S_SET) {
        switch (k) {
        case JK_UP: g_set_sel = (g_set_sel + R_COUNT - 1) % R_COUNT; break;
        case JK_DOWN: g_set_sel = (g_set_sel + 1) % R_COUNT; break;
        case JK_LEFT: if (set_change(g_set_sel, -1, out)) return 1; break;
        case JK_RIGHT: case JK_OK: if (set_change(g_set_sel, 1, out)) return 1; break;
        case JK_BACK: g_scr = S_HOME; build_home(); break;
        }
        if (g_set_sel < g_set_top) g_set_top = g_set_sel;
        if (g_set_sel >= g_set_top + 8) g_set_top = g_set_sel - 7;
    } else if (g_scr == S_EMU) {
        switch (k) {
        case JK_UP: g_emu_sel = (g_emu_sel + g_nsys - 1) % g_nsys; break;
        case JK_DOWN: g_emu_sel = (g_emu_sel + 1) % g_nsys; break;
        case JK_OK: case JK_RIGHT: emu_change(g_emu_sel, 0, 1); break;
        case JK_LEFT: emu_change(g_emu_sel, 0, -1); break;
        case JK_PGDN: emu_change(g_emu_sel, 1, 1); break;
        case JK_PGUP: emu_change(g_emu_sel, 1, -1); break;
        case JK_BACK: g_scr = S_SET; break;
        }
    } else if (g_scr == S_BAK) {
        switch (k) {
        case JK_UP: g_bak_sel = (g_bak_sel + NBAK - 1) % NBAK; break;
        case JK_DOWN: g_bak_sel = (g_bak_sel + 1) % NBAK; break;
        case JK_BACK: g_scr = S_SET; break;
        case JK_OK: {
            char inf[40];
            if (!jl_bak_info(g_bak_sel, inf, sizeof inf)) { toast(S("Копия пуста", "BACKUP IS EMPTY"), 0); break; }
            g_mn_kind = MK_RESTORE; g_mn_ctx = g_bak_sel; g_mn_n = 2; g_mn_sel = 1;
            snprintf(g_mn_title, sizeof g_mn_title, "%s %d? %s", S("Загрузить копию", "RESTORE BACKUP"), g_bak_sel + 1, S("Данные заменятся", "DATA WILL BE REPLACED"));
            snprintf(g_mn_txt[0], 44, "%s", S("Да, загрузить", "YES, RESTORE")); snprintf(g_mn_txt[1], 44, "%s", S("Нет", "NO"));
            break; }
        }
    } else if (g_scr == S_SLOTS) {
        switch (k) {
        case JK_LEFT: g_slot_sel = g_slot_sel % 4 ? g_slot_sel - 1 : g_slot_sel; break;
        case JK_RIGHT: g_slot_sel = g_slot_sel % 4 < 3 ? g_slot_sel + 1 : g_slot_sel; break;
        case JK_UP: if (g_slot_sel >= 4) g_slot_sel -= 4; break;
        case JK_DOWN: if (g_slot_sel < 4) g_slot_sel += 4; break;
        case JK_BACK: g_scr = S_LIST; break;
        case JK_OK: return launch_rom(g_rom, g_rom_sys, out);
        }
    } else if (g_scr == S_TEXT) {
        switch (k) {
        case JK_UP: if (g_ttop > 0) g_ttop--; break;
        case JK_DOWN: if (g_ttop + 1 < g_nl) g_ttop++; break;
        case JK_LEFT: case JK_PGUP: g_ttop = g_ttop >= 16 ? g_ttop - 16 : 0; break;
        case JK_RIGHT: case JK_PGDN: g_ttop = g_ttop + 16 < g_nl ? g_ttop + 16 : (g_nl ? g_nl - 1 : 0); break;
        case JK_BACK: tx_free(); g_scr = S_LIST; break;
        }
    } else if (g_scr == S_HEX) {
        switch (k) {
        case JK_UP: if (g_hxoff >= 16) g_hxoff -= 16; break;
        case JK_DOWN: if (g_hxoff + 16 < g_hxsize) g_hxoff += 16; break;
        case JK_LEFT: case JK_PGUP: g_hxoff = g_hxoff >= 256 ? g_hxoff - 256 : 0; break;
        case JK_RIGHT: case JK_PGDN: if (g_hxoff + 256 < g_hxsize) g_hxoff += 256; break;
        case JK_BACK: g_scr = S_LIST; break;
        }
    } else if (g_scr == S_IMG) {
        if (k == JK_BACK || k == JK_OK) { if (g_imgpx) { free(g_imgpx); g_imgpx = NULL; } g_scr = S_LIST; }
    } else if (g_scr == S_DEV) {
        if (k == JK_BACK) g_scr = S_SET;
    } else {   /* о системе */
        if (k == JK_BACK) g_scr = S_SET;
        else if (k == JK_OK) { int sc = g_scr; jl_start(); g_scr = sc; }
    }
    return 0;
}
