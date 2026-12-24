/* Плитки главного экрана из реальных данных.
 * Реестр платформ/приложений (данные, а не код) + каталог игр -> список плиток страницы.
 * Если для платформы нет готовой картинки плитки (нет дизайна), рисуется запасная плитка кодом. */
#ifndef JX_APPS_H
#define JX_APPS_H
#include "jx_gfx.h"
#include "jx_catalog.h"
#define JX_TILE_W 57
#define JX_TILE_H 58

enum { JX_DEF_PLATFORM=0, JX_DEF_APP=1 };
typedef struct {
    const char *key;      /* для платформы — jx_game.platform ("Game Boy"); для приложения — внутреннее имя ("settings") */
    const char *label;    /* подпись ("Game Boy") */
    const char *art;      /* имя ресурса готовой плитки ("tiles__tile_gba") или NULL — тогда запасная плитка */
    uint8_t kind;         /* JX_DEF_* */
} jx_def;

typedef struct { int def; /* индекс в реестре или -1 для неизвестной платформы */ const char *key; const char *label; int count; } jx_tile_ref;

/* Сколько видимых (не скрытых) игр платформы platform. */
int jx_apps_count(const jx_catalog *cat, const char *platform);
/* Плитки страницы «Игры»: платформы из реестра в порядке реестра, у которых есть хотя бы одна видимая игра, затем
 * найденные в каталоге платформы, которых нет в реестре (в порядке появления, подпись = ключ). Возвращает число плиток (<= max). */
int jx_apps_collect_platforms(const jx_catalog *cat, const jx_def *defs, int ndefs, jx_tile_ref *out, int max);
/* Плитки страницы «Приложения»: все определения kind==JX_DEF_APP в порядке реестра (count=0). */
int jx_apps_collect_apps(const jx_def *defs, int ndefs, jx_tile_ref *out, int max);
/* Запасная плитка 57x58: фон, крупные инициалы, подпись. pixels — JX_TILE_W*JX_TILE_H, out->px указывает на них. */
void jx_tile_fallback(uint16_t *pixels, jx_img *out, const jx_font *big, const jx_font *small, const char *label, uint16_t accent);
#endif
