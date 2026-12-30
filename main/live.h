#pragma once
#include "skills.h"
#include <cJSON.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
// Жива розмова через Gemini Live: голос іде в модель напряму й напряму повертається, одне зʼєднання на всю розмову.
namespace live {
enum class End { Done, Failed, Dropped };       // Failed: розмова не почалася; Dropped: обірвалася посередині
enum class State { Listen, Think, Speak };
struct Session {
    std::string model, voice, lang, prompt;
    std::string opener;                         // подія, з якою модель озивається першою
    bool google = true;                         // вбудований пошук Google
    std::string sources;                        // на що спиралася модель, для перевірки
    int idle_s = 25;
    bool patient = false;                       // людина сама попросила почати: дати їй час подумати
    bool resumed = false;                       // продовження після обриву: не чекаємо першої фрази коротше
    const std::vector<int16_t> *test = nullptr; // замість мікрофона цей запис; звук лише рахуємо, не граємо
    std::vector<std::vector<int16_t>> next;     // для перевірки: наступні репліки людини
    std::function<void()> on_ready;
    std::function<void(State)> on_state;
    std::function<skills::Result(const std::string &name, const cJSON *args)> on_tool;
    std::function<std::string(int turns, bool spoke)> lull;   // людина мовчить: подія, з якою модель веде далі сама; порожньо = мовчати
    std::function<std::string()> event;         // щось настало (таймер): сказати, щойно ніхто не говорить; порожньо = нічого
    std::function<bool()> urgent;               // розмову треба перервати негайно
    std::function<void(const std::string &user, const std::string &nabu, bool cut)> on_turn;
    std::function<bool()> button;               // щойно натиснули
    // підсумок
    std::string err;
    int turns = 0, first_audio_ms = -1;
    float audio_s = 0;
};
End run(Session &s);
}
