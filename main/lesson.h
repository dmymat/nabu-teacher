// Картка помилки й інтервальне повторення. Без залежностей, тестується на ПК (tests/run.sh).
#pragma once
#include "text.h"
#include <algorithm>

struct Card {
    Fix f;
    int n = 1;                  // скільки разів помилилися
    long t = 0;                 // коли востаннє
    int box = 0;                // 0 = щойно помилилися … 5 = вивчено
    long due = 0, good = 0;     // коли повторити; коли востаннє вжили правильно
};
namespace lesson {
static const int LEARNED = 5;
static const long DAY = 86400, GAP = 6 * 3600;
inline long wait(int box) { static const long D[] = {0, 1, 3, 7, 16, 35}; return D[std::clamp(box, 0, LEARNED)] * DAY; }
// Знову помилилися. since = початок розмови: та сама помилка двічі за розмову рахується раз
inline void miss(Card &c, long now, long since) { if (!since || c.t < since) c.n++; c.t = now; c.box = 0; c.due = now; }
// Вжили правильно. Кілька разів поспіль за одну розмову не просувають далі, ніж на один крок
inline bool right(Card &c, long now) {
    if (c.good && now - c.good < GAP) return false;
    c.good = now; c.box = std::min(c.box + 1, LEARNED); c.due = now + wait(c.box);
    return true;
}
inline bool due(const Card &c, long now) { return c.box < LEARNED ? c.due <= now : c.due + 60 * DAY <= now; }
// Чи про ту саму форму йдеться: модель могла додати слово чи розділовий знак
inline bool same(const std::string &a, const std::string &b) {
    std::string x = lower_uk(trim(a)), y = lower_uk(trim(b));
    while (!x.empty() && ispunct((unsigned char)x.back())) x.pop_back();
    while (!y.empty() && ispunct((unsigned char)y.back())) y.pop_back();
    if (x.empty() || y.empty()) return false;
    if (x == y) return true;
    if (std::min(x.size(), y.size()) < 8) return false;         // коротке слово може бути частиною іншого
    return (" " + x + " ").find(" " + y + " ") != std::string::npos || (" " + y + " ").find(" " + x + " ") != std::string::npos;
}
}
