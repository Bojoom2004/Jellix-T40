/* Мини-замена libretro-common filestream для gpSP: «файл» — только ROM, лежащий в памяти (его даёт эмулятор); всё остальное не открывается.
 * Плюс localtime() без реальных часов (RTC игры получат фиксированное время). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
struct RFILE { const uint8_t *d; int64_t sz, pos; };
typedef struct RFILE RFILE;
static RFILE s_rom; static const char *s_path; static int s_open;
void jx_gba_rom_set(const void *data, size_t size, const char *path) { s_rom.d = (const uint8_t *)data; s_rom.sz = (int64_t)size; s_rom.pos = 0; s_path = path; }
RFILE *filestream_open(const char *path, unsigned mode, unsigned hints) {
    (void)mode; (void)hints;
    if (!s_rom.d || !path || !s_path || strcmp(path, s_path) != 0) return NULL;
    s_rom.pos = 0; s_open++; return &s_rom;
}
int64_t filestream_read(RFILE *f, void *buf, int64_t len) {
    int64_t n; if (!f || len <= 0) return 0;
    n = f->sz - f->pos; if (n > len) n = len; if (n < 0) n = 0;
    memcpy(buf, f->d + f->pos, (size_t)n); f->pos += n; return n;
}
int64_t filestream_seek(RFILE *f, int64_t off, int whence) {
    int64_t p; if (!f) return -1;
    p = whence == 0 ? off : whence == 1 ? f->pos + off : f->sz + off;
    if (p < 0) return -1; f->pos = p; return 0;
}
int64_t filestream_get_size(RFILE *f) { return f ? f->sz : 0; }
int filestream_close(RFILE *f) { (void)f; if (s_open) s_open--; return 0; }
struct retro_vfs_interface_info;
void filestream_vfs_init(const struct retro_vfs_interface_info *i) { (void)i; }
static struct tm s_tm = { 0, 0, 12, 1, 0, 110, 5, 0, 0 };
struct tm *localtime(const time_t *t) { (void)t; return &s_tm; }
