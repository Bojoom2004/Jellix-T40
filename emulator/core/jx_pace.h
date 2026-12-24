/* Темп кадров по звуку. Ядро отдаёт N звуковых пар за кадр при частоте R, значит кадр длится N/R секунд
 * (у Game Boy 548/32768 = 16,72 мс, а не 16,67 мс при «60 кадрах/с»). Если гнать ровно 60 кадров/с, буфер звука
 * медленно переполняется. Регулятор берёт номинальный период и поправляет его по заполнению звукового буфера
 * (не больше ±2 %): буфер полнее цели -> кадр чуть длиннее, пустее -> короче. Только целые числа. */
#ifndef JX_PACE_H
#define JX_PACE_H
#include <stdint.h>
typedef struct { uint32_t nominal_us; } jx_pace;
/* audio_rate == 0 или pairs_per_frame == 0 — звука нет: период берётся из fallback_fps (0 -> 60). */
void jx_pace_init(jx_pace *p, uint32_t audio_rate, uint32_t pairs_per_frame, uint32_t fallback_fps);
/* fill_pairs — сколько пар сейчас в буфере, target_pairs — желаемое заполнение (обычно половина буфера).
 * Возвращает период следующего кадра в микросекундах. target_pairs <= 0 — без поправки. */
uint32_t jx_pace_next_us(const jx_pace *p, int32_t fill_pairs, int32_t target_pairs);
#endif
