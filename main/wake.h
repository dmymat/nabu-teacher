#pragma once
#include <cstddef>
#include <cstdint>
// Локальне слово активації «Okay Nabu» (microWakeWord, модель вшита у прошивку). Звук не покидає пристрій.
namespace wake {
bool init();
bool feed(const int16_t *pcm, size_t n);     // 16 кГц; true = почули слово
void reset();
float last();                                // остання ймовірність 0..1 (для вебсторінки)
}
