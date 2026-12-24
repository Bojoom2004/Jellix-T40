/* jlxl_core.h — общие типы и функции лаунчера Jellix (файлы, настройки, темы, системы, избранное). Без ActSDK. */
#ifndef JLXL_CORE_H
#define JLXL_CORE_H
#ifdef JX_TARGET_ACT
#include <types.h>
#endif
#include <stdint.h>
#include <stddef.h>

#define JL_VERSION "1.6"
#define NSYS    10          /* систем (эмуляторов) максимум */
#define NTHEME  16
#define MAXFAV  200
#define MAXREC  24
#define PATHN   240
#define NCAND   6           /* кандидатов приложений/библиотек на систему */

typedef struct {
    char id[12], name[28], exts[44], dirs[60];
    char app[PATHN];        /* "stock" или путь к emulator.app (относительный — от корня карты) */
    char lib_src[PATHN];    /* необязательно: .so по умолчанию (подкладывается в lib_dst) */
    char lib_dst[PATHN];    /* куда эмулятор ждёт библиотеку, напр. /mnt/card/libsfc.so */
    char icon[56];
} jl_sys;

typedef struct { char name[24]; uint16_t bg, row, row_edge, sel, sel_edge, panel, panel_e, bar, text, dim, accent; } jl_theme;

typedef struct {
    int lang;                               /* 0 ru, 1 en */
    char theme[24];
    int bright, vol;                        /* -1 = не трогать; яркость 1..5, громкость 0..10 */
    int thumb, tile_fav, tile_rec, tile_cont, sort_desc, fav_first, hide_ext, verbose, saver_idx, standby_idx;
    int show_stats, cpu_idx, key_raw, emu_view;       /* строка состояния внизу; профиль CPU 0 авто/1 бодрый/2 максимум; сырые клавиши */
    char emu[NSYS][PATHN];                  /* выбранное пользователем приложение эмулятора (пусто = по умолчанию) */
    char lib[NSYS][PATHN];                  /* выбранная .so (пусто = по умолчанию) */
} jl_settings;

extern char g_root[160];
extern jl_settings g_set;
extern jl_sys g_sys[NSYS]; extern int g_nsys;
extern jl_theme g_th[NTHEME]; extern int g_nth; extern jl_theme g_c;
extern char g_fav[MAXFAV][PATHN]; extern int g_nfav;
extern char g_rec[MAXREC][PATHN]; extern int g_nrec;

/* ---- файлы (jlxl_fs.c) ---- */
typedef void (*jl_log_fn)(const char *);
void jl_set_logger(jl_log_fn f);
void jl_set_progress(void (*f)(const char *what));
void jl_log(const char *s);
void jl_vlog(const char *s);                    /* только при «подробном логе» */
void jl_log2(const char *a, const char *b);
void jl_vlog2(const char *a, const char *b);
void jl_logu(const char *a, unsigned v);
int  jl_fexists(const char *p);
long jl_fsize(const char *p);                   /* -1, если файла нет */
int  jl_is_dir(const char *p);
uint8_t *jl_slurp(const char *p, size_t *n, size_t maxlen);   /* +4 нулевых байта; free() */
int  jl_write(const char *p, const void *d, size_t n);
int  jl_copy(const char *src, const char *dst);
void jl_mkdirs(const char *path);               /* mkdir -p (включая последний компонент) */
int  jl_rm(const char *p);
int  jl_copy_tree(const char *src, const char *dst, int depth, int *count);
int  jl_u8(const char **p);                     /* следующий кодпоинт; 0 = конец */
int  jl_fold(int cp);                           /* регистр: латиница и кириллица -> строчные */
int  jl_icmp(const char *a, const char *b);     /* сравнение без учёта регистра, UTF-8 */
int  jl_has_prefix_i(const char *s, const char *pre);
char *jl_nextline(char **cur);                  /* следующая строка буфера (меняет буфер), NULL в конце */
void jl_trim(char *s);
int  jl_split(char *s, char **f, int max);      /* разбор по '|' */
const char *jl_base(const char *path);          /* имя файла после последнего '/' */
void jl_noext(const char *name, char *out, size_t cap);   /* имя без расширения */
int  jl_ext_in(const char *name, const char *exts);       /* расширение входит в "a,b,c" */
void jl_cat(char *dst, size_t cap, const char *a, const char *b, const char *c);   /* dst=a+b+c */

/* ---- настройки (jlxl_cfg.c) ---- */
void jl_cfg_load_all(void);                     /* settings, темы, системы, избранное, недавние */
void jl_set_save(void);
void jl_fav_save(void); void jl_rec_save(void);
int  jl_fav_has(const char *path);
int  jl_fav_toggle(const char *path);           /* возвращает 1, если стало избранным */
void jl_rec_push(const char *path);
void jl_theme_apply(const char *name);
int  jl_theme_index(void);
int  jl_sys_find(const char *id);
int  jl_sys_of_path(const char *path);          /* по папке game/<dir>/ или расширению; -1 если не найдено */
void jl_emu_resolve(int sys, char *app, size_t cap, const char *stock);   /* какое приложение запускать */
int  jl_lib_stage(int sys);                     /* подложить выбранную .so (1 — готово/не нужно, 0 — ошибка) */
void jl_path_state(int sys, const char *rom, int slot, char *out, size_t cap);   /* .../states/<sys>/<имя>_<n>.jth */
void jl_path_cover(int sys, const char *rom, const char *ext, char *out, size_t cap);
void jl_dirs_ensure(void);                      /* saves/, states/, covers/, backup/, emu/<sys>/ */

/* ---- резервные копии (jlxl_bak.c) ---- */
#define NBAK 3
int  jl_bak_make(void);                         /* 1 — готово; копия по кругу b1..b3 */
int  jl_bak_info(int slot, char *out, size_t cap);   /* 1 — копия есть; out: описание */
int  jl_bak_restore(int slot);

#endif
