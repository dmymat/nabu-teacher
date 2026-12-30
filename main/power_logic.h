#pragma once
#include <cstdio>
#include <string>
// Графік відключень: 24 години з позначками ДТЕК -> 48 пів годин. Без залежностей, перевіряється на ПК.
struct PowerDay {
    char s[48];                                                  // 0 світло є, 1 можливо вимкнуть, 2 немає
    bool ok = false;
    void hour(int h, const std::string &v) {                     // h: 0..23
        char a = 0, b = 0;
        if (v == "no") a = b = 2; else if (v == "maybe") a = b = 1;
        else if (v == "first") a = 2; else if (v == "second") b = 2;
        else if (v == "mfirst") a = 1; else if (v == "msecond") b = 1;
        s[h * 2] = a; s[h * 2 + 1] = b;
    }
    static std::string hm(int i) { char b[8]; snprintf(b, sizeof b, "%02d:%02d", i / 2 % 100, i % 2 * 30); return b; }
    std::string list(char kind) const {
        std::string o;
        for (int i = 0; i < 48;) {
            if (s[i] != kind) { i++; continue; }
            int e = i;
            while (e < 48 && s[e] == kind) e++;
            o += (o.empty() ? "" : ", ") + hm(i) + "–" + hm(e);
            i = e;
        }
        return o;
    }
    std::string text() const {
        if (!ok) return "графіка ще немає";
        std::string off = list(2), may = list(1);
        if (off.empty() && may.empty()) return "відключень не заплановано";
        return (off.empty() ? "" : "без світла " + off) + (may.empty() ? "" : (off.empty() ? "" : "; ") + std::string("можливо без світла ") + may);
    }
    std::string now(int minute) const {                          // що зараз за графіком і коли зміниться
        if (!ok) return "";
        int i = minute / 30, e = i;
        while (e < 48 && s[e] == s[i]) e++;
        std::string o = s[i] == 2 ? "зараз за графіком світла немає" : s[i] == 1 ? "зараз світла може не бути" : "зараз за графіком світло є";
        if (e < 48) o += (s[i] == 2 ? ", увімкнуть о " : ", зміниться о ") + hm(e);
        return o;
    }
};
