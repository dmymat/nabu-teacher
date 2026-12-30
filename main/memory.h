#pragma once
#include "text.h"
#include <string>
#include <vector>
// Локальна памʼять у /data: факти про людину, помилки, підсумки розмов і останні репліки.
struct Turn { std::string role, text; long t; };
namespace memory {
void init();
bool add_turn(const std::string &role, const std::string &text);         // false = попросили забути, не зберігаємо
std::vector<Turn> recent(size_t n, long max_age_s = 6 * 3600);
bool add_fact(const std::string &f, int weight = 2, int days = 0);       // weight: 3 головне, 2 корисне; days: коли втратить сенс (0 = ніколи)
void add_fix(const Fix &f);                         // помилка стає карткою для повторення
bool practice(const std::string &right, bool ok);   // людина спробувала вжити форму; false = такої картки немає
void lesson_begin();                                // від цієї миті та сама помилка рахується раз
void apply_reflection(const std::string &json);     // {"remember","update","drop","summary","mistakes","practiced","next","title","points","story"}
std::string for_prompt();                           // стислий опис для системної підказки
std::string facts_json();
std::string recall(const std::string &about);       // що памʼятаємо про минулі розмови; порожнє about = останні
std::string story_text();                           // спільна історія: стислий підсумок усіх розмов
size_t unseen();                                    // репліки, з яких ще не зроблено висновків; переживає перезапуск
void mark_seen();
std::string to_json();
bool from_json(const std::string &s);               // редагування з вебсторінки
std::string forget(const std::vector<std::string> &about);               // стерти все, де про це йдеться, і не записувати знову в цій розмові
std::string forget_last();                          // щойно сказане
void forget_all();
void save();
}
