// Розбір стрічки подкасту: випуски з mp3 і чи українською написано. Без ESP-IDF, тестується на ПК.
#pragma once
#include "text.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Episode { std::string title, url, about; int secs = 0; };

inline std::string xml_plain(std::string s) {                    // CDATA, теги й сутності
    for (size_t p; (p = s.find("<![CDATA[")) != std::string::npos;) s.erase(p, 9);
    for (size_t p; (p = s.find("]]>")) != std::string::npos;) s.erase(p, 3);
    static const char *E[][2] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#34;", "\""}, {"&apos;", "'"}, {"&#39;", "'"}, {"&#039;", "'"}, {"&nbsp;", " "}, {"&#160;", " "}, {"&#8217;", "’"}, {"&amp;", "&"}, {"&nbsp;", " "}};
    for (auto &e : E) for (size_t p = 0; (p = s.find(e[0], p)) != std::string::npos; p += strlen(e[1])) s.replace(p, strlen(e[0]), e[1]);
    std::string o;
    bool tag = false, sp = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '<' && i + 1 < s.size() && (isalpha((unsigned char)s[i + 1]) || s[i + 1] == '/')) { tag = true; sp = true; continue; }
        if (tag) { tag = c != '>'; continue; }
        if (isspace((unsigned char)c)) { sp = true; continue; }
        if (sp && !o.empty()) o += ' ';
        sp = false; o += c;
    }
    return o;
}
inline std::string xml_tag(const std::string &x, const char *name) {
    std::string open = std::string("<") + name;
    for (size_t p = 0; (p = x.find(open, p)) != std::string::npos; p += open.size()) {
        char c = p + open.size() < x.size() ? x[p + open.size()] : 0;
        if (c != '>' && !isspace((unsigned char)c)) continue;
        size_t a = x.find('>', p), b = a == std::string::npos ? a : x.find(std::string("</") + name + ">", a);
        return b == std::string::npos ? "" : xml_plain(x.substr(a + 1, b - a - 1));
    }
    return "";
}
inline std::string xml_attr(const std::string &tag, const char *name) {
    size_t p = tag.find(std::string(" ") + name + "=");
    if (p == std::string::npos) return "";
    p += strlen(name) + 2;
    if (p >= tag.size() || (tag[p] != '"' && tag[p] != '\'')) return "";
    size_t e = tag.find(tag[p], p + 1);
    return e == std::string::npos ? "" : xml_plain(tag.substr(p + 1, e - p - 1));
}
inline int podcast_secs(const std::string &s) { int v = 0, part = 0; for (char c : s) { if (isdigit((unsigned char)c)) part = part * 10 + c - '0'; else if (c == ':') { v = (v + part) * 60; part = 0; } else break; } return v + part; }

// Стрічку читаємо не до кінця: обрізаний останній випуск пропускаємо
inline std::vector<Episode> podcast_items(const std::string &x, size_t max = 40) {
    std::vector<Episode> o;
    for (size_t p = 0; o.size() < max && (p = x.find("<item", p)) != std::string::npos;) {
        size_t e = x.find("</item>", p);
        if (e == std::string::npos) break;
        std::string it = x.substr(p, e - p);
        p = e;
        size_t q = it.find("<enclosure");
        if (q == std::string::npos) continue;
        std::string tag = it.substr(q, it.find('>', q) - q), type = xml_attr(tag, "type");
        Episode v;
        v.url = xml_attr(tag, "url");
        if (v.url.rfind("http", 0) || !(type == "audio/mpeg" || type == "audio/mp3" || v.url.find(".mp3") != std::string::npos)) continue;
        v.title = utf8_cut(xml_tag(it, "title"), 200);
        v.about = utf8_cut(xml_tag(it, "description"), 400);
        v.secs = podcast_secs(xml_tag(it, "itunes:duration"));
        o.push_back(v);
    }
    return o;
}
// Мову показує сам текст: у позначці мови стрічки часто пишуть будь-що. >0 українська, <0 російська, 0 не видно
inline int podcast_lang(const std::string &s) {
    int uk = 0, ru = 0;
    auto cnt = [&](const char *l) { int n = 0; for (size_t p = 0; (p = s.find(l, p)) != std::string::npos; p += strlen(l)) n++; return n; };
    for (auto l : {"і", "ї", "є", "ґ", "І", "Ї", "Є", "Ґ"}) uk += cnt(l);
    for (auto l : {"ы", "э", "ё", "ъ", "Ы", "Э", "Ё", "Ъ"}) ru += cnt(l);
    return uk > ru * 3 && uk ? 1 : ru ? -1 : 0;
}
// Розмір мітки ID3 на початку файлу (там буває велика обкладинка): стільки байтів пропускаємо
inline size_t id3_size(const uint8_t *d, size_t n) {
    if (n < 10 || memcmp(d, "ID3", 3)) return 0;
    return 10 + ((d[6] & 127) << 21 | (d[7] & 127) << 14 | (d[8] & 127) << 7 | (d[9] & 127)) + (d[5] & 16 ? 10 : 0);
}
