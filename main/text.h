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
std::vector<std::string> speech_chunks(const std::string &s);        // перше речення окремо, решта разом: менше запитів до голосу
std::vector<std::string> words_of(const std::string &s);             // слова малими літерами, без розділових знаків та апострофів
std::string stem_uk(const std::string &word);                       // груба основа: щоб «театр» знаходив «театру»
bool mentions(const std::string &text, const std::string &phrase);  // чи йдеться в тексті про це: є всі вагомі слова фрази
bool similar(const std::string &a, const std::string &b);           // той самий факт іншими словами
bool is_grim(const std::string &s);                                 // війна, смерть, хвороби: про таке першими не заговорюємо
std::vector<std::pair<std::string, std::string>> rss_items(const std::string &xml, size_t max);      // заголовок і короткий зміст
bool is_rude(const std::string &s);                                 // лайку не запамʼятовуємо й не вчимо
int volume_step(int v, const std::string &how);                     // louder, much_louder, quieter, much_quieter
std::vector<std::string> wiki_facts(const std::string &wikitext);   // рядки «Чи знаєте ви» без розмітки
class Down24to16 {                                                  // потокове 24 -> 16 кГц без клацань на межах шматків
public:
    void reset() { *this = Down24to16(); }
    void push(const int16_t *in, size_t n, std::vector<int16_t> &out);
private:
    int16_t h_[32] = {};
    unsigned p_ = 0, phase_ = 0;
};
std::vector<int16_t> resample(const int16_t *in, size_t n, int from, int to);
