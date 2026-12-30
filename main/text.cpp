#include "text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string utf8_cut(const std::string &s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

static std::vector<std::string> split(const std::string &s, char c) {
    std::vector<std::string> out;
    size_t p = 0, q;
    while ((q = s.find(c, p)) != std::string::npos) { out.push_back(trim(s.substr(p, q - p))); p = q + 1; }
    out.push_back(trim(s.substr(p)));
    return out;
}

static void drop_block(std::string &s, const char *open, const char *close) {
    size_t a;
    while ((a = s.find(open)) != std::string::npos) {
        size_t b = s.find(close, a);
        s.erase(a, b == std::string::npos ? std::string::npos : b + strlen(close) - a);
    }
}

Reply parse_reply(const std::string &raw) {
    Reply r;
    std::string s = raw, out;
    drop_block(s, "<think>", "</think>");
    size_t p = 0;
    while (p < s.size()) {
        size_t a = s.find("[[", p);
        if (a == std::string::npos) { out += s.substr(p); break; }
        out += s.substr(p, a - p);
        size_t b = s.find("]]", a);
        if (b == std::string::npos) break;            // обрізаний тег у кінці: не вимовляємо
        std::string t = trim(s.substr(a + 2, b - a - 2));
        size_t c = t.find(':');
        std::string k = trim(t.substr(0, c)), v = c == std::string::npos ? "" : trim(t.substr(c + 1));
        if (k == "mood") r.mood = v;
        else if (k == "mem" && !v.empty()) r.memories.push_back(v);
        else if (k == "bye") r.bye = true;
        else if (k == "fix") {
            auto f = split(v, '|');
            if (f.size() >= 2 && !f[0].empty() && !f[1].empty() && lower_uk(f[0]) != lower_uk(f[1]))
                r.fixes.push_back({f[0], f[1], f.size() > 2 ? f[2] : ""});
        }
        p = b + 2;
    }
    r.speech = for_speech(out);
    return r;
}

static uint32_t next_cp(const std::string &s, size_t &i, size_t &len) {
    uint8_t c = s[i];
    len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (i + len > s.size()) { len = 1; return 0xFFFD; }
    uint32_t cp = len == 1 ? c : c & (0xFF >> (len + 1));
    for (size_t k = 1; k < len; k++) cp = cp << 6 | ((uint8_t)s[i + k] & 0x3F);
    return cp;
}

std::string for_speech(const std::string &in) {
    // [текст](посилання) -> текст
    std::string s;
    for (size_t i = 0; i < in.size();) {
        if (in[i] == '[') {
            size_t m = in.find("](", i);
            size_t e = m == std::string::npos ? m : in.find(')', m);
            if (e != std::string::npos && in.find('\n', i) > e) { s += in.substr(i + 1, m - i - 1); i = e + 1; continue; }
        }
        if (in.compare(i, 7, "http://") == 0 || in.compare(i, 8, "https://") == 0) {
            while (i < in.size() && !strchr(" \n\t)", in[i])) i++;
            continue;
        }
        s += in[i++];
    }
    std::string o;
    bool sp = true;
    for (size_t i = 0, len; i < s.size(); i += len) {
        uint32_t cp = next_cp(s, i, len);
        if (cp == 0x3010) { size_t e = s.find("】", i); if (e != std::string::npos) { len = e + 3 - i; continue; } }
        if (cp == '*' || cp == '#' || cp == '`' || cp == '_' || cp == '~' || cp == 0x200D || cp == 0x301) continue;
        if (cp >= 0x1F000 || (cp >= 0x2600 && cp <= 0x27BF) || (cp >= 0xFE00 && cp <= 0xFE0F)) continue;
        if (cp == '\n' || cp == '\r' || cp == '\t' || cp == ' ' || cp == 0xA0) {
            if (cp == '\n' && !o.empty() && o.back() != ' ' && !strchr(".!?:;,", o.back())) o += '.';
            if (!sp && !o.empty()) o += ' ';
            sp = true;
            continue;
        }
        if (cp == '%') { o += sp ? "відсотків" : " відсотків"; sp = false; continue; }
        if (cp == 0xB0) {
            o += " градусів"; sp = false;
            if (i + 2 < s.size() && s[i + 2] == 'C') len += 1;
            continue;
        }
        o += s.substr(i, len);
        sp = false;
    }
    return trim(o);
}

std::vector<std::string> split_sentences(const std::string &s, size_t max) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&] { std::string t = trim(cur); if (!t.empty()) out.push_back(t); cur.clear(); };
    for (size_t i = 0, len; i < s.size(); i += len) {
        uint32_t cp = next_cp(s, i, len);
        cur += s.substr(i, len);
        bool end = cp == '.' || cp == '!' || cp == '?' || cp == 0x2026;
        bool gap = i + len >= s.size() || s[i + len] == ' ';
        // дуже короткі шматки («Так.») приклеюємо до наступного речення: менше запитів, природніша інтонація
        if (end && gap && cur.size() >= 40) flush();
        else if (cur.size() >= max) {
            size_t p = cur.rfind(", ");
            if (p == std::string::npos || p < max / 3) p = cur.rfind(' ');
            if (p == std::string::npos || p < max / 3) { flush(); continue; }
            std::string rest = cur.substr(p + 1);
            cur.resize(p + 1);
            flush();
            cur = rest;
        }
    }
    flush();
    return out;
}

std::string xml_escape(const std::string &s) {
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;";
        else if (c == '"') o += "&quot;"; else if (c == '\'') o += "&apos;"; else o += c;
    }
    return o;
}

std::string url_encode(const std::string &s) {
    std::string o;
    char b[4];
    for (uint8_t c : s) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || strchr("-_.~", c) != nullptr) {
            if (c) o += (char)c;
        } else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
    }
    return o;
}

std::string lower_uk(const std::string &s) {
    std::string o;
    for (size_t i = 0, len; i < s.size(); i += len) {
        uint32_t cp = next_cp(s, i, len);
        if (cp >= 'A' && cp <= 'Z') cp += 32;
        else if (cp >= 0x410 && cp <= 0x42F) cp += 32;
        else if (cp >= 0x400 && cp <= 0x40F) cp += 80;
        else if (cp == 0x490) cp = 0x491;
        else { o += s.substr(i, len); continue; }
        if (cp < 0x80) o += (char)cp;
        else { o += (char)(0xC0 | cp >> 6); o += (char)(0x80 | (cp & 0x3F)); }
    }
    return o;
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string b64_encode(const uint8_t *d, size_t n) {
    std::string o;
    o.reserve((n + 2) / 3 * 4);
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        o += B64[v >> 18]; o += B64[v >> 12 & 63];
        o += i + 1 < n ? B64[v >> 6 & 63] : '=';
        o += i + 2 < n ? B64[v & 63] : '=';
    }
    return o;
}
std::vector<uint8_t> b64_decode(const char *s, size_t n) {
    int8_t t[256];
    memset(t, -1, sizeof t);
    for (int i = 0; i < 64; i++) t[(uint8_t)B64[i]] = i;
    std::vector<uint8_t> o;
    o.reserve(n * 3 / 4);
    uint32_t v = 0; int bits = 0;
    for (size_t i = 0; i < n; i++) {
        int8_t x = t[(uint8_t)s[i]];
        if (x < 0) continue;
        v = v << 6 | x; bits += 6;
        if (bits >= 8) { bits -= 8; o.push_back(v >> bits & 0xFF); }
    }
    return o;
}

static std::string bare(const std::string &heard) {       // лише літери, цифри, апострофи й пробіли
    std::string l = lower_uk(heard), o;
    for (size_t i = 0, len; i < l.size(); i += len) {
        uint32_t cp = next_cp(l, i, len);
        bool keep = cp == '\'' || (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 0x430 && cp <= 0x491);
        if (keep) o += l.substr(i, len);
        else if (!o.empty() && o.back() != ' ') o += ' ';
    }
    return trim(o);
}

bool is_stop_phrase(const std::string &heard) {
    static const char *P[] = {"стоп", "досить", "зупинись", "замовкни", "помовч", "тихо", "до побачення", "бувай",
                              "па па", "на добраніч", "добраніч", "все дякую", "дякую все", "дякую досить",
                              "стоп дякую", "дякую до побачення", "дякую бувай"};
    std::string b = bare(heard);
    for (auto p : P) if (b == p) return true;
    return false;
}

bool is_noise_transcript(const std::string &heard) {
    std::string b = bare(heard);
    if (b.empty()) return true;
    static const char *EXACT[] = {"дякую за перегляд", "дякую за увагу", "дякуємо за перегляд", "продовження слідує",
                                  "thank you", "thanks for watching", "you", "до зустрічі у наступному відео"};
    for (auto p : EXACT) if (b == p) return true;
    static const char *PART[] = {"субтитри", "субтитры", "редактор субтитр", "підписуйтесь на канал", "amara org",
                                 "ну получається я вчора був на роботі"};
    for (auto p : PART) if (b.find(p) != std::string::npos && b.size() < 120) return true;
    return false;
}

int version_cmp(const std::string &a, const std::string &b) {
    const char *p = a.c_str(), *q = b.c_str();
    if (*p == 'v') p++;
    if (*q == 'v') q++;
    for (int i = 0; i < 3; i++) {
        long x = strtol(p, (char **)&p, 10), y = strtol(q, (char **)&q, 10);
        if (x != y) return x < y ? -1 : 1;
        if (*p == '.') p++;
        if (*q == '.') q++;
    }
    return 0;
}

std::vector<int16_t> resample(const int16_t *in, size_t n, int from, int to) {
    std::vector<int16_t> out;
    if (!n || from <= 0) return out;
    if (from == to) return std::vector<int16_t>(in, in + n);
    size_t m = (uint64_t)n * to / from;
    out.resize(m);
    // Усереднення по вікну перед прорідженням гасить дзеркальні частоти (24 -> 16 кГц)
    for (size_t i = 0; i < m; i++) {
        uint64_t pos = (uint64_t)i * from * 256 / to;
        size_t k = pos >> 8; int f = pos & 255;
        int a = in[k], b = in[k + 1 < n ? k + 1 : k];
        if (from > to) {
            int z = in[k ? k - 1 : 0], c = in[k + 2 < n ? k + 2 : n - 1];
            int a2 = (z + 6 * a + b) / 8, b2 = (a + 6 * b + c) / 8;
            a = a2; b = b2;
        }
        out[i] = a + (b - a) * f / 256;
    }
    return out;
}

bool hour_in(int h, int from, int to) { return from == to || (from < to ? h >= from && h < to : h >= from || h < to); }

std::vector<std::string> speech_chunks(const std::string &s) {
    std::vector<std::string> o;
    for (auto &x : split_sentences(s)) {
        if (o.size() >= 2 && o.back().size() + x.size() < 900) o.back() += " " + x;
        else if (o.size() == 1 && o[0].size() < 60) o[0] += " " + x;      // «Так!» саме по собі не варте запиту
        else o.push_back(x);
    }
    return o;
}

// Вихід k лежить у точці 1.5k входу: дві фази фільтра (ціла й половинна), зріз 7,2 кГц
void Down24to16::push(const int16_t *in, size_t n, std::vector<int16_t> &out) {
    static float c[2][32];
    static bool ready;
    if (!ready) {
        for (int f = 0; f < 2; f++) {
            float sum = 0;
            for (int i = 0; i < 32; i++) {
                float x = i - 15.5f + (f ? -0.25f : 0.25f), w = 0.5f + 0.5f * cosf((float)M_PI * x / 16.5f), a = 2 * (float)M_PI * 0.3f * x;
                sum += c[f][i] = w * (fabsf(a) < 1e-4f ? 1 : sinf(a) / a);
            }
            for (auto &v : c[f]) v /= sum;
        }
        ready = true;
    }
    for (size_t i = 0; i < n; i++) {
        h_[p_++ & 31] = in[i];
        // з кожних трьох вхідних відліків виходять два: після першого (фаза 0) і після другого (фаза 1)
        if (phase_ < 2) {
            float s = 0;
            for (int k = 0; k < 32; k++) s += c[phase_][k] * h_[(p_ + k) & 31];
            out.push_back((int16_t)std::clamp(lrintf(s), -32768L, 32767L));
        }
        phase_ = (phase_ + 1) % 3;
    }
}

// ------------------------------------------------------------------ слова й основи
static uint32_t next_cp(const std::string &s, size_t &i) {
    uint8_t c = s[i++];
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    uint32_t v = c & (0x3F >> n);
    while (n-- && i < s.size()) v = v << 6 | (s[i++] & 0x3F);
    return v;
}
static size_t letters(const std::string &w) { size_t n = 0; for (uint8_t c : w) n += (c & 0xC0) != 0x80; return n; }
std::vector<std::string> words_of(const std::string &s0) {
    std::string s = lower_uk(s0), cur;
    std::vector<std::string> o;
    for (size_t i = 0; i < s.size();) {
        size_t b = i;
        uint32_t c = next_cp(s, i);
        if (c == '\'' || c == 0x2BC || c == 0x2019 || c == 0x301) continue;      // апострофи й наголос
        if ((c < 0x80 && isalnum((int)c)) || (c >= 0xC0 && c < 0x250) || (c >= 0x400 && c < 0x530)) cur.append(s, b, i - b);
        else if (!cur.empty()) { o.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) o.push_back(cur);
    return o;
}
std::string stem_uk(const std::string &w) {
    size_t n = letters(w), keep = n;
    static const std::string V = "аеиіоуєїюяйь";
    if (n == 4 && V.find(w.substr(w.size() - 2)) != std::string::npos) keep = 3;
    else if (n > 4) keep = std::max<size_t>(4, n / 2 + 1);
    size_t i = 0;
    while (keep-- && i < w.size()) next_cp(w, i);
    return w.substr(0, i);
}
static std::vector<std::string> weighty(const std::string &s) {
    static const char *SKIP[] = {"про", "для", "моя", "мій", "моє", "мою", "мої", "його", "що", "щось", "як", "це", "цю", "цей", "ця", "все", "усе", "при", "над", "під",
                                 "той", "тема", "тему", "теми", "людина", "людини", "людину", "мене", "мені", "тебе", "дуже", "коли", "або", "але", "був", "була", "було", "вона", "він", "вони"};
    std::vector<std::string> o;
    for (auto &w : words_of(s)) {
        if (letters(w) < 3 || std::find_if(std::begin(SKIP), std::end(SKIP), [&](auto x) { return w == x; }) != std::end(SKIP)) continue;
        o.push_back(stem_uk(w));
    }
    return o;
}
static bool has_stem(const std::vector<std::string> &words, const std::string &st) {
    return std::any_of(words.begin(), words.end(), [&](auto &w) { return w.rfind(st, 0) == 0; });
}
bool mentions(const std::string &text, const std::string &phrase) {
    auto want = weighty(phrase);
    if (want.empty()) return false;
    auto have = words_of(text);
    return std::all_of(want.begin(), want.end(), [&](auto &w) { return has_stem(have, w); });
}
bool similar(const std::string &a, const std::string &b) {
    auto x = weighty(a), y = weighty(b);
    if (x.empty() || y.empty()) return lower_uk(trim(a)) == lower_uk(trim(b));
    auto wa = words_of(a), wb = words_of(b);
    size_t p = std::count_if(x.begin(), x.end(), [&](auto &w) { return has_stem(wb, w); }), q = std::count_if(y.begin(), y.end(), [&](auto &w) { return has_stem(wa, w); });
    return p * 4 >= x.size() * 3 && q * 4 >= y.size() * 3;
}
bool is_rude(const std::string &s) {
    static const char *PRE[] = {"хуй", "хуя", "хує", "хуї", "хую", "хуи", "хуе", "наху", "поху", "охує", "охуе", "пизд", "пізд", "єба", "еба", "їба", "йоб", "ёб", "заєб", "заеб", "виєб", "доєб",
                                "бляд", "блят", "мудак", "мудил", "залуп", "гандон", "підор", "пидор", "підар", "пидар"};
    static const char *ALL[] = {"бля", "сука", "суки", "суку"};
    for (auto &w : words_of(s)) {
        for (auto p : PRE) if (w.rfind(p, 0) == 0) return true;
        for (auto p : ALL) if (w == p) return true;
    }
    return false;
}
int volume_step(int v, const std::string &how) {                    // однакові на слух кроки: множимо, а не додаємо
    float k = how == "louder" ? 1.35f : how == "much_louder" ? 1.9f : how == "quieter" ? 1 / 1.35f : how == "much_quieter" ? 1 / 1.9f : 1;
    int n = (int)(v * k + .5f);
    if (k > 1) n = std::max(n, v + 4); else if (k < 1) n = std::min(n, v - 4);
    return std::min(100, std::max(5, n));
}
std::vector<std::string> wiki_facts(const std::string &w0) {
    auto cut = [](std::string s, const char *a, const char *b) {
        for (size_t i; (i = s.find(a)) != std::string::npos;) { size_t e = s.find(b, i); s.erase(i, e == std::string::npos ? std::string::npos : e - i + strlen(b)); }
        return s;
    };
    std::vector<std::string> o;
    std::string w = cut(w0, "<!--", "-->") + "\n", line;
    for (char c : w) {
        if (c != '\n') { line += c; continue; }
        std::string s;
        s.swap(line);
        if (s.empty() || s[0] != '*' || s.find("[[Файл:") != std::string::npos || s.find("[[File:") != std::string::npos) continue;
        s = cut(cut(cut(s.substr(1), "<small", "</small>"), "<ref", "</ref>"), "{{", "}}");
        s = cut(s, "<", ">");
        for (size_t i; (i = s.find("[[")) != std::string::npos;) {
            size_t e = s.find("]]", i);
            if (e == std::string::npos) { s.erase(i, 2); break; }
            std::string in = s.substr(i + 2, e - i - 2);
            size_t bar = in.rfind('|');
            s.replace(i, e - i + 2, bar == std::string::npos ? in : in.substr(bar + 1));
        }
        for (size_t i; (i = s.find("''")) != std::string::npos;) { size_t e = i; while (e < s.size() && s[e] == '\'') e++; s.erase(i, e - i); }
        for (size_t i; (i = s.find("&nbsp;")) != std::string::npos;) s.replace(i, 6, " ");
        s = trim(s);
        while (s[0] == '*' || s[0] == ' ') s.erase(0, 1);
        for (size_t i; (i = s.find("  ")) != std::string::npos;) s.erase(i, 1);
        if (letters(s) >= 25 && s.size() < 500) o.push_back(s);
    }
    return o;
}

bool is_grim(const std::string &s) {
    for (auto w : {"війна", "воєнний", "військо", "військовий", "фронт", "ракета", "обстріл", "полонений", "смерть", "помер", "померла", "загибель", "загинути", "загинув", "загинула", "убити", "вбивство",
                   "хвороба", "рак", "деменція", "терор", "голодомор", "росія", "російський", "суд", "прокурор"}) if (mentions(s, w)) return true;
    return false;
}
static std::string xml_text(std::string s) {
    for (size_t i; (i = s.find("<![CDATA[")) != std::string::npos;) s.erase(i, 9);
    for (size_t i; (i = s.find("]]>")) != std::string::npos;) s.erase(i, 3);
    static const char *E[][2] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&#039;", "'"}, {"&apos;", "'"}, {"&nbsp;", " "}, {"&laquo;", "«"}, {"&raquo;", "»"}, {"&mdash;", "-"}, {"&ndash;", "-"}, {"&amp;", "&"}};
    for (auto &e : E) for (size_t i = 0; (i = s.find(e[0], i)) != std::string::npos; i += strlen(e[1])) s.replace(i, strlen(e[0]), e[1]);
    std::string o;
    bool tag = false;
    for (char c : s) {
        if (c == '<') tag = true;
        else if (c == '>' && tag) { tag = false; c = ' '; }
        if (tag) continue;
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c != ' ' || (!o.empty() && o.back() != ' ')) o += c;
    }
    return trim(o);
}
std::vector<std::pair<std::string, std::string>> rss_items(const std::string &x, size_t max) {
    std::vector<std::pair<std::string, std::string>> o;
    for (size_t p = 0; o.size() < max && (p = x.find("<item>", p)) != std::string::npos;) {
        size_t e = std::min(x.find("</item>", p), x.size());
        auto get = [&](const char *open, const char *close) -> std::string {
            size_t a = x.find(open, p);
            if (a >= e || (a = x.find('>', a)) >= e) return "";
            size_t b = x.find(close, ++a);
            return b >= e ? "" : xml_text(x.substr(a, std::min<size_t>(b - a, 3000)));
        };
        std::string t = get("<title>", "</title>"), d = get("<media:description", "</media:description>");
        if (d.empty()) d = get("<description>", "</description>");
        if (!t.empty()) o.push_back({utf8_cut(t, 300), d.rfind(t, 0) == 0 && d.size() < t.size() + 4 ? "" : utf8_cut(d, 500)});
        p = e;
    }
    return o;
}
