# Настройки ядер (расширение ABI v1, `core/jx_opts.h`)

Зачем: чтобы лаунчер мог показать меню «Настройки эмулятора» и менять поведение ядра без пересборки. Это **необязательное расширение**: ABI `jx_core_api` v1 не менялся, лаунчер, который эти функции не ищет, работает как раньше.

```c
typedef struct { const char *key, *desc, *values, *current; } jx_option;   /* values = "a|b|c" */
int  jx_core_option_count(void);
const jx_option *jx_core_option_get(int index);
int  jx_core_option_set(const char *key, const char *value);   /* 0 = принято, -1 = неизвестный ключ/значение */
/* батарейная память (сейв игры), необязательно: */
size_t jx_core_sram_size(void);      /* 0 = у игры нет SRAM */
void  *jx_core_sram_data(void);      /* хост читает/пишет её сам: восстановить после load(), сохранить при unload()/паузе */
```
* Все шесть функций экспортируются через `.dlsym` (`DL_EXPORT_SYMBOL`, файл `core/jx_export_lr.c`). Лаунчер обязан **проверять наличие экспорта** (ядра `nes` и `gb` их не имеют).
* `key` — стабильное машинное имя; `desc` — подпись для меню; `values` — допустимые значения через `|`; `current` — текущее значение (сразу после `init()` — по умолчанию).
* `set()` можно вызывать до и после `load()`; вступает в силу не позднее следующего `run_frame()`. Исключение: `md.sound_rate` — только со следующей загрузки игры (хост должен заново вызвать `info()`).
* Хранить выбор между запусками должен лаунчер (строка `ключ=значение` на ядро в конфиге на SD) и применять после `init()`.
* `jx_core_sram_data()` валидна только после успешного `load()` и до `unload()`.

## Настройки по ядрам
| ядро | ключи |
|---|---|
| `nes_qn` (QuickNES) | `frameskip` 0–3; `skip_next` 0/1 (одноразовый: хост ставит 1, когда кадр не успевает, ядро само сбрасывает); `sprite_limit` 8/unlimited; `equalizer` nes/famicom/tv/flat; `overscan` off/crop8 (240→224 строки); `audio` on/off |
| `md` (Mega Drive / SMS / GG, PicoDrive) | `region` auto/us/eu/jp; `pad` 6button/3button; `frameskip` 0/1/2; `fm` on/off; `psg` on/off; `sound_rate` 22050/32000/44100; `overclock_68k` 0/25/50/75/100 % |
| `snes` (snes9x2002) | переменные libretro-ядра подтягиваются автоматически: `snes9x2002_frameskip`, `…_frameskip_threshold`, `…_frameskip_interval`, `…_transparency`, `…_low_pass_filter`, `…_low_pass_range`, `…_overclock_cycles` |
| `nes`, `gb` | настроек нет (функции не экспортируются) |

## Универсальный адаптер libretro (`core/jx_libretro.c`)
Любое libretro-ядро на C без внешних зависимостей превращается в `jx_core_api`-ядро: адаптер реализует `environment`/`video`/`audio`/`input`, переменные ядра (`SET_CORE_OPTIONS_V2`/`V1`/`SET_VARIABLES`) выставляет как `jx_option`, пиксельные форматы XRGB8888/0RGB1555 переводит в RGB565, состояние оборачивает в `CRC32 + длина`. Параметры ядра задаются при сборке (`JXLR_NAME`, `JXLR_EXT`, `JXLR_W/H`, `JXLR_FPS`, `JXLR_RATE`, `JXLR_MEM`) — см. `manifests/snes.conf`. Память, строки, `snprintf`, `qsort`, заглушки файлов/zlib — `core/jx_libc.c` (арена хоста, импортов libc в `.so` нет).
