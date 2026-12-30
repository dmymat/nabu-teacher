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
bool chat(cJSON *messages, std::string &answer, bool tools, const Cancel &c = nullptr, const char *chain = "llm_chain");
bool tts(const std::string &text, std::vector<int16_t> &pcm16k, const Cancel &c = nullptr);
std::string search(const std::string &query, const Cancel &c = nullptr);     // граундінг
std::string article(const std::string &title, const Cancel &c = nullptr);      // «Назва\nтекст» статті Вікіпедії саме про це або порожньо
std::string tool(const std::string &name, const cJSON *args);                // web_search, weather
bool voice(const std::string &entry, const std::string &text, std::vector<int16_t> &pcm16k);   // конкретний голос
std::string status_json();                 // стан ланцюжків для вебсторінки
std::string probe(const std::string &chain, const std::string &entry);       // «Перевірити» на сторінці
std::string models(const std::string &provider);
}
