#include <stddef.h>
int inflateInit2(void *s, int b) { (void)s; (void)b; return -1; } int inflate(void *s, int f) { (void)s; (void)f; return -1; }
int inflateEnd(void *s) { (void)s; return -1; } int inflateReset(void *s) { (void)s; return -1; }
void *gzopen(const char *p, const char *m) { (void)p; (void)m; return 0; } int gzread(void *f, void *b, unsigned n) { (void)f; (void)b; (void)n; return -1; }
int gzwrite(void *f, const void *b, unsigned n) { (void)f; (void)b; (void)n; return -1; } int gzeof(void *f) { (void)f; return 1; }
long gzseek(void *f, long o, int w) { (void)f; (void)o; (void)w; return -1; } int gzclose(void *f) { (void)f; return -1; }
int gzsetparams(void *f, int l, int s) { (void)f; (void)l; (void)s; return -1; } const char *gzerror(void *f, int *e) { (void)f; if (e) *e = -1; return "no zlib"; }
size_t gzfread(void *b, size_t s, size_t n, void *f) { (void)b; (void)s; (void)n; (void)f; return 0; }
void emu_32x_startup_unused(void) {}
unsigned long crc32(unsigned long crc, const unsigned char *buf, unsigned len) {
    unsigned long c = crc ^ 0xFFFFFFFFUL; int k;
    if (!buf) return 0;
    while (len--) { c ^= *buf++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL))); }
    return (c ^ 0xFFFFFFFFUL) & 0xFFFFFFFFUL;
}
