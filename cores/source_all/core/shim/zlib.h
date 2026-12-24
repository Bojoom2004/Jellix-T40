/* Заглушка zlib для ядер без сжатия (zip/gz/cso/chd не поддерживаются). Реализации — core/jx_stubs_io.c */
#ifndef JX_ZLIB_STUB_H
#define JX_ZLIB_STUB_H
#include <stddef.h>
typedef unsigned char Bytef; typedef unsigned int uInt; typedef unsigned long uLong; typedef void *gzFile;
typedef struct z_stream_s { const Bytef *next_in; uInt avail_in; uLong total_in; Bytef *next_out; uInt avail_out; uLong total_out; char *msg; void *state; void *zalloc; void *zfree; void *opaque; int data_type; uLong adler; uLong reserved; } z_stream;
#define Z_OK 0
#define MAX_WBITS 15
#define Z_STREAM_END 1
#define Z_ERRNO (-1)
#define Z_DATA_ERROR (-3)
#define Z_FINISH 4
#define Z_NO_FLUSH 0
#define Z_DEFAULT_STRATEGY 0
#define Z_BUF_ERROR (-5)
int inflateInit2(z_stream *s, int bits); int inflate(z_stream *s, int flush); int inflateEnd(z_stream *s); int inflateReset(z_stream *s);
gzFile gzopen(const char *p, const char *m); int gzread(gzFile f, void *b, unsigned n); int gzwrite(gzFile f, const void *b, unsigned n);
int gzeof(gzFile f); long gzseek(gzFile f, long o, int w); int gzclose(gzFile f); int gzsetparams(gzFile f, int l, int s); const char *gzerror(gzFile f, int *e);
size_t gzfread(void *b, size_t s, size_t n, gzFile f);
unsigned long crc32(unsigned long crc, const unsigned char *buf, unsigned len);
#endif
