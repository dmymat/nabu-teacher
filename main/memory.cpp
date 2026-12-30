#include "memory.h"
#include "config.h"
#include "lesson.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <mutex>

struct Sum { std::string text; long t; std::string next; int secs = 0, miss = 0, ok = 0; std::string title; std::vector<std::string> points; };     // points: на чому зупинилися, конкретно
static std::recursive_mutex mx;
struct Fact { int id; std::string s; int p; long t, x; };         // p: 3 головне про людину, 2 корисне; x: коли втратить сенс
static std::vector<Fact> facts;
static std::vector<std::string> hushed;                     // про що попросили забути: до кінця розмови не записуємо знову
static int skip_turns;
static std::vector<Card> fixes;
static long since;                                          // початок уроку
static int n_miss, n_ok;
static std::vector<Sum> sums;
static std::vector<Turn> turns;
static std::string story;                                   // спільна історія всіх розмов, оновлюється після кожної
static long seen;                                           // до якої репліки висновки вже зроблено
static bool dirty;
static const char *PATH = "/data/memory.json";

static std::string today(long t) {
    tm x; time_t q = t; localtime_r(&q, &x);
    char b[16]; strftime(b, sizeof b, "%d.%m.%Y", &x);
    return b;
}
static std::string ago(long t, long now) {
    tm a, b; time_t p = t, q = now; localtime_r(&p, &a); localtime_r(&q, &b);
    char h[16]; strftime(h, sizeof h, "%H:%M", &a);
    int d = (int)std::lround((double)(mktime(&b) - b.tm_hour * 3600 - b.tm_min * 60 - b.tm_sec - (mktime(&a) - a.tm_hour * 3600 - a.tm_min * 60 - a.tm_sec)) / 86400);
    return d <= 0 ? "сьогодні о " + std::string(h) : d == 1 ? "вчора о " + std::string(h) : d < 7 ? std::to_string(d) + " дн. тому, " + today(t) : today(t);
}
static std::string without(const std::string &s, const std::function<bool(const std::string &)> &bad) {      // текст без речень про це
    std::string o, cur;
    for (size_t i = 0; i < s.size(); i++) {
        cur += s[i];
        if (i + 1 < s.size() && !(strchr(".!?", s[i]) && s[i + 1] == ' ')) continue;
        if (cur = trim(cur); !cur.empty() && !bad(cur)) o += (o.empty() ? "" : " ") + cur;
        cur.clear();
    }
    return o;
}
static long num(const cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? (long)v->valuedouble : 0; }
static bool hush(const std::string &s) { return std::any_of(hushed.begin(), hushed.end(), [&](auto &h) { return mentions(s, h); }); }
static bool closed(const std::string &s) { for (auto &c : cfg::list("closed_topics")) if (mentions(s, c)) return true; return false; }
static int new_id() { int m = 0; for (auto &f : facts) m = std::max(m, f.id); return m + 1; }
static void trim_all() {
    long now = time(nullptr);
    if (now > 1700000000) std::erase_if(facts, [&](auto &f) { return f.x && f.x < now; });
    while (facts.size() > 50) facts.erase(std::min_element(facts.begin(), facts.end(), [](auto &a, auto &b) { return a.p != b.p ? a.p < b.p : a.t < b.t; }));
    if (sums.size() > 60) sums.erase(sums.begin(), sums.end() - 60);
    if (turns.size() > 120) turns.erase(turns.begin(), turns.end() - 120);
    if (fixes.size() > 80) {                                    // спершу забуваємо вивчене, потім давні разові помилки
        std::stable_sort(fixes.begin(), fixes.end(), [](auto &a, auto &b) {
            bool x = a.box < lesson::LEARNED, y = b.box < lesson::LEARNED;
            return x != y ? x : a.n != b.n ? a.n > b.n : a.t > b.t; });
        fixes.resize(80);
    }
}

static std::vector<std::string> strings(const cJSON *o, const char *k) {
    std::vector<std::string> r;
    cJSON *it;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(o, k)) if (cJSON_IsString(it) && !trim(it->valuestring).empty()) r.push_back(trim(it->valuestring));
    return r;
}

namespace memory {
bool from_json(const std::string &s) {
    JsonPtr j(cJSON_Parse(s.c_str()));
    if (!cJSON_IsObject(j.p)) return false;
    std::lock_guard<std::recursive_mutex> l(mx);
    cJSON *it;
    if (cJSON *a = cJSON_GetObjectItem(j, "facts")) {
        facts.clear();
        cJSON_ArrayForEach(it, a) {
            std::string t = trim(cJSON_IsString(it) ? it->valuestring : jstr(it, "s"));       // до 0.4 факт був просто рядком
            if (t.empty()) continue;
            int id = num(it, "i"), p = num(it, "p");
            if (id <= 0 || std::any_of(facts.begin(), facts.end(), [&](auto &f) { return f.id == id; })) id = new_id();
            facts.push_back({id, utf8_cut(t, 300), p ? std::clamp(p, 1, 3) : 2, num(it, "t"), num(it, "x")});
        }
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "fixes")) {
        fixes.clear();
        cJSON_ArrayForEach(it, a) {
            Card c;
            c.f = {jstr(it, "w"), jstr(it, "r"), jstr(it, "y")};
            c.n = std::max(1L, num(it, "n")); c.t = num(it, "t"); c.box = num(it, "b"); c.due = num(it, "d"); c.good = num(it, "g");
            fixes.push_back(c);
        }
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "sums")) {
        sums.clear();
        cJSON_ArrayForEach(it, a) sums.push_back({jstr(it, "s"), num(it, "t"), jstr(it, "n"), (int)num(it, "d"), (int)num(it, "m"), (int)num(it, "k"), jstr(it, "a"), strings(it, "p")});
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "turns")) {
        turns.clear();
        cJSON_ArrayForEach(it, a) { cJSON *t = cJSON_GetObjectItem(it, "t"); turns.push_back({jstr(it, "r"), jstr(it, "s"), t ? (long)t->valuedouble : 0}); }
    }
    if (cJSON *s = cJSON_GetObjectItem(j, "story"); cJSON_IsString(s)) story = utf8_cut(trim(s->valuestring), 1600);
    if (cJSON_GetObjectItem(j, "seen")) seen = num(j, "seen");
    trim_all();
    dirty = true;
    return true;
}
std::string to_json() {
    std::lock_guard<std::recursive_mutex> l(mx);
    JsonPtr j(cJSON_CreateObject());
    cJSON *a = cJSON_AddArrayToObject(j, "facts");
    for (auto &f : facts) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "i", f.id); cJSON_AddStringToObject(o, "s", f.s.c_str()); cJSON_AddNumberToObject(o, "p", f.p);
        cJSON_AddNumberToObject(o, "t", f.t); cJSON_AddNumberToObject(o, "x", f.x);
        cJSON_AddItemToArray(a, o);
    }
    a = cJSON_AddArrayToObject(j, "fixes");
    for (auto &f : fixes) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "w", f.f.wrong.c_str()); cJSON_AddStringToObject(o, "r", f.f.right.c_str());
        cJSON_AddStringToObject(o, "y", f.f.why.c_str()); cJSON_AddNumberToObject(o, "n", f.n); cJSON_AddNumberToObject(o, "t", f.t);
        cJSON_AddNumberToObject(o, "b", f.box); cJSON_AddNumberToObject(o, "d", f.due); cJSON_AddNumberToObject(o, "g", f.good);
        cJSON_AddItemToArray(a, o);
    }
    a = cJSON_AddArrayToObject(j, "sums");
    for (auto &x : sums) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "s", x.text.c_str()); cJSON_AddNumberToObject(o, "t", x.t);
        cJSON_AddStringToObject(o, "n", x.next.c_str()); cJSON_AddNumberToObject(o, "d", x.secs);
        cJSON_AddNumberToObject(o, "m", x.miss); cJSON_AddNumberToObject(o, "k", x.ok);
        cJSON_AddStringToObject(o, "a", x.title.c_str());
        cJSON *p = cJSON_AddArrayToObject(o, "p");
        for (auto &y : x.points) cJSON_AddItemToArray(p, cJSON_CreateString(y.c_str()));
        cJSON_AddItemToArray(a, o);
    }
    a = cJSON_AddArrayToObject(j, "turns");
    for (auto &x : turns) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "r", x.role.c_str()); cJSON_AddStringToObject(o, "s", x.text.c_str());
        cJSON_AddNumberToObject(o, "t", x.t); cJSON_AddItemToArray(a, o);
    }
    cJSON_AddStringToObject(j, "story", story.c_str()); cJSON_AddNumberToObject(j, "seen", seen);
    return json_print(j);
}
void init() {
    seen = -1;
    from_json(file_read(PATH));
    if (seen < 0) seen = turns.empty() ? 0 : turns.back().t;     // памʼять старої версії: давнє не перечитуємо
    dirty = false;
}
size_t unseen() { std::lock_guard<std::recursive_mutex> l(mx); return std::count_if(turns.begin(), turns.end(), [](auto &t) { return t.t > seen; }); }
void mark_seen() { std::lock_guard<std::recursive_mutex> l(mx); if (!turns.empty()) seen = std::max(seen, turns.back().t); dirty = true; }
std::string story_text() { std::lock_guard<std::recursive_mutex> l(mx); return story; }
void save() {
    static std::mutex wr;
    std::lock_guard<std::mutex> w(wr);
    std::string s;
    {
        std::lock_guard<std::recursive_mutex> l(mx);
        if (!dirty) return;
        dirty = false;
        s = to_json();
    }
    file_write(PATH, s);
}
bool add_turn(const std::string &role, const std::string &text) {
    std::lock_guard<std::recursive_mutex> l(mx);
    if (skip_turns > 0) { skip_turns--; return false; }
    if (hush(text)) return false;
    turns.push_back({role, utf8_cut(text, 1500), (long)time(nullptr)});
    trim_all();
    return dirty = true;
}
std::vector<Turn> recent(size_t n, long age) {
    std::lock_guard<std::recursive_mutex> l(mx);
    std::vector<Turn> o;
    long now = time(nullptr);
    for (size_t i = turns.size() > n ? turns.size() - n : 0; i < turns.size(); i++) if (now - turns[i].t < age) o.push_back(turns[i]);
    while (!o.empty() && o[0].role != "user") o.erase(o.begin());
    return o;
}
bool add_fact(const std::string &f0, int p, int days) {
    std::string f = utf8_cut(trim(f0), 300);
    p = std::clamp(p, 1, 3);
    if (p < 2 || words_of(f).size() < 2 || is_rude(f)) return false;
    std::lock_guard<std::recursive_mutex> l(mx);
    if (hush(f)) return false;
    long now = time(nullptr), x = days > 0 ? now + days * lesson::DAY : 0;
    dirty = true;
    for (auto &o : facts) if (similar(o.s, f)) { o.s = f; o.p = std::max(o.p, p); o.t = now; o.x = x; return true; }
    facts.push_back({new_id(), f, p, now, x});
    trim_all();
    return true;
}
static Card *find(const Fix &f) {
    for (auto &x : fixes) if (lower_uk(x.f.wrong) == lower_uk(f.wrong) || (lesson::same(x.f.wrong, f.wrong) && lesson::same(x.f.right, f.right))) return &x;
    return nullptr;
}
void lesson_begin() { std::lock_guard<std::recursive_mutex> l(mx); since = time(nullptr); n_miss = n_ok = 0; hushed.clear(); skip_turns = 0; }
void add_fix(const Fix &f0) {
    Fix f{utf8_cut(trim(f0.wrong), 120), utf8_cut(trim(f0.right), 120), utf8_cut(trim(f0.why), 200)};
    if (f.wrong.empty() || f.right.empty() || lower_uk(f.wrong) == lower_uk(f.right) || is_rude(f.wrong) || is_rude(f.right)) return;
    // «Як справи» → «Як твої справи»: усе сказане вже є в «правильному», отже це смак, а не помилка
    auto w = words_of(f.wrong), r = words_of(f.right);
    if (std::all_of(w.begin(), w.end(), [&](auto &x) { return std::find(r.begin(), r.end(), x) != r.end(); })) return;
    std::lock_guard<std::recursive_mutex> l(mx);
    if (hush(f.wrong + " " + f.right)) return;
    long now = time(nullptr);
    dirty = true; n_miss++;
    if (Card *x = find(f)) { lesson::miss(*x, now, since); x->f = f; return; }
    Card c;
    c.f = f; c.t = c.due = now;
    fixes.push_back(c); trim_all();
}
bool practice(const std::string &right, bool ok) {
    std::lock_guard<std::recursive_mutex> l(mx);
    long now = time(nullptr);
    for (auto &x : fixes) if (lesson::same(x.f.right, right)) {
        if (!ok) lesson::miss(x, now, since);
        else if (lesson::right(x, now)) n_ok++;
        return dirty = true;
    }
    return false;
}
void apply_reflection(const std::string &raw) {
    size_t a = raw.find('{'), b = raw.rfind('}');
    if (a == std::string::npos || b == std::string::npos || b < a) return;
    JsonPtr j(cJSON_Parse(raw.substr(a, b - a + 1).c_str()));
    if (!cJSON_IsObject(j.p)) return;
    std::lock_guard<std::recursive_mutex> l(mx);
    // Модель повертає лише зміни. Видалити за раз може небагато: помилка моделі не має стерти памʼять
    cJSON *it;
    int drop = 3;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "drop")) if (cJSON_IsNumber(it) && drop > 0)
        drop -= std::erase_if(facts, [&](auto &f) { return f.id == it->valueint && f.p < 3; }) > 0;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "update")) {
        std::string t = trim(jstr(it, "text"));
        for (auto &f : facts) if (f.id == num(it, "id") && words_of(t).size() > 1 && !is_rude(t) && !hush(t)) { f.s = utf8_cut(t, 300); f.t = time(nullptr); }
    }
    int add = 5;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "remember")) if (add-- > 0) add_fact(jstr(it, "text"), num(it, "importance"), num(it, "days"));
    // Те, що вчитель пропустив під час розмови. Уже записане в цій розмові не чіпаємо
    int left = 6;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "mistakes")) {
        Fix f{jstr(it, "wrong"), jstr(it, "right"), jstr(it, "why")};
        Card *x = find(f);
        if (left-- > 0 && !(x && x->t >= since)) add_fix(f);
    }
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "practiced")) if (cJSON_IsString(it))
        for (auto &x : fixes) if (x.t < since && lesson::same(x.f.right, it->valuestring)) { practice(it->valuestring, true); break; }
    std::string s = trim(jstr(j, "summary"));
    long now = time(nullptr);
    std::string next = trim(jstr(j, "next"));
    if (hush(next)) next.clear();
    if (!s.empty() && !hush(s) && !is_rude(s)) {
        Sum x{utf8_cut(s, 700), now, utf8_cut(next, 300), since ? (int)(now - since) : 0, n_miss, n_ok, utf8_cut(trim(jstr(j, "title")), 120), {}};
        for (auto &p : strings(j, "points")) if (x.points.size() < 5 && !hush(p) && !is_rude(p)) x.points.push_back(utf8_cut(p, 300));
        if (hush(x.title)) x.title.clear();
        sums.push_back(x);
    }
    // Спільна історія переписується цілком; надто короткий переказ означає, що модель давнє загубила
    std::string st = without(trim(jstr(j, "story")), [](auto &x) { return hush(x) || is_rude(x); });
    if (!st.empty() && st.size() * 3 >= story.size()) story = utf8_cut(st, 1600);
    trim_all(); dirty = true;
}
std::string facts_json() {
    std::lock_guard<std::recursive_mutex> l(mx);
    JsonPtr a(cJSON_CreateArray());
    for (auto &f : facts) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "id", f.id); cJSON_AddStringToObject(o, "text", f.s.c_str()); cJSON_AddItemToArray(a, o);
    }
    return json_print(a);
}
std::string for_prompt() {
    std::lock_guard<std::recursive_mutex> l(mx);
    long now = time(nullptr);
    std::string o;
    if (auto s = without(story, closed); !s.empty()) o += "Ваша спільна історія: " + s + "\n";
    std::vector<Fact> k;
    for (auto &f : facts) if (!closed(f.s)) k.push_back(f);
    std::stable_sort(k.begin(), k.end(), [](auto &a, auto &b) { return a.p != b.p ? a.p > b.p : a.t > b.t; });
    if (k.size() > 24) k.resize(24);
    if (!k.empty()) { o += "Що ти знаєш про людину (від головного):\n"; for (auto &f : k) o += "- " + f.s + "\n"; }
    if (!sums.empty()) {
        o += "Останні розмови, від найновішої (давніші знайде recall):\n";
        for (size_t k = 0; k < 6 && k < sums.size(); k++) {
            auto &x = sums[sums.size() - 1 - k];
            if (closed(x.title + " " + x.text)) continue;
            o += "- " + ago(x.t, now) + ": " + (x.title.empty() ? "" : "«" + x.title + "». ") + x.text;
            if (k < 2) for (auto &p : x.points) if (!closed(p)) o += " " + p;
            o += "\n";
        }
        if (!sums.back().next.empty() && !closed(sums.back().next)) o += "З мови варто повторити: " + sums.back().next + "\n";
    }
    std::vector<Card> f;
    size_t known = 0;
    for (auto &x : fixes) { if (lesson::due(x, now) && !is_rude(x.f.wrong) && !is_rude(x.f.right)) f.push_back(x); known += x.box >= lesson::LEARNED; }
    std::stable_sort(f.begin(), f.end(), [](auto &a, auto &b) { return a.n != b.n ? a.n > b.n : a.due < b.due; });
    if (!f.empty()) {
        o += "Помилки людини, які час повторити (неправильно → правильно, скільки разів траплялося):\n";
        for (size_t i = 0; i < f.size() && i < 6; i++)
            o += "- «" + f[i].f.wrong + "» → «" + f[i].f.right + "»" + (f[i].f.why.empty() ? "" : ", " + f[i].f.why) + " (" + std::to_string(f[i].n) + ")\n";
    }
    if (!fixes.empty()) o += "Усього в зошиті помилок: " + std::to_string(fixes.size()) + ", з них вивчено: " + std::to_string(known) + ".\n";
    return o;
}
std::string recall(const std::string &about) {
    std::lock_guard<std::recursive_mutex> l(mx);
    long now = time(nullptr);
    std::string o;
    int n = 0;
    auto put = [&](const Sum &x) {
        o += "- " + ago(x.t, now) + ": " + (x.title.empty() ? "" : "«" + x.title + "». ") + x.text;
        for (auto &p : x.points) o += " " + p;
        o += "\n"; n++;
    };
    bool any = words_of(about).empty();
    for (size_t i = sums.size(); i-- > 0 && n < (any ? 10 : 6);) {
        std::string s = sums[i].title + " " + sums[i].text;
        for (auto &p : sums[i].points) s += " " + p;
        if (any || mentions(s, about)) put(sums[i]);
    }
    std::string said;                                       // дослівне: лише те, що ще збереглося
    int m = 0;
    if (!any) for (size_t i = turns.size(); i-- > 0 && m < 8;) if (mentions(turns[i].text, about)) { said = "- " + ago(turns[i].t, now) + ", " + (turns[i].role == "user" ? "людина: " : "ти: ") + utf8_cut(turns[i].text, 300) + "\n" + said; m++; }
    if (o.empty() && said.empty()) {
        if (any) return "Розмов іще не записано. Так і скажи.";
        for (size_t i = sums.size(); i-- > 0 && n < 4;) put(sums[i]);
        return "Про це в записах нічого немає. Чесно скажи, що не пригадуєш, не вигадуй. " + (o.empty() ? std::string() : "Останні розмови були такі:\n" + o);
    }
    return "Записи про минулі розмови. Перекажи коротко й невимушено, нічого не додумуй.\n" + o + (said.empty() ? "" : "Дослівно:\n" + said);
}
std::string forget(const std::vector<std::string> &about) {
    std::lock_guard<std::recursive_mutex> l(mx);
    size_t a = 0, b = 0, c = 0;
    for (auto &w : about) {
        if (!mentions(w, w)) continue;                      // самі службові слова: нема за чим шукати
        a += std::erase_if(facts, [&](auto &f) { return mentions(f.s, w); });
        b += std::erase_if(sums, [&](auto &x) { return mentions(x.text + " " + x.next + " " + x.title, w); });
        for (auto &x : sums) std::erase_if(x.points, [&](auto &p) { return mentions(p, w); });
        story = without(story, [&](auto &x) { return mentions(x, w); });
        c += std::erase_if(turns, [&](auto &x) { return mentions(x.text, w); });
        c += std::erase_if(fixes, [&](auto &x) { return mentions(x.f.wrong + " " + x.f.right, w); });
        hushed.push_back(w);
    }
    dirty = true;
    return a + b + c ? "Стерто: фактів " + std::to_string(a) + ", підсумків " + std::to_string(b) + ", реплік і помилок " + std::to_string(c) + "." : "Записів про це не було; у цій розмові теж не запишемо.";
}
std::string forget_last() {
    std::lock_guard<std::recursive_mutex> l(mx);
    long from = time(nullptr) - 180;
    for (size_t i = turns.size(); i-- > 0;) if (turns[i].role == "user") { if (turns[i].t >= from) turns.erase(turns.begin() + i, turns.end()); break; }
    std::erase_if(facts, [&](auto &f) { return f.t >= from; });
    std::erase_if(fixes, [&](auto &f) { return f.t >= from && f.n == 1; });
    skip_turns = 2;                                         // саме прохання теж не записуємо
    dirty = true;
    return "Щойно сказане стерто.";
}
void forget_all() {
    { std::lock_guard<std::recursive_mutex> l(mx); facts.clear(); fixes.clear(); sums.clear(); turns.clear(); story.clear(); skip_turns = 2; dirty = true; }
    save();
}
}
