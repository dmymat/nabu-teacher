#pragma once
#include <functional>
#include <string>
// Цікаві теми обирає людина в налаштуваннях, а предмет розмови в їхніх межах придумує модель: заздалегідь, у тиші,
// або просто під час розмови, якщо запасу немає. Після кожної розмови знаходить нову добірку й наступного разу бере з неї. Готові з прошивки: зразки для неї та відповідь на прохання про щось певне.
namespace topics {
void init();
void save();
std::string start(const std::string &about, bool dry = false);     // план розмови для моделі; порожнє about = щось свіже з обраних галузей
std::string suggest();                              // назва наступної теми, нічого не позначаючи; "" = немає
std::string question(const std::string &title);     // загадка, з якої тема починається
std::string plan();                                 // тема цієї розмови, якщо вона триває
std::string current();
void close();                                       // розмову завершено
void result(bool done, const std::string &note);    // чим скінчилося: із підсумку розмови
void forget(const std::string &about);              // прибрати нотатки й заготовки про це
void forget_all();
std::string for_prompt();
std::string to_json();                              // для вебсторінки
bool refill(const std::function<bool()> &cancel, bool now = false);     // знайти нову добірку, якщо зі старої вже брали; now: просто зараз
}
