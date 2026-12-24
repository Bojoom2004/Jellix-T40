/* jlxl_cfg.c — настройки на SD (settings.cfg), темы, системы/эмуляторы (emulators.cfg), избранное, недавние. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "jlxl_core.h"
#include "../core/jx_gfx.h"

#ifdef JLXL_HOST
#define IS_DIR(e) ((e)->d_type == DT_DIR)
#else
#define IS_DIR(e) (((e)->d_attrs & 0x0010) != 0)
#endif

char g_root[160] = "/mnt/card";
jl_settings g_set;
jl_sys g_sys[NSYS]; int g_nsys;
jl_theme g_th[NTHEME]; int g_nth; jl_theme g_c;
char g_fav[MAXFAV][PATHN]; int g_nfav;
char g_rec[MAXREC][PATHN]; int g_nrec;

#define RGB(r, g, b) JX_RGB(r, g, b)
static const jl_theme BUILTIN[] = {
    { "Jellix",   RGB(6,12,14),   RGB(38,47,51),   RGB(61,68,73),    RGB(68,116,109), RGB(100,212,176), RGB(32,33,38),   RGB(64,73,78),    RGB(12,16,18),  RGB(230,236,236), RGB(120,130,134), RGB(92,225,184) },
    { "Midnight", RGB(8,10,20),   RGB(30,36,56),   RGB(60,70,100),   RGB(40,70,130),  RGB(110,160,255), RGB(26,30,46),   RGB(56,64,96),    RGB(10,12,24),  RGB(230,236,250), RGB(120,130,160), RGB(120,170,255) },
    { "Amber",    RGB(14,10,4),   RGB(44,34,20),   RGB(80,64,36),    RGB(120,80,20),  RGB(255,190,70),  RGB(36,28,16),   RGB(74,58,34),    RGB(18,13,6),   RGB(250,240,220), RGB(150,130,100), RGB(255,190,70) },
    { "Rose",     RGB(16,6,12),   RGB(48,28,40),   RGB(86,52,72),    RGB(140,50,100), RGB(255,130,190), RGB(38,22,32),   RGB(76,48,64),    RGB(20,8,14),   RGB(250,232,242), RGB(150,120,138), RGB(255,130,190) },
    { "Light",    RGB(226,232,234), RGB(246,248,248), RGB(190,198,202), RGB(110,200,170), RGB(40,140,110), RGB(236,240,241), RGB(180,190,194), RGB(206,214,217), RGB(20,28,30), RGB(90,100,104), RGB(10,120,90) },
};

/* ---------- темы ---------- */
static int hex2(const char *s) {
    int v = 0, i;
    for (i = 0; i < 2; i++) { int c = s[i]; v <<= 4; if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1; }
    return v;
}
static int parse_rgb(const char *s, uint16_t *out) {   /* RRGGBB или #RRGGBB */
    int r, g, b;
    if (*s == '#') s++;
    if (strlen(s) < 6) return 0;
    r = hex2(s); g = hex2(s + 2); b = hex2(s + 4);
    if (r < 0 || g < 0 || b < 0) return 0;
    *out = JX_RGB(r, g, b); return 1;
}
static void theme_from_text(jl_theme *t, char *buf) {
    char *ln, *cur = buf;
    while ((ln = jl_nextline(&cur))) {
        char *eq = strchr(ln, '=');
        uint16_t v;
        if (!eq || ln[0] == '#') continue;
        *eq++ = 0;
        if (!parse_rgb(eq, &v)) continue;
        if (!strcmp(ln, "bg")) t->bg = v; else if (!strcmp(ln, "row")) t->row = v; else if (!strcmp(ln, "row_edge")) t->row_edge = v;
        else if (!strcmp(ln, "sel")) t->sel = v; else if (!strcmp(ln, "sel_edge")) t->sel_edge = v; else if (!strcmp(ln, "panel")) t->panel = v;
        else if (!strcmp(ln, "panel_edge")) t->panel_e = v; else if (!strcmp(ln, "bar")) t->bar = v; else if (!strcmp(ln, "text")) t->text = v;
        else if (!strcmp(ln, "dim")) t->dim = v; else if (!strcmp(ln, "accent")) t->accent = v;
    }
}
static void load_themes(void) {
    char p[PATHN]; DIR *d; struct dirent *e; size_t i;
    g_nth = 0;
    for (i = 0; i < sizeof BUILTIN / sizeof BUILTIN[0]; i++) g_th[g_nth++] = BUILTIN[i];
    jl_cat(p, sizeof p, g_root, "/jellix/themes", "");
    d = opendir(p);
    if (!d) return;
    while ((e = readdir(d)) && g_nth < NTHEME) {
        size_t n = strlen(e->d_name);
        if (IS_DIR(e) || n < 5 || n > 27 || jl_icmp(e->d_name + n - 4, ".cfg")) continue;
        {
            char f[PATHN + 40]; size_t sz, lp = strlen(p), ln = strlen(e->d_name); uint8_t *b; jl_theme t = BUILTIN[0];
            if (lp + 1u + ln >= sizeof f) continue;
            memcpy(f, p, lp); f[lp] = '/'; memcpy(f + lp + 1u, e->d_name, ln + 1u);
            b = jl_slurp(f, &sz, 4096);
            if (!b) continue;
            theme_from_text(&t, (char *)b); free(b);
            jl_noext(e->d_name, t.name, sizeof t.name);
            g_th[g_nth++] = t;
        }
    }
    closedir(d);
}
void jl_theme_apply(const char *name) {
    int i, k = 0; char want[24];
    strncpy(want, name, sizeof want - 1); want[sizeof want - 1] = 0;      /* name может указывать на g_set.theme */
    for (i = 0; i < g_nth; i++) if (!jl_icmp(g_th[i].name, want)) { k = i; break; }
    g_c = g_th[k]; strncpy(g_set.theme, g_th[k].name, sizeof g_set.theme - 1); g_set.theme[sizeof g_set.theme - 1] = 0;
}
int jl_theme_index(void) { int i; for (i = 0; i < g_nth; i++) if (!jl_icmp(g_th[i].name, g_set.theme)) return i; return 0; }

/* ---------- настройки ---------- */
static void set_defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.lang = 0; strcpy(g_set.theme, "Jellix"); g_set.bright = -1; g_set.vol = -1;
    g_set.thumb = 1; g_set.tile_fav = 1; g_set.tile_rec = 1; g_set.tile_cont = 1;
    g_set.show_stats = 1; g_set.cpu_idx = 1; g_set.key_raw = 1; g_set.emu_view = 0;
    g_set.sort_desc = 0; g_set.fav_first = 0; g_set.hide_ext = 1; g_set.verbose = 1;
}
static int onoff(const char *v) { return !strcmp(v, "1") || !strcmp(v, "on") || !strcmp(v, "yes"); }
static void settings_path(char *p, size_t cap) { jl_cat(p, cap, g_root, "/jellix/settings.cfg", ""); }

static void settings_parse(char *buf) {
    char *ln, *cur = buf;
    while ((ln = jl_nextline(&cur))) {
        char *eq = strchr(ln, '='); const char *v;
        if (!eq || ln[0] == '#') continue;
        *eq = 0; v = eq + 1;
        if (!strcmp(ln, "lang")) g_set.lang = strcmp(v, "en") == 0;
        else if (!strcmp(ln, "theme")) { strncpy(g_set.theme, v, sizeof g_set.theme - 1); g_set.theme[sizeof g_set.theme - 1] = 0; }
        else if (!strcmp(ln, "brightness")) { g_set.bright = atoi(v); if (g_set.bright < 1) g_set.bright = 1; if (g_set.bright > 5) g_set.bright = 5; }
        else if (!strcmp(ln, "volume")) { g_set.vol = atoi(v); if (g_set.vol < 0) g_set.vol = 0; if (g_set.vol > 10) g_set.vol = 10; }
        else if (!strcmp(ln, "thumb")) g_set.thumb = onoff(v);
        else if (!strcmp(ln, "tile_fav")) g_set.tile_fav = onoff(v);
        else if (!strcmp(ln, "tile_recent")) g_set.tile_rec = onoff(v);
        else if (!strcmp(ln, "tile_continue")) g_set.tile_cont = onoff(v);
        else if (!strcmp(ln, "sort")) g_set.sort_desc = strcmp(v, "desc") == 0;
        else if (!strcmp(ln, "fav_first")) g_set.fav_first = onoff(v);
        else if (!strcmp(ln, "hide_ext")) g_set.hide_ext = onoff(v);
        else if (!strcmp(ln, "verbose_log")) g_set.verbose = onoff(v);
        else if (!strcmp(ln, "screen_dim")) { g_set.saver_idx = atoi(v); if (g_set.saver_idx < 0) g_set.saver_idx = 0; if (g_set.saver_idx > 4) g_set.saver_idx = 4; }
        else if (!strcmp(ln, "show_stats")) g_set.show_stats = onoff(v);
        else if (!strcmp(ln, "cpu")) { g_set.cpu_idx = atoi(v); if (g_set.cpu_idx < 0) g_set.cpu_idx = 0; if (g_set.cpu_idx > 2) g_set.cpu_idx = 2; }
        else if (!strcmp(ln, "key_raw")) g_set.key_raw = onoff(v);
        else if (!strcmp(ln, "game_view")) { g_set.emu_view = atoi(v); if (g_set.emu_view < 0 || g_set.emu_view > 2) g_set.emu_view = 0; }
        else if (!strcmp(ln, "auto_standby")) { g_set.standby_idx = atoi(v); if (g_set.standby_idx < 0) g_set.standby_idx = 0; if (g_set.standby_idx > 6) g_set.standby_idx = 6; }
        else if (!strncmp(ln, "emu_", 4) || !strncmp(ln, "lib_", 4)) {
            int i = jl_sys_find(ln + 4);
            if (i >= 0) { char *dst = ln[0] == 'e' ? g_set.emu[i] : g_set.lib[i]; strncpy(dst, v, PATHN - 1); dst[PATHN - 1] = 0; }
        }
    }
}
void jl_set_save(void) {
    char p[PATHN], t[PATHN + 40]; FILE *f; int i;
    settings_path(p, sizeof p);
    f = fopen(p, "wb"); if (!f) return;
#define W(s) fwrite(s, 1, strlen(s), f)
    W("# Настройки лаунчера Jellix (можно править вручную)\n");
    snprintf(t, sizeof t, "lang=%s\n", g_set.lang ? "en" : "ru"); W(t);
    snprintf(t, sizeof t, "theme=%s\n", g_set.theme); W(t);
    if (g_set.bright >= 0) { snprintf(t, sizeof t, "brightness=%d\n", g_set.bright); W(t); }
    if (g_set.vol >= 0) { snprintf(t, sizeof t, "volume=%d\n", g_set.vol); W(t); }
    snprintf(t, sizeof t, "thumb=%d\ntile_fav=%d\ntile_recent=%d\ntile_continue=%d\n", g_set.thumb, g_set.tile_fav, g_set.tile_rec, g_set.tile_cont); W(t);
    snprintf(t, sizeof t, "sort=%s\nfav_first=%d\nhide_ext=%d\nverbose_log=%d\nscreen_dim=%d\nauto_standby=%d\nshow_stats=%d\ncpu=%d\nkey_raw=%d\ngame_view=%d\n", g_set.sort_desc ? "desc" : "asc", g_set.fav_first, g_set.hide_ext, g_set.verbose, g_set.saver_idx, g_set.standby_idx, g_set.show_stats, g_set.cpu_idx, g_set.key_raw, g_set.emu_view); W(t);
    for (i = 0; i < g_nsys; i++) {
        if (g_set.emu[i][0]) { snprintf(t, sizeof t, "emu_%.15s=%.239s\n", g_sys[i].id, g_set.emu[i]); W(t); }
        if (g_set.lib[i][0]) { snprintf(t, sizeof t, "lib_%.15s=%.239s\n", g_sys[i].id, g_set.lib[i]); W(t); }
    }
#undef W
    fclose(f);
}

/* ---------- системы / эмуляторы ---------- */
typedef struct { const char *id, *name, *exts, *dirs, *lib, *icon; } sdef;
static const sdef DEF[] = {
    { "gba", "GBA", "gba",         "gba",             "libg1.so",  "platform_icons/icon_gba_36" },
    { "gb",  "Game Boy",         "gb,gbc,gb1",  "gb,gbc,gb1",      "libgb1.so", "platform_icons/icon_gbc_36" },
    { "nes", "NES",      "nes",         "nes",             "libf1.so",  "platform_icons/icon_nes_36" },
    { "sfc", "SNES",             "sfc,smc",     "sfc,snes",        "libsfc.so", "platform_icons/icon_snes_36" },
    { "md",  "Mega Drive",       "md,smd,gen",  "md,genesis",      "libm1.so",  "platform_icons/icon_genesis_36" },
    { "cp1", "CPS1",    "cp1",         "cp1",             "libsg1.so", "platform_icons/icon_mame_36" },
    { "ps",  "PlayStation",      "ps",          "ps,ps1",          "libp1.so",  "platform_icons/icon_ps1_36" },
    { "chip8", "CHIP-8",         "ch8,c8",      "chip8",           "chip8.so",  "emulator_icons/emu_arcade_36" },
};
static void default_sys(void) {
    size_t i; g_nsys = 0;
    for (i = 0; i < sizeof DEF / sizeof DEF[0] && g_nsys < NSYS; i++) {
        jl_sys *s = &g_sys[g_nsys++]; memset(s, 0, sizeof *s);
        strncpy(s->id, DEF[i].id, sizeof s->id - 1); s->id[sizeof s->id - 1] = 0;
        strncpy(s->name, DEF[i].name, sizeof s->name - 1); s->name[sizeof s->name - 1] = 0;
        strncpy(s->exts, DEF[i].exts, sizeof s->exts - 1); s->exts[sizeof s->exts - 1] = 0;
        strncpy(s->dirs, DEF[i].dirs, sizeof s->dirs - 1); s->dirs[sizeof s->dirs - 1] = 0;
        strcpy(s->app, "stock");
        /* штатный эмулятор читает с карты только /mnt/card/libp1.so (PS1); остальные ядра — из /mnt/sdisk (флеш) */
        if (!strcmp(DEF[i].id, "chip8") || !strcmp(DEF[i].id, "nes") || !strcmp(DEF[i].id, "gb")) { strcpy(s->app, "jellix/emulator.app"); snprintf(s->lib_src, sizeof s->lib_src, "jellix/cores/%s.so", DEF[i].id); s->lib_dst[0] = 0; }
        else if (!strcmp(DEF[i].lib, "libp1.so")) snprintf(s->lib_dst, sizeof s->lib_dst, "/mnt/card/%s", DEF[i].lib);
        else { char b[24]; jl_noext(DEF[i].lib, b, sizeof b); snprintf(s->lib_dst, sizeof s->lib_dst, "/mnt/card/%s+.so", b); }
        strncpy(s->icon, DEF[i].icon, sizeof s->icon - 1); s->icon[sizeof s->icon - 1] = 0;
    }
}
static void write_default_emucfg(const char *p) {
    FILE *f = fopen(p, "wb"); size_t i; char t[500];
    if (!f) return;
#define W(s) fwrite(s, 1, strlen(s), f)
    W("# jellix-emucfg-v16\n");
    W("# Системы и эмуляторы Jellix. Строка: id|Название|расширения|папки в game/|эмулятор|библиотека .so по умолчанию|куда её класть\n");
    W("# эмулятор: stock = штатный emulator.app, либо путь к своему .app (относительный путь считается от корня карты)\n");
    W("# Чтобы добавить свою систему/ядро: новая строка, положите .so в jellix/emu/<id>/ и выберите её в Настройки / Эмуляторы\n");
    W("# Папка с играми: game/<папка>/  (подпапки тоже просматриваются)\n");
    for (i = 0; i < sizeof DEF / sizeof DEF[0]; i++) {
        char b[24]; jl_noext(DEF[i].lib, b, sizeof b);
        if (!strcmp(DEF[i].id, "chip8") || !strcmp(DEF[i].id, "nes") || !strcmp(DEF[i].id, "gb")) { snprintf(t, sizeof t, "%s|%s|%s|%s|jellix/emulator.app|jellix/cores/%s.so|\n", DEF[i].id, DEF[i].name, DEF[i].exts, DEF[i].dirs, DEF[i].id); W(t); continue; }
        snprintf(t, sizeof t, "%s|%s|%s|%s|stock||/mnt/card/%s%s.so\n", DEF[i].id, DEF[i].name, DEF[i].exts, DEF[i].dirs, b, strcmp(DEF[i].lib, "libp1.so") ? "+" : ""); W(t);
    }
#undef W
    fclose(f);
}
static void load_sys(void) {
    char p[PATHN], *cur, *ln; uint8_t *b; size_t sz;
    jl_cat(p, sizeof p, g_root, "/jellix/emulators.cfg", "");
    if (!jl_fexists(p)) write_default_emucfg(p);
    else {   /* старый список (штатный эмулятор для GB/GBC) заменить на новый, старый сохранить рядом */
        size_t osz; uint8_t *ob = jl_slurp(p, &osz, 32768);
        if (ob) {
            if (!strstr((const char *)ob, "jellix-emucfg-v16")) {
                char bp[PATHN]; jl_cat(bp, sizeof bp, p, ".old", ""); jl_write(bp, ob, osz); write_default_emucfg(p);
                jl_log("emulators.cfg: old format replaced (saved as .old)");
            }
            free(ob);
        }
    }
    b = jl_slurp(p, &sz, 32768);
    g_nsys = 0;
    if (b) {
        cur = (char *)b;
        while ((ln = jl_nextline(&cur)) && g_nsys < NSYS) {
            char *f[8]; int n; jl_sys *s;
            if (!ln[0] || ln[0] == '#') continue;
            n = jl_split(ln, f, 8);
            if (n < 4 || !f[0][0]) continue;
            s = &g_sys[g_nsys++]; memset(s, 0, sizeof *s);
            strncpy(s->id, f[0], sizeof s->id - 1); s->id[sizeof s->id - 1] = 0;
            strncpy(s->name, f[1], sizeof s->name - 1); s->name[sizeof s->name - 1] = 0;
            strncpy(s->exts, f[2], sizeof s->exts - 1); s->exts[sizeof s->exts - 1] = 0;
            strncpy(s->dirs, f[3], sizeof s->dirs - 1); s->dirs[sizeof s->dirs - 1] = 0;
            strncpy(s->app, n > 4 && f[4][0] ? f[4] : "stock", sizeof s->app - 1); s->app[sizeof s->app - 1] = 0;
            if (n > 5) { strncpy(s->lib_src, f[5], sizeof s->lib_src - 1); s->lib_src[sizeof s->lib_src - 1] = 0; }
            if (n > 6) { strncpy(s->lib_dst, f[6], sizeof s->lib_dst - 1); s->lib_dst[sizeof s->lib_dst - 1] = 0; }
            {   /* значок: по известному id или общий */
                size_t i; strcpy(s->icon, "emulator_icons/emu_arcade_36");
                for (i = 0; i < sizeof DEF / sizeof DEF[0]; i++) { if (!strcmp(DEF[i].id, s->id)) { strncpy(s->icon, DEF[i].icon, sizeof s->icon - 1); break; } }
                s->icon[sizeof s->icon - 1] = 0;
            }
        }
        free(b);
    }
    if (!g_nsys) default_sys();
}
int jl_sys_find(const char *id) { int i; for (i = 0; i < g_nsys; i++) if (!strcmp(g_sys[i].id, id)) return i; return -1; }

static int in_list(const char *list, const char *w) {   /* "a,b,c" содержит w (без регистра) */
    const char *p = list; size_t n = strlen(w);
    while (*p) {
        size_t m = 0; while (p[m] && p[m] != ',') m++;
        if (m == n && jl_has_prefix_i(p, w)) return 1;
        p += m; if (*p == ',') p++;
    }
    return 0;
}
int jl_sys_of_path(const char *path) {
    const char *g = strstr(path, "/game/"); int i;
    if (g) {   /* папка game/<dir>/ */
        char dir[40]; size_t n = 0; g += 6;
        while (g[n] && g[n] != '/' && n + 1 < sizeof dir) { dir[n] = g[n]; n++; }
        dir[n] = 0;
        for (i = 0; i < g_nsys; i++) if (in_list(g_sys[i].dirs, dir)) return i;
    }
    for (i = 0; i < g_nsys; i++) if (jl_ext_in(path, g_sys[i].exts)) return i;
    return -1;
}

static void abs_path(const char *in, char *out, size_t cap) {
    if (in[0] == '/') jl_cat(out, cap, in, "", ""); else jl_cat(out, cap, g_root, "/", in);
}
void jl_emu_resolve(int sys, char *app, size_t cap, const char *stock) {
    char t[PATHN];
    app[0] = 0;
    if (sys >= 0 && g_set.emu[sys][0]) { abs_path(g_set.emu[sys], t, sizeof t); if (jl_fexists(t)) { jl_cat(app, cap, t, "", ""); return; } }
    if (sys >= 0 && g_sys[sys].app[0] && strcmp(g_sys[sys].app, "stock")) { abs_path(g_sys[sys].app, t, sizeof t); if (jl_fexists(t)) { jl_cat(app, cap, t, "", ""); return; } }
    jl_cat(app, cap, stock, "", "");
}
int jl_lib_stage(int sys) {
    char src[PATHN], dst[PATHN + 8], orig[PATHN + 8], mark[PATHN + 12]; long a, b; int plus;
    if (sys < 0) return 1;
    if (!g_sys[sys].lib_dst[0]) { if (g_set.lib[sys][0] || g_sys[sys].lib_src[0]) jl_log2("lib: no lib_dst for", g_sys[sys].id); return 1; }
    jl_cat(dst, sizeof dst, g_sys[sys].lib_dst, "", ""); jl_cat(orig, sizeof orig, dst, ".orig", "");
    jl_cat(mark, sizeof mark, dst, ".jlx", "");
    plus = strstr(dst, "+.so") != NULL;        /* libXX+.so — приоритетный путь штатного эмулятора: штатная libXX.so не трогается */
    if (g_set.lib[sys][0]) abs_path(g_set.lib[sys], src, sizeof src);
    else if (g_sys[sys].lib_src[0]) abs_path(g_sys[sys].lib_src, src, sizeof src);
    else {   /* «штатная»: убрать то, что подкладывали мы */
        if (plus) { if (jl_fexists(mark)) { jl_log2("lib unstage", dst); jl_rm(dst); jl_rm(mark); } return 1; }
        if (jl_fexists(orig)) {
            jl_log2("lib restore", dst);
            if (jl_copy(orig, dst)) { jl_rm(orig); return 1; }
            return 0;
        }
        return 1;
    }
    a = jl_fsize(src); b = jl_fsize(dst);
    if (a <= 0) { jl_log2("lib source missing", src); return 0; }
    if (plus) {
        if (a == b && jl_fexists(mark)) { jl_vlog2("lib already staged", dst); return 1; }
        jl_log2("lib stage", src);
        if (!jl_copy(src, dst)) return 0;
        jl_write(mark, "1\n", 2); return 1;
    }
    if (a == b) { jl_vlog2("lib already staged", dst); return 1; }
    if (b > 0 && !jl_fexists(orig)) { jl_log2("lib backup orig", dst); if (!jl_copy(dst, orig)) return 0; }
    jl_log2("lib stage", src);
    return jl_copy(src, dst);
}
void jl_path_state(int sys, const char *rom, int slot, char *out, size_t cap) {
    char base[80], n[8];
    jl_noext(jl_base(rom), base, sizeof base);
    n[0] = (char)('0' + slot); n[1] = 0;
    { int rc = snprintf(out, cap, "%s/jellix/states/%s/%s_%s.jth", g_root, sys >= 0 ? g_sys[sys].id : "other", base, n); if (rc < 0 || (size_t)rc >= cap) out[0] = 0; }
}
void jl_path_cover(int sys, const char *rom, const char *ext, char *out, size_t cap) {
    char base[80];
    jl_noext(jl_base(rom), base, sizeof base);
    { int rc = snprintf(out, cap, "%s/jellix/covers/%s/%s.%s", g_root, sys >= 0 ? g_sys[sys].id : "other", base, ext); if (rc < 0 || (size_t)rc >= cap) out[0] = 0; }
}
void jl_dirs_ensure(void) {
    char p[PATHN * 2]; int i; static const char *const top[] = { "saves", "states", "covers", "emu", "backup", "themes", "apps" };
    size_t k;
    for (k = 0; k < sizeof top / sizeof top[0]; k++) { snprintf(p, sizeof p, "%.159s/jellix/%.8s", g_root, top[k]); if (!jl_is_dir(p)) jl_mkdirs(p); }
    for (i = 0; i < NSYS && i < g_nsys; i++) {
        const char *sub[] = { "saves", "states", "covers", "emu" }; size_t j;
        for (j = 0; j < 4; j++) { snprintf(p, sizeof p, "%.159s/jellix/%.8s/%.11s", g_root, sub[j], g_sys[i].id); if (!jl_is_dir(p)) jl_mkdirs(p); }
    }
    snprintf(p, sizeof p, "%.159s/game", g_root); if (!jl_is_dir(p)) jl_mkdirs(p);
    for (i = 0; i < g_nsys; i++) {   /* первая папка из dirs: game/<dir>/ */
        char d[16]; size_t n = 0;
        while (g_sys[i].dirs[n] && g_sys[i].dirs[n] != ',' && n + 1 < sizeof d) { d[n] = g_sys[i].dirs[n]; n++; }
        d[n] = 0;
        if (!n) continue;
        snprintf(p, sizeof p, "%.159s/game/%.15s", g_root, d); if (!jl_is_dir(p)) jl_mkdirs(p);
    }
}

/* ---------- избранное и недавние ---------- */
static void list_load(const char *name, char (*arr)[PATHN], int *n, int max) {
    char p[PATHN], *cur, *ln; uint8_t *b;
    *n = 0; jl_cat(p, sizeof p, g_root, "/jellix/", name);
    b = jl_slurp(p, NULL, 65536); if (!b) return;
    cur = (char *)b;
    while ((ln = jl_nextline(&cur)) && *n < max) if (ln[0] == '/') { strncpy(arr[*n], ln, PATHN - 1); arr[*n][PATHN - 1] = 0; (*n)++; }
    free(b);
}
static void list_save(const char *name, char (*arr)[PATHN], int n) {
    char p[PATHN]; FILE *f; int i;
    jl_cat(p, sizeof p, g_root, "/jellix/", name);
    f = fopen(p, "wb"); if (!f) return;
    for (i = 0; i < n; i++) { fwrite(arr[i], 1, strlen(arr[i]), f); fwrite("\n", 1, 1, f); }
    fclose(f);
}
void jl_fav_save(void) { list_save("favorites.txt", g_fav, g_nfav); }
void jl_rec_save(void) { list_save("recent.txt", g_rec, g_nrec); }
int jl_fav_has(const char *path) { int i; for (i = 0; i < g_nfav; i++) if (!strcmp(g_fav[i], path)) return 1; return 0; }
int jl_fav_toggle(const char *path) {
    int i;
    for (i = 0; i < g_nfav; i++) if (!strcmp(g_fav[i], path)) {
        for (; i + 1 < g_nfav; i++) memcpy(g_fav[i], g_fav[i + 1], PATHN);
        g_nfav--; jl_fav_save(); return 0;
    }
    if (g_nfav >= MAXFAV) return 0;
    strncpy(g_fav[g_nfav], path, PATHN - 1); g_fav[g_nfav][PATHN - 1] = 0; g_nfav++;
    jl_fav_save(); return 1;
}
void jl_rec_push(const char *path) {
    int i, at = -1;
    for (i = 0; i < g_nrec; i++) if (!strcmp(g_rec[i], path)) { at = i; break; }
    if (at < 0) { if (g_nrec < MAXREC) g_nrec++; at = g_nrec - 1; }
    for (i = at; i > 0; i--) memcpy(g_rec[i], g_rec[i - 1], PATHN);
    strncpy(g_rec[0], path, PATHN - 1); g_rec[0][PATHN - 1] = 0;
    jl_rec_save();
}

/* ---------- всё сразу ---------- */
void jl_cfg_load_all(void) {
    char p[PATHN]; uint8_t *b;
    set_defaults();
    load_sys();                        /* сначала системы: настройки ссылаются на их id */
    settings_path(p, sizeof p);
    b = jl_slurp(p, NULL, 16384);
    if (b) { settings_parse((char *)b); free(b); }
    load_themes();
    jl_theme_apply(g_set.theme);
    list_load("favorites.txt", g_fav, &g_nfav, MAXFAV);
    list_load("recent.txt", g_rec, &g_nrec, MAXREC);
}
