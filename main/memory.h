#pragma once
#include "text.h"
#include <string>
#include <vector>
// Локальна памʼять у /data: факти про людину, помилки, підсумки розмов і останні репліки.
struct Turn { std::string role, text; long t; };
namespace memory {
void init();
void add_turn(const std::string &role, const std::string &text);
std::vector<Turn> recent(size_t n, long max_age_s = 6 * 3600);
void add_fact(const std::string &f);
void add_fix(const Fix &f);
void apply_reflection(const std::string &json);     // {"facts":[...],"summary":"..."}
std::string for_prompt();                           // стислий опис для системної підказки
std::string facts_json();
std::string to_json();
bool from_json(const std::string &s);               // редагування з вебсторінки
void forget_all();
void save();
}
