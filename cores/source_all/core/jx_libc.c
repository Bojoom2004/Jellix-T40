/* Минимальная «libc» для портов без libc (ядра .so Actions не импортируют ничего).
 * malloc/free — из арены хоста (jx_libc_init(mem,size) в init()). Без float в printf. */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include "jx_libc.h"

typedef struct Hdr { uint32_t size, used, pad0, pad1; } Hdr;   /* 16 байт: полезная нагрузка выровнена на 16 */
static uint8_t *hb; static size_t hs, hcur, hpeak;
static Hdr *hnext(Hdr *h) { uint8_t *n = (uint8_t *)(h + 1) + h->size; return n < hb + hs ? (Hdr *)n : 0; }
void jx_libc_init(void *mem, size_t size) {
    uintptr_t a = ((uintptr_t)mem + 15u) & ~(uintptr_t)15u;
    size = (size - (a - (uintptr_t)mem)) & ~(size_t)15u;
    hb = (uint8_t *)a; hs = size; hcur = hpeak = 0;
    { Hdr *h = (Hdr *)hb; h->size = (uint32_t)(size - sizeof(Hdr)); h->used = 0; }
}
size_t jx_libc_peak(void) { return hpeak; }
size_t jx_libc_used(void) { return hcur; }
size_t jx_libc_size(void) { return hs; }
void *malloc(size_t n) {
    Hdr *h, *m;
    if (!hb) return 0;
    n = (n + 15u) & ~(size_t)15u; if (!n) n = 16;
    for (h = (Hdr *)hb; h; h = hnext(h)) {
        if (h->used) continue;
        for (m = hnext(h); m && !m->used; m = hnext(h)) h->size += (uint32_t)(sizeof(Hdr) + m->size);
        if (h->size < n) continue;
        if (h->size >= n + 2 * sizeof(Hdr)) { Hdr *t = (Hdr *)((uint8_t *)(h + 1) + n); t->size = (uint32_t)(h->size - n - sizeof(Hdr)); t->used = 0; h->size = (uint32_t)n; }
        h->used = 1; hcur += h->size; if (hcur > hpeak) hpeak = hcur;
        return h + 1;
    }
    return 0;
}
void free(void *p) { Hdr *h; if (!p) return; h = (Hdr *)p - 1; if (!h->used) return; h->used = 0; hcur -= h->size; }
void *calloc(size_t a, size_t b) { size_t n = a * b; uint8_t *p; if (a && n / a != b) return 0; p = (uint8_t *)malloc(n); if (p) { size_t i; uint32_t *w = (uint32_t *)p; for (i = 0; i < (n >> 2); i++) w[i] = 0; for (i = n & ~(size_t)3; i < n; i++) p[i] = 0; } return p; }
void *realloc(void *p, size_t n) {
    Hdr *h; uint8_t *q; size_t i;
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    h = (Hdr *)p - 1;
    if (h->size >= n) return p;
    q = (uint8_t *)malloc(n); if (!q) return 0;
    for (i = 0; i < h->size; i++) q[i] = ((uint8_t *)p)[i];
    free(p); return q;
}
/* ---- string.h / stdlib.h / ctype.h ---- */
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n) { while (n && *a && *a == *b) { a++; b++; n--; } return n ? (unsigned char)*a - (unsigned char)*b : 0; }
static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int tolower(int c) { return lc(c); }
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
int isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { c = lc(c); return c >= 'a' && c <= 'z'; }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int isprint(int c) { return c >= 32 && c < 127; }
int isxdigit(int c) { c = lc(c); return isdigit(c) || (c >= 'a' && c <= 'f'); }
int strcasecmp(const char *a, const char *b) { while (*a && lc((unsigned char)*a) == lc((unsigned char)*b)) { a++; b++; } return lc((unsigned char)*a) - lc((unsigned char)*b); }
int strncasecmp(const char *a, const char *b, size_t n) { while (n && *a && lc((unsigned char)*a) == lc((unsigned char)*b)) { a++; b++; n--; } return n ? lc((unsigned char)*a) - lc((unsigned char)*b) : 0; }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) ; return r; }
char *strncpy(char *d, const char *s, size_t n) { char *r = d; while (n && *s) { *d++ = *s++; n--; } while (n--) *d++ = 0; return r; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *d, const char *s, size_t n) { char *r = d; d += strlen(d); while (n-- && *s) *d++ = *s++; *d = 0; return r; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *h, const char *n) { size_t l = strlen(n); if (!l) return (char *)h; for (; *h; h++) if (*h == *n && !strncmp(h, n, l)) return (char *)h; return 0; }
char *strdup(const char *s) { size_t n = strlen(s) + 1; char *p = (char *)malloc(n); if (p) { size_t i; for (i = 0; i < n; i++) p[i] = s[i]; } return p; }
void *memchr(const void *s, int c, size_t n) { const unsigned char *p = (const unsigned char *)s; while (n--) { if (*p == (unsigned char)c) return (void *)p; p++; } return 0; }
int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
long strtol(const char *s, char **e, int base) {
    long v = 0; int neg = 0, d;
    while (isspace((unsigned char)*s)) s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if ((!base || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { s += 2; base = 16; } else if (!base) base = (s[0] == '0') ? 8 : 10;
    for (;; s++) { d = isdigit((unsigned char)*s) ? *s - '0' : (isalpha((unsigned char)*s) ? lc(*s) - 'a' + 10 : 99); if (d >= base) break; v = v * base + d; }
    if (e) *e = (char *)s;
    return neg ? -v : v;
}
unsigned long strtoul(const char *s, char **e, int base) { return (unsigned long)strtol(s, e, base); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
/* qsort: сортировка вставками для малых n, иначе «куча» — без рекурсии и без malloc */
static void swp(unsigned char *a, unsigned char *b, size_t w) { while (w--) { unsigned char t = *a; *a++ = *b; *b++ = t; } }
static void sift(unsigned char *b, size_t n, size_t w, int (*c)(const void *, const void *), size_t i) {
    for (;;) { size_t l = 2 * i + 1, m = i; if (l >= n) return; if (c(b + l * w, b + m * w) > 0) m = l; if (l + 1 < n && c(b + (l + 1) * w, b + m * w) > 0) m = l + 1; if (m == i) return; swp(b + i * w, b + m * w, w); i = m; }
}
void qsort(void *base, size_t n, size_t w, int (*c)(const void *, const void *)) {
    unsigned char *b = (unsigned char *)base; size_t i;
    if (n < 2) return;
    for (i = n / 2; i-- > 0;) sift(b, n, w, c, i);
    for (i = n - 1; i > 0; i--) { swp(b, b + i * w, w); sift(b, i, w, c, 0); }
}
/* ---- snprintf без float: %d %i %u %x %X %o %c %s %p %% с флагами 0,-,+ ширина/точность, модификаторы l, h, z ---- */
static size_t put(char *o, size_t cap, size_t n, char c) { if (n + 1 < cap) o[n] = c; return n + 1; }
int vsnprintf(char *o, size_t cap, const char *f, va_list ap) {
    size_t n = 0;
    for (; *f; f++) {
        int left = 0, zero = 0, plus = 0, w = 0, prec = -1, lng = 0, base = 10, up = 0, neg = 0, len, pad, i;
        char tmp[34]; const char *s; unsigned long v;
        if (*f != '%') { n = put(o, cap, n, *f); continue; }
        f++;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') plus = 1; else if (*f == ' ' || *f == '#') ; else break; }
        if (*f == '*') { w = va_arg(ap, int); if (w < 0) { left = 1; w = -w; } f++; } else while (isdigit((unsigned char)*f)) w = w * 10 + *f++ - '0';
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = va_arg(ap, int); f++; } else while (isdigit((unsigned char)*f)) prec = prec * 10 + *f++ - '0'; }
        while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 't' || *f == 'j') { if (*f == 'l' || *f == 'z') lng = 1; f++; }
        if (!*f) break;
        switch (*f) {
        case '%': n = put(o, cap, n, '%'); continue;
        case 'c': tmp[0] = (char)va_arg(ap, int); s = tmp; len = 1; goto str;
        case 's': s = va_arg(ap, const char *); if (!s) s = "(null)"; for (len = 0; s[len] && (prec < 0 || len < prec); len++) ; goto str;
        case 'd': case 'i': { long x = lng ? va_arg(ap, long) : (long)va_arg(ap, int); if (x < 0) { neg = 1; v = (unsigned long)-x; } else v = (unsigned long)x; break; }
        case 'u': v = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int); break;
        case 'x': base = 16; v = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int); break;
        case 'X': base = 16; up = 1; v = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int); break;
        case 'o': base = 8; v = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned int); break;
        case 'p': base = 16; v = (unsigned long)va_arg(ap, void *); break;
        default: n = put(o, cap, n, '%'); n = put(o, cap, n, *f); continue;   /* %f/%g и пр. не поддерживаются */
        }
        i = 33; tmp[i] = 0;
        do { int d = (int)(v % (unsigned)base); tmp[--i] = (char)(d < 10 ? '0' + d : (up ? 'A' : 'a') + d - 10); v /= (unsigned)base; } while (v && i > 1);
        if (neg) tmp[--i] = '-'; else if (plus && base == 10) tmp[--i] = '+';
        s = tmp + i; len = 33 - i;
        if (zero && !left && prec < 0) { int sg = (*s == '-' || *s == '+'); if (sg) n = put(o, cap, n, *s++), len--, w--; for (pad = w - len; pad > 0; pad--) n = put(o, cap, n, '0'); w = 0; }
str:
        pad = w - len;
        if (!left) while (pad-- > 0) n = put(o, cap, n, ' ');
        for (i = 0; i < len; i++) n = put(o, cap, n, s[i]);
        if (left) while (pad-- > 0) n = put(o, cap, n, ' ');
    }
    if (cap) o[n < cap ? n : cap - 1] = 0;
    return (int)n;
}
int snprintf(char *o, size_t cap, const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vsnprintf(o, cap, f, ap); va_end(ap); return r; }
int sprintf(char *o, const char *f, ...) { va_list ap; int r; va_start(ap, f); r = vsnprintf(o, 0x7fffffff, f, ap); va_end(ap); return r; }
int vsprintf(char *o, const char *f, va_list ap) { return vsnprintf(o, 0x7fffffff, f, ap); }
/* ---- прочее: bsearch, rand, time, exit (в прошивке нет libc; ядро не должно завершать процесс) ---- */
void *bsearch(const void *key, const void *base, size_t n, size_t w, int (*c)(const void *, const void *)) {
    size_t lo = 0, hi = n;
    while (lo < hi) { size_t mid = (lo + hi) / 2; const void *p = (const char *)base + mid * w; int r = c(key, p); if (!r) return (void *)p; if (r < 0) hi = mid; else lo = mid + 1; }
    return 0;
}
static unsigned long rnd = 1;
void srand(unsigned s) { rnd = s; }
int rand(void) { rnd = rnd * 1103515245UL + 12345UL; return (int)((rnd >> 16) & 0x7fff); }
long time(long *t) { static long fake = 1700000000L; if (t) *t = fake; return fake; }
void exit(int c) { (void)c; for (;;) ; }
void abort(void) { for (;;) ; }
/* ---- stdio-заглушки: вывода и файлов в ядре нет ---- */
int printf(const char *f, ...) { (void)f; return 0; }
int puts(const char *s) { (void)s; return 0; }
int putchar(int c) { return c; }
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }
/* ---- sinf/cosf/tanf: минимальные (soft-float libgcc), точность ~1e-6 — достаточно для DSP-1 ---- */
static float jx_sinpoly(float x) {          /* |x| <= pi/2 */
    float x2 = x * x;
    return x * (1.0f + x2 * (-1.0f/6 + x2 * (1.0f/120 + x2 * (-1.0f/5040 + x2 * (1.0f/362880)))));
}
float sinf(float x) {
    const float PI = 3.14159265f, HP = 1.57079633f, TP = 6.28318531f;
    int neg = 0;
    if (x < 0) { x = -x; neg = 1; }
    if (x > TP) { x = x - TP * (float)(int)(x / TP); }
    if (x > PI) { x -= PI; neg = !neg; }
    if (x > HP) x = PI - x;
    { float r = jx_sinpoly(x); return neg ? -r : r; }
}
float cosf(float x) { return sinf(x + 1.57079633f); }
float tanf(float x) { float c = cosf(x); if (c == 0.0f) c = 1e-9f; return sinf(x) / c; }
/* ---- файловые и zlib-заглушки: у ядра нет файловой системы (всё через память хоста) ---- */
typedef struct jx_file jx_file;
jx_file *fopen(const char *p, const char *m) { (void)p; (void)m; return 0; }
int fclose(jx_file *f) { (void)f; return -1; }
size_t fread(void *b, size_t s, size_t n, jx_file *f) { (void)b; (void)s; (void)n; (void)f; return 0; }
size_t fwrite(const void *b, size_t s, size_t n, jx_file *f) { (void)b; (void)s; (void)n; (void)f; return 0; }
int fseek(jx_file *f, long o, int w) { (void)f; (void)o; (void)w; return -1; }
long ftell(jx_file *f) { (void)f; return -1; }
int feof(jx_file *f) { (void)f; return 1; }
int ferror(jx_file *f) { (void)f; return 1; }
char *fgets(char *b, int n, jx_file *f) { (void)b; (void)n; (void)f; return 0; }
int fflush(jx_file *f) { (void)f; return 0; }
int fprintf(jx_file *f, const char *fmt, ...) { (void)f; (void)fmt; return 0; }
int vfprintf(jx_file *f, const char *fmt, va_list ap) { (void)f; (void)fmt; (void)ap; return 0; }
void perror(const char *s) { (void)s; }
char *getenv(const char *n) { (void)n; return 0; }
int remove(const char *p) { (void)p; return -1; }
int rename(const char *a, const char *b) { (void)a; (void)b; return -1; }
int gettimeofday(void *tv, void *tz) { (void)tz; if (tv) { ((long *)tv)[0] = 1700000000L; ((long *)tv)[1] = 0; } return 0; }
double round(double x) { return (double)(long)(x + (x < 0 ? -0.5 : 0.5)); }
int inflateInit2(void *s, int b) { (void)s; (void)b; return -1; }
int inflate(void *s, int f) { (void)s; (void)f; return -1; }
int inflateEnd(void *s) { (void)s; return -1; }
int inflateReset(void *s) { (void)s; return -1; }
void *gzopen(const char *p, const char *m) { (void)p; (void)m; return 0; }
int gzread(void *f, void *b, unsigned n) { (void)f; (void)b; (void)n; return -1; }
int gzwrite(void *f, const void *b, unsigned n) { (void)f; (void)b; (void)n; return -1; }
int gzeof(void *f) { (void)f; return 1; }
long gzseek(void *f, long o, int w) { (void)f; (void)o; (void)w; return -1; }
int gzclose(void *f) { (void)f; return -1; }
int gzsetparams(void *f, int l, int s) { (void)f; (void)l; (void)s; return -1; }
const char *gzerror(void *f, int *e) { (void)f; if (e) *e = -1; return "no zlib"; }
size_t gzfread(void *b, size_t s, size_t n, void *f) { (void)b; (void)s; (void)n; (void)f; return 0; }
float sqrtf(float x) {
    float g, h; int i;
    if (x <= 0.0f) return 0.0f;
    g = x > 1.0f ? x * 0.5f : 1.0f;
    for (i = 0; i < 20; i++) { h = 0.5f * (g + x / g); if (h == g) break; g = h; }
    return g;
}
int errno;     /* нужен libm.a из тулчейна */
int *__sdethread_errno_pointer(void) { return &errno; }
/* zlib-совместимая crc32 (PicoDrive определяет игры по CRC для хаков совместимости) */
unsigned long crc32(unsigned long crc, const unsigned char *buf, unsigned len) {
    unsigned long c = crc ^ 0xFFFFFFFFUL; int k;
    if (!buf) return 0;
    while (len--) { c ^= *buf++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL))); }
    return (c ^ 0xFFFFFFFFUL) & 0xFFFFFFFFUL;
}
double fabs(double x) { return x < 0 ? -x : x; }
double ldexp(double x, int n) { while (n > 0) { x *= 2.0; n--; } while (n < 0) { x *= 0.5; n++; } return x; }
