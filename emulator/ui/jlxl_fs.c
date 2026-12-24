/* jlxl_fs.c — файловые и строковые помощники лаунчера (stdio + dirent; под ActSDK и на ПК). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "jlxl_core.h"

#ifdef JLXL_HOST
#include <sys/stat.h>
#define IS_DIR(e) ((e)->d_type == DT_DIR)
#define MKDIR(p) mkdir((p), 0777)
#else
extern int mkdir(const char *pathname, unsigned int mode);
extern int remove(const char *pathname);
#define IS_DIR(e) (((e)->d_attrs & 0x0010) != 0)
#define MKDIR(p) mkdir((p), 0)
#endif

static jl_log_fn g_logfn;
static void (*g_prog)(const char *);
static uint8_t g_cbuf[8192];

void jl_set_logger(jl_log_fn f) { g_logfn = f; }
void jl_set_progress(void (*f)(const char *)) { g_prog = f; }
void jl_log(const char *s) { if (g_logfn) g_logfn(s); }
void jl_vlog(const char *s) { if (g_set.verbose) jl_log(s); }
void jl_log2(const char *a, const char *b) { char t[400]; snprintf(t, sizeof t, "%s %s", a, b); jl_log(t); }
void jl_vlog2(const char *a, const char *b) { if (g_set.verbose) jl_log2(a, b); }
void jl_logu(const char *a, unsigned v) { char t[160]; snprintf(t, sizeof t, "%s %u", a, v); jl_log(t); }

int jl_fexists(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return 0; fclose(f); return 1; }
long jl_fsize(const char *p) {
    FILE *f = fopen(p, "rb"); long n;
    if (!f) return -1;
    fseek(f, 0, SEEK_END); n = ftell(f); fclose(f); return n;
}
int jl_is_dir(const char *p) { DIR *d = opendir(p); if (!d) return 0; closedir(d); return 1; }

uint8_t *jl_slurp(const char *p, size_t *n, size_t maxlen) {
    FILE *f = fopen(p, "rb"); uint8_t *b; long len; size_t got;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0 || (size_t)len > maxlen) { fclose(f); return NULL; }
    b = (uint8_t *)malloc((size_t)len + 4);
    if (!b) { fclose(f); return NULL; }
    got = len ? fread(b, 1, (size_t)len, f) : 0; fclose(f);
    if (got != (size_t)len) { free(b); return NULL; }
    b[len] = b[len + 1] = b[len + 2] = b[len + 3] = 0;
    if (n) *n = got;
    return b;
}
int jl_write(const char *p, const void *d, size_t n) {
    FILE *f = fopen(p, "wb"); size_t w = 0;
    if (!f) return 0;
    if (n) w = fwrite(d, 1, n, f);
    fclose(f);
    return w == n;
}
int jl_copy(const char *src, const char *dst) {
    FILE *a = fopen(src, "rb"), *b; size_t n; int ok = 1;
    if (!a) return 0;
    b = fopen(dst, "wb");
    if (!b) { fclose(a); return 0; }
    while ((n = fread(g_cbuf, 1, sizeof g_cbuf, a)) > 0) if (fwrite(g_cbuf, 1, n, b) != n) { ok = 0; break; }
    fclose(a); fclose(b);
    if (!ok) remove(dst);
    return ok;
}
void jl_mkdirs(const char *path) {
    char t[PATHN * 2 + 32]; size_t i, n = strlen(path);
    if (n >= sizeof t) return;
    memcpy(t, path, n + 1);
    for (i = 1; i <= n; i++)
        if (t[i] == '/' || t[i] == 0) {
            char c = t[i]; t[i] = 0;
            if (i > 1 && strcmp(t, "/mnt") && !jl_is_dir(t)) MKDIR(t);
            t[i] = c;
        }
}
int jl_rm(const char *p) { return remove(p) == 0; }

int jl_copy_tree(const char *src, const char *dst, int depth, int *count) {
    DIR *d = opendir(src); struct dirent *e; int ok = 1;
    if (!d) return 0;
    jl_mkdirs(dst);
    while ((e = readdir(d))) {
        char a[PATHN + 260], b[PATHN + 260]; int ra, rb;
        if (e->d_name[0] == '.') continue;
        if (strlen(src) + strlen(e->d_name) + 2 >= sizeof a || strlen(dst) + strlen(e->d_name) + 2 >= sizeof b) { ok = 0; continue; }
        ra = snprintf(a, sizeof a, "%s/%s", src, e->d_name);
        rb = snprintf(b, sizeof b, "%s/%s", dst, e->d_name);
        if (ra < 0 || rb < 0 || (size_t)ra >= sizeof a || (size_t)rb >= sizeof b) { ok = 0; continue; }
        if (IS_DIR(e)) { if (depth > 0 && !jl_copy_tree(a, b, depth - 1, count)) ok = 0; }
        else { if (g_prog) g_prog(e->d_name); if (jl_copy(a, b)) { if (count) (*count)++; } else ok = 0; }
    }
    closedir(d);
    return ok;
}

/* ---- строки ---- */
int jl_u8(const char **p) {
    const unsigned char *s = (const unsigned char *)*p; int c = s[0];
    if (c == 0) return 0;
    if (c < 0x80) { *p += 1; return c; }
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) { *p += 2; return ((c & 0x1F) << 6) | (s[1] & 0x3F); }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) { *p += 3; return ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F); }
    *p += 1; return '?';
}
int jl_fold(int c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;     /* А..Я -> а..я */
    if (c == 0x401) return 0x451;                    /* Ё -> ё */
    return c;
}
int jl_icmp(const char *a, const char *b) {
    for (;;) {
        int x = jl_fold(jl_u8(&a)), y = jl_fold(jl_u8(&b));
        if (x != y) return x - y;
        if (!x) return 0;
    }
}
int jl_has_prefix_i(const char *s, const char *pre) {
    for (; *pre; s++, pre++) {
        int a = (unsigned char)*s, b = (unsigned char)*pre;
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}
char *jl_nextline(char **cur) {
    char *s = *cur, *e;
    if (!s || !*s) return NULL;
    e = s; while (*e && *e != '\n') e++;
    if (*e) { *e = 0; *cur = e + 1; } else *cur = e;
    jl_trim(s);
    return s;
}
void jl_trim(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}
int jl_split(char *s, char **f, int max) {
    int n = 0; f[n++] = s;
    while (*s && n < max) { if (*s == '|') { *s = 0; f[n++] = s + 1; } s++; }
    return n;
}
const char *jl_base(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }
void jl_noext(const char *name, char *out, size_t cap) {
    const char *dot = strrchr(name, '.'); size_t n = strlen(name);
    if (dot && dot != name) n = (size_t)(dot - name);
    if (n >= cap) n = cap - 1;
    memcpy(out, name, n); out[n] = 0;
}
int jl_ext_in(const char *name, const char *exts) {
    const char *dot = strrchr(name, '.'), *p; size_t n;
    if (!exts || !exts[0]) return 1;
    if (!dot) return 0;
    dot++; n = strlen(dot);
    for (p = exts; *p; ) {
        size_t m = 0; while (p[m] && p[m] != ',') m++;
        if (m == n) { size_t i; for (i = 0; i < m; i++) { int a = (unsigned char)dot[i], b = (unsigned char)p[i]; if (a >= 'A' && a <= 'Z') a += 32; if (a != b) break; } if (i == m) return 1; }
        p += m; if (*p == ',') p++;
    }
    return 0;
}
void jl_cat(char *dst, size_t cap, const char *a, const char *b, const char *c) {
    size_t n = 0; const char *s[3]; int i;
    s[0] = a; s[1] = b; s[2] = c;
    for (i = 0; i < 3; i++) { if (!s[i]) continue; while (*s[i] && n + 1 < cap) dst[n++] = *s[i]++; }
    dst[n] = 0;
}
