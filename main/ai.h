#pragma once
#include <cJSON.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
// Ланцюжки безплатних провайдерів. Кожен запис "провайдер:модель"; якщо не вдалося, береться наступний,
// а той, що впав, відпочиває (429: скільки просить сервер, поганий ключ: година, мережа: хвилина).
namespace ai {
using Cancel = std::function<bool()>;
bool stt(const std::vector<int16_t> &pcm, std::string &text, const Cancel &c = nullptr);
// messages: масив OpenAI; виклики інструментів виконує сам і дописує в той самий масив
bool chat(cJSON *messages, std::string &answer, bool tools, const Cancel &c = nullptr);
bool tts(const std::string &text, std::vector<int16_t> &pcm16k, const Cancel &c = nullptr);
std::string search(const std::string &query, const Cancel &c = nullptr);     // граундінг
std::string status_json();                 // стан ланцюжків для вебсторінки
std::string probe(const std::string &chain, const std::string &entry);       // «Перевірити» на сторінці
std::string models(const std::string &provider);
}
