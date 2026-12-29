// Робота з текстом: без залежностей від ESP-IDF, тестується на ПК (tests/run.sh).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Fix { std::string wrong, right, why; };

// Відповідь моделі, розібрана на те, що вимовляємо, і службові теги:
//   [[mood:happy]]  [[fix:неправильно|правильно|чому]]  [[mem:факт]]  [[bye]]
struct Reply {
    std::string speech;
    std::string mood;
    std::vector<Fix> fixes;
    std::vector<std::string> memories;
    bool bye = false;
};

Reply parse_reply(const std::string &raw);
std::string for_speech(const std::string &s);                       // прибирає markdown, посилання, емодзі
std::vector<std::string> split_sentences(const std::string &s, size_t max_bytes = 360);
std::string utf8_cut(const std::string &s, size_t max_bytes);       // не розрізає літеру навпіл
std::string xml_escape(const std::string &s);
std::string url_encode(const std::string &s);
std::string trim(const std::string &s);
std::string lower_uk(const std::string &s);                         // нижній регістр: латиниця й кирилиця
std::string b64_encode(const uint8_t *d, size_t n);
std::vector<uint8_t> b64_decode(const char *s, size_t n);
bool is_stop_phrase(const std::string &heard);                      // «стоп», «до побачення», «досить»...
bool is_noise_transcript(const std::string &heard);                 // типові вигадки Whisper на тиші
bool hour_in(int h, int from, int to);                              // чи година в проміжку [from, to), можна через північ
int version_cmp(const std::string &a, const std::string &b);        // "v1.10.0" > "1.9.3"
std::vector<int16_t> resample(const int16_t *in, size_t n, int from, int to);
