#pragma once
#include <cJSON.h>
#include <cstdint>
#include <string>
// Таймери й нагадування. Лежать у памʼяті пристрою, переживають перезапуск, інтернету для спрацювання не потребують.
namespace reminders {
struct Item {
    int id = 0;
    int64_t at = 0;                                 // коли, секунди Unix
    std::string text, repeat;                       // repeat: "", daily, weekdays, weekly
    bool timer = false;
    int rings = 0;                                  // скільки разів уже казали, а поруч нікого
};
void init();
bool due();                                         // дешево: питають у кожному колі розмови
bool take(Item &i, int &late_s);                    // забрати те, що настало; повторюване саме переходить на наступний раз
void again(const Item &i, int minutes);             // поруч нікого не було: сказати ще раз
std::string speech(const Item &i, int late_s);      // що вимовити
std::string tool(const std::string &name, const cJSON *a, bool dry);   // timer | reminder
std::string for_prompt();
std::string json();
bool edit(const cJSON *j);                          // зі сторінки: {"del":id} або {"text","when","repeat"}
int64_t next_time(int64_t at, const std::string &repeat, int64_t now);      // наступний раз після now, за місцевим часом
int64_t parse_when(const std::string &s);           // "2026-12-31 09:00", 0 = не зрозуміло
}
