#pragma once
#include <cstdint>
#include <string>
#include <vector>
// Мікрофон, динамік, ехоподавлення, виявлення мовлення. Усе на 16 кГц моно.
namespace audio {
static const int RATE = 16000;
bool init();

// Відтворення. play() блокується, коли буфер повний; повертає false, якщо відтворення перервали
bool play(const int16_t *pcm, size_t n);
void tone(int hz, int ms, float vol = 0.25f);
void stop();                    // миттєво замовкнути; play() повертатиме false до resume()
void resume();
bool playing();
float out_level();              // 0..1, для губ
float in_level();               // 0..1, для смужок рівня

// Запис фрази
void capture_begin(bool preroll);       // preroll: додати ~1 с до початку (коли перебили)
enum class Cap { Waiting, Speaking, Done };
Cap capture_state();
std::vector<int16_t> capture_end();

// Події з фонової задачі (скидаються читанням)
bool take_wake();
bool interrupted();             // перебили під час відтворення: звук уже зупинено
void clear_interrupt();
void allow_barge(bool on);

std::string self_test();        // шум у динамік -> мікрофон: перевіряє обидва й калібрує затримку ехо
}
