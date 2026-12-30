// Що з журналу можна показати всім: репозиторій публічний. Лишаємо технічне, особисте прибираємо. Тестується на ПК.
#pragma once
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

inline std::string log_scrub(const std::string &line, const std::vector<std::string> &secret) {
    std::string s = line, o;
    for (auto &x : secret) if (x.size() > 2) for (size_t p = 0; (p = s.find(x, p)) != std::string::npos; p += 3) s.replace(p, x.size(), "***");
    for (size_t p = 0; (p = s.find("«", p)) != std::string::npos; p += 7) {        // у лапках бувають слова людини й назви
        size_t e = s.find("»", p);
        s.replace(p + 2, (e == std::string::npos ? s.size() : e) - p - 2, "…");
    }
    for (size_t i = 0; i < s.size();) {
        if (isspace((unsigned char)s[i])) { o += s[i++]; continue; }
        size_t e = i;
        while (e < s.size() && !isspace((unsigned char)s[e])) e++;
        std::string w = s.substr(i, e - i), r;
        i = e;
        if (w.find('@') != std::string::npos) { o += "***"; continue; }            // пошта
        if (size_t u = w.find("://"), q = w.find('?'); u != std::string::npos && q != std::string::npos) w = w.substr(0, q);   // у параметрах координати, місто, пошук
        for (size_t a = 0; a < w.size();) {                                       // адреси, MAC і все, що схоже на ключ
            if (!isalnum((unsigned char)w[a])) { r += w[a++]; continue; }
            size_t b = a, dots = 0, cols = 0, dig = 0, hex = 0;
            while (b < w.size() && (isalnum((unsigned char)w[b]) || strchr("_-.:", w[b]))) { dots += w[b] == '.'; cols += w[b] == ':'; dig += !!isdigit((unsigned char)w[b]); hex += !!isxdigit((unsigned char)w[b]); b++; }
            std::string t = w.substr(a, b - a);
            size_t run = 0, longest = 0, d = 0;
            bool key = false;
            for (char c : t) { if (isalnum((unsigned char)c) || c == '_' || c == '-') { run++; d += !!isdigit((unsigned char)c); if (run >= 20 && d > 2) key = true; } else run = d = 0; longest = std::max(longest, run); }
            bool ip = dots >= 3 && dig + dots + cols >= t.size() - 1 && dig >= 4, mac = cols >= 5 && hex + cols >= t.size() - 1;
            r += ip ? "x.x.x.x" : mac ? "xx:xx" : key || longest > 60 ? "***" : t;
            a = b;
        }
        o += r;
    }
    return o;
}
// Лише попередження й помилки, без джерел, де буває зміст розмов; однакові підряд згортаємо
inline std::string log_public(const std::string &raw, const std::vector<std::string> &secret) {
    std::string o, prev;
    int same = 0;
    auto flush = [&] { if (same) o += "  … ще " + std::to_string(same) + " разів\n"; same = 0; };
    for (size_t p = 0; p < raw.size();) {
        size_t e = std::min(raw.find('\n', p), raw.size());
        std::string l = raw.substr(p, e - p);
        p = e + 1;
        if (l.size() < 6 || !strchr("EWN", l[0]) || l[1] != ' ' || l[2] != '(') continue;       // N: наші власні технічні нотатки
        size_t c = l.find(") ");
        if (c == std::string::npos) continue;
        std::string body = l.substr(c + 2), tag = body.substr(0, body.find(':'));
        if (tag == "topics" || tag == "memory" || tag == "skills" || tag == "podcast" || tag == "wifi") continue;
        body = log_scrub(body, secret);
        if (body == prev) { same++; continue; }
        flush();
        prev = body;
        o += l.substr(0, c + 2) + body + "\n";
    }
    flush();
    return o;
}
