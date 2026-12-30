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
int buffered_ms();              // скільки звуку ще чекає в буфері
int stack_left();
int gaps();                     // скільки разів звук запинався через брак даних
float in_level();               // 0..1, для смужок рівня

// Запис фрази
void capture_begin(bool preroll);       // preroll: додати ~1 с до початку (коли перебили)
bool capturing_now();
enum class Cap { Waiting, Speaking, Done };
Cap capture_state();
std::vector<int16_t> capture_end();

// Потік мікрофона для живої розмови. Поки пристрій говорить, замість мікрофона йде тиша; коли перебили, іде й початок фрази
void mic_stream(bool on);
bool mic_read(int16_t *d, size_t n);    // false = ще не набралося n відліків
int since_voice_ms();                   // скільки минуло, відколи чули голос

// Події з фонової задачі (скидаються читанням)
bool take_wake();
bool interrupted();             // перебили під час відтворення: звук уже зупинено
void clear_interrupt();
void allow_barge(bool on, bool voice = true);     // voice: перебиває будь-яка мова, інакше лише «Okay Nabu»

void soft(bool on);             // тихіше: коли озиваємося першими
std::string sound_test(const std::vector<int16_t> &speech, float top);   // грає зразки й пише, що чує мікрофон; запис у recording()
std::string recording();        // WAV: мікрофон ліворуч, те, що пішло на динамік, праворуч
std::string self_test();        // шум у динамік -> мікрофон: перевіряє обидва й калібрує затримку ехо
}
