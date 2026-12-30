#pragma once
// Коли оголошувати тривогу й відбій за двома джерелами. Без залежностей, перевіряється на ПК.
// Початок: досить одного джерела. Відбій: лише за словом основного (0); запасне (1) вирішує, коли основне мовчить.
struct AlarmLogic {
    static constexpr double FRESH = 180, GRACE = 600;
    int v[2] = {-1, -1};                                         // -1 ще не знаємо
    double seen[2] = {-1e9, -1e9}, start = 0;
    bool on = false, confirmed[2] = {false, false};
    bool known(double t) const { return t - seen[0] < FRESH || t - seen[1] < FRESH; }
    int update(int i, bool active, double t) {                   // 1 = почалася, -1 = відбій, 0 = без змін
        bool rise = active && v[i] != 1;
        v[i] = active; seen[i] = t;
        if (active) {
            if (on) { confirmed[i] = true; return 0; }
            if (!rise) return 0;                                 // джерело застрягло на старій тривозі
            on = true; start = t; confirmed[i] = true; confirmed[1 - i] = false;
            return 1;
        }
        if (!on) return 0;
        bool other = v[1 - i] == 1 && t - seen[1 - i] < FRESH, late = t - start > GRACE;
        if (i == 1 && t - seen[0] < FRESH) return 0;
        if (!confirmed[i] && other && !late) return 0;           // це джерело ще не наздогнало
        if (!confirmed[i] && !late) return 0;
        on = false; confirmed[0] = confirmed[1] = false;
        return -1;
    }
};
