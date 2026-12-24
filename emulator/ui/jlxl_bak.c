/* jlxl_bak.c — резервные копии настроек и сохранений: jellix/backup/b1..b3 (по кругу). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jlxl_core.h"

static const char *const FILES[] = { "settings.cfg", "emulators.cfg", "favorites.txt", "recent.txt", "last.txt", "keymap.txt", "launcher.cfg" };
static const char *const TREES[] = { "saves", "states" };
#define NF (int)(sizeof FILES / sizeof FILES[0])
#define NT (int)(sizeof TREES / sizeof TREES[0])

static void bdir(int slot, char *out, size_t cap) { snprintf(out, cap, "%s/jellix/backup/b%d", g_root, slot + 1); }

static int next_slot(void) {
    char p[PATHN]; uint8_t *b; int n = 0;
    snprintf(p, sizeof p, "%s/jellix/backup/idx.txt", g_root);
    b = jl_slurp(p, NULL, 16);
    if (b) { n = b[0] - '0'; free(b); }
    if (n < 0 || n >= NBAK) n = 0;
    return n;
}
static void save_next(int n) { char p[PATHN], c[2]; snprintf(p, sizeof p, "%s/jellix/backup/idx.txt", g_root); c[0] = (char)('0' + n); c[1] = 0; jl_write(p, c, 1); }

static int copy_set(const char *from, const char *to, int *count) {
    int i, ok = 1; char a[PATHN + 40], b[PATHN + 40];
    jl_mkdirs(to);
    for (i = 0; i < NF; i++) {
        snprintf(a, sizeof a, "%s/jellix/%s", from, FILES[i]); snprintf(b, sizeof b, "%s/%s", to, FILES[i]);
        if (jl_fexists(a)) { if (jl_copy(a, b)) (*count)++; else ok = 0; }
    }
    for (i = 0; i < NT; i++) {
        snprintf(a, sizeof a, "%s/jellix/%s", from, TREES[i]); snprintf(b, sizeof b, "%s/%s", to, TREES[i]);
        if (jl_is_dir(a) && !jl_copy_tree(a, b, 3, count)) ok = 0;
    }
    return ok;
}

int jl_bak_make(void) {
    int slot = next_slot(), n = 0, ok; char d[PATHN], f[PATHN + 20];
    bdir(slot, d, sizeof d);
    ok = copy_set(g_root, d, &n);
    snprintf(f, sizeof f, "%s/info.txt", d);
    { char t[40]; snprintf(t, sizeof t, "files=%d\nok=%d\n", n, ok); jl_write(f, t, strlen(t)); }
    if (ok) save_next((slot + 1) % NBAK);
    jl_logu(ok ? "backup ok files" : "backup FAILED files", (unsigned)n);
    return ok;
}

int jl_bak_info(int slot, char *out, size_t cap) {
    char d[PATHN], f[PATHN + 20]; uint8_t *b; int n = 0, ok = 0;
    bdir(slot, d, sizeof d); snprintf(f, sizeof f, "%s/info.txt", d);
    b = jl_slurp(f, NULL, 200);
    if (!b) { out[0] = 0; return 0; }
    { const char *s = strstr((char *)b, "files="); if (s) n = atoi(s + 6); s = strstr((char *)b, "ok="); if (s) ok = atoi(s + 3); }
    free(b);
    snprintf(out, cap, "%d%s", n, ok ? "" : " (!)");
    return ok;
}

int jl_bak_restore(int slot) {
    char d[PATHN], f[PATHN + 20], root_j[PATHN]; int n = 0, i, ok = 1;
    bdir(slot, d, sizeof d);
    snprintf(f, sizeof f, "%s/info.txt", d);
    if (!jl_fexists(f)) return 0;
    snprintf(root_j, sizeof root_j, "%s/jellix", g_root);
    for (i = 0; i < NF; i++) {
        char a[PATHN + 40], b[PATHN + 40];
        snprintf(a, sizeof a, "%s/%s", d, FILES[i]); snprintf(b, sizeof b, "%s/%s", root_j, FILES[i]);
        if (jl_fexists(a)) { if (jl_copy(a, b)) n++; else ok = 0; }
    }
    for (i = 0; i < NT; i++) {
        char a[PATHN + 40], b[PATHN + 40];
        snprintf(a, sizeof a, "%s/%s", d, TREES[i]); snprintf(b, sizeof b, "%s/%s", root_j, TREES[i]);
        if (jl_is_dir(a) && !jl_copy_tree(a, b, 3, &n)) ok = 0;
    }
    jl_logu(ok ? "restore ok files" : "restore FAILED files", (unsigned)n);
    return ok;
}
