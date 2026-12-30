// Якість повітря й магнітні бурі простими словами. Без ESP-IDF, тестується на ПК.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

inline std::string air_text(double aqi, double pm25) {           // європейський індекс якості повітря
    const char *w = aqi <= 20 ? "добра" : aqi <= 40 ? "задовільна" : aqi <= 60 ? "помірна" : aqi <= 80 ? "погана" : aqi <= 100 ? "дуже погана" : "вкрай погана";
    return std::string("якість повітря ") + w + ", індекс " + std::to_string((int)std::lround(aqi)) + " (до 40 добре, понад 60 погано), дрібного пилу " +
           std::to_string((int)std::lround(pm25)) + " мкг/м³" + (aqi > 60 ? "; вікна краще зачинити" : "");
}
inline int64_t utc_epoch(int y, int m, int d, int h) {
    y -= m <= 2;
    int64_t era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600;
}
inline const char *kp_word(int k) {
    return k <= 3 ? "спокійно" : k == 4 ? "легке збурення" : k == 5 ? "слабка буря" : k == 6 ? "помірна буря" : k == 7 ? "сильна буря" : k == 8 ? "дуже сильна буря" : "надзвичайна буря";
}
// kp: початок тригодинного проміжку (UTC) і значення; mid[0..3]: місцева північ сьогодні, завтра, післязавтра й наступна
inline std::string storm_text(const std::vector<std::pair<int64_t, double>> &kp, int64_t now, const int64_t mid[4]) {
    static const char *D[] = {"сьогодні", "завтра", "післязавтра"};
    std::string o, storm;
    for (auto &x : kp) if (x.first <= now && now < x.first + 10800) { int k = std::lround(x.second); o = std::string("зараз ") + kp_word(k) + ", Kp " + std::to_string(k); }
    for (int d = 0; d < 3; d++) {
        double m = -1; int64_t at = 0;
        for (auto &x : kp) if (x.first >= mid[d] && x.first < mid[d + 1] && (d || x.first + 10800 > now) && x.second > m) { m = x.second; at = x.first; }
        if (m < 0) continue;
        int k = std::lround(m), h = (at - mid[d]) / 3600;
        o += (o.empty() ? "" : "; ") + std::string(D[d]) + (d ? "" : " далі") + " найбільше Kp " + std::to_string(k) + ", " + kp_word(k);
        if (k >= 5) { o += " близько " + std::to_string(h) + ":00"; storm += (storm.empty() ? "" : ", ") + std::string(D[d]) + " " + kp_word(k) + " близько " + std::to_string(h) + ":00"; }
    }
    return o.empty() ? o : (storm.empty() ? "Найближчими днями бурі не буде. " : "Очікується буря: " + storm + ". ") + "Докладно: " + o;
}
