#include "memory.h"
#include "config.h"
#include <algorithm>
#include <ctime>
#include <mutex>

struct FixN { Fix f; int n; long t; };
struct Sum { std::string text; long t; };
static std::recursive_mutex mx;
static std::vector<std::string> facts;
static std::vector<FixN> fixes;
static std::vector<Sum> sums;
static std::vector<Turn> turns;
static bool dirty;
static const char *PATH = "/data/memory.json";

static std::string today(long t) {
    tm x; time_t q = t; localtime_r(&q, &x);
    char b[16]; strftime(b, sizeof b, "%d.%m.%Y", &x);
    return b;
}
static void trim_all() {
    if (facts.size() > 60) facts.erase(facts.begin(), facts.end() - 60);
    if (sums.size() > 30) sums.erase(sums.begin(), sums.end() - 30);
    if (turns.size() > 60) turns.erase(turns.begin(), turns.end() - 60);
    if (fixes.size() > 80) {                                    // забуваємо давні разові помилки
        std::stable_sort(fixes.begin(), fixes.end(), [](auto &a, auto &b) { return a.n != b.n ? a.n > b.n : a.t > b.t; });
        fixes.resize(80);
    }
}

namespace memory {
bool from_json(const std::string &s) {
    JsonPtr j(cJSON_Parse(s.c_str()));
    if (!cJSON_IsObject(j.p)) return false;
    std::lock_guard<std::recursive_mutex> l(mx);
    cJSON *it;
    if (cJSON *a = cJSON_GetObjectItem(j, "facts")) {
        facts.clear();
        cJSON_ArrayForEach(it, a) if (cJSON_IsString(it) && *it->valuestring) facts.push_back(utf8_cut(it->valuestring, 300));
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "fixes")) {
        fixes.clear();
        cJSON_ArrayForEach(it, a) {
            cJSON *n = cJSON_GetObjectItem(it, "n"), *t = cJSON_GetObjectItem(it, "t");
            fixes.push_back({{jstr(it, "w"), jstr(it, "r"), jstr(it, "y")}, n ? n->valueint : 1, t ? (long)t->valuedouble : 0});
        }
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "sums")) {
        sums.clear();
        cJSON_ArrayForEach(it, a) { cJSON *t = cJSON_GetObjectItem(it, "t"); sums.push_back({jstr(it, "s"), t ? (long)t->valuedouble : 0}); }
    }
    if (cJSON *a = cJSON_GetObjectItem(j, "turns")) {
        turns.clear();
        cJSON_ArrayForEach(it, a) { cJSON *t = cJSON_GetObjectItem(it, "t"); turns.push_back({jstr(it, "r"), jstr(it, "s"), t ? (long)t->valuedouble : 0}); }
    }
    trim_all();
    dirty = true;
    return true;
}
std::string to_json() {
    std::lock_guard<std::recursive_mutex> l(mx);
    JsonPtr j(cJSON_CreateObject());
    cJSON *a = cJSON_AddArrayToObject(j, "facts");
    for (auto &f : facts) cJSON_AddItemToArray(a, cJSON_CreateString(f.c_str()));
    a = cJSON_AddArrayToObject(j, "fixes");
    for (auto &f : fixes) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "w", f.f.wrong.c_str()); cJSON_AddStringToObject(o, "r", f.f.right.c_str());
        cJSON_AddStringToObject(o, "y", f.f.why.c_str()); cJSON_AddNumberToObject(o, "n", f.n); cJSON_AddNumberToObject(o, "t", f.t);
        cJSON_AddItemToArray(a, o);
    }
    a = cJSON_AddArrayToObject(j, "sums");
    for (auto &x : sums) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "s", x.text.c_str()); cJSON_AddNumberToObject(o, "t", x.t); cJSON_AddItemToArray(a, o);
    }
    a = cJSON_AddArrayToObject(j, "turns");
    for (auto &x : turns) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "r", x.role.c_str()); cJSON_AddStringToObject(o, "s", x.text.c_str());
        cJSON_AddNumberToObject(o, "t", x.t); cJSON_AddItemToArray(a, o);
    }
    return json_print(j);
}
void init() { from_json(file_read(PATH)); dirty = false; }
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
void add_turn(const std::string &role, const std::string &text) {
    std::lock_guard<std::recursive_mutex> l(mx);
    turns.push_back({role, utf8_cut(text, 1500), (long)time(nullptr)});
    trim_all(); dirty = true;
}
std::vector<Turn> recent(size_t n, long age) {
    std::lock_guard<std::recursive_mutex> l(mx);
    std::vector<Turn> o;
    long now = time(nullptr);
    for (size_t i = turns.size() > n ? turns.size() - n : 0; i < turns.size(); i++) if (now - turns[i].t < age) o.push_back(turns[i]);
    while (!o.empty() && o[0].role != "user") o.erase(o.begin());
    return o;
}
void add_fact(const std::string &f0) {
    std::string f = utf8_cut(trim(f0), 300);
    if (f.empty()) return;
    std::lock_guard<std::recursive_mutex> l(mx);
    for (auto &x : facts) if (lower_uk(x) == lower_uk(f)) return;
    facts.push_back(f); trim_all(); dirty = true;
}
void add_fix(const Fix &f) {
    std::lock_guard<std::recursive_mutex> l(mx);
    long now = time(nullptr);
    dirty = true;
    for (auto &x : fixes) if (lower_uk(x.f.wrong) == lower_uk(f.wrong)) { x.n++; x.t = now; x.f = f; return; }
    fixes.push_back({f, 1, now}); trim_all();
}
void apply_reflection(const std::string &raw) {
    size_t a = raw.find('{'), b = raw.rfind('}');
    if (a == std::string::npos || b == std::string::npos || b < a) return;
    JsonPtr j(cJSON_Parse(raw.substr(a, b - a + 1).c_str()));
    if (!cJSON_IsObject(j.p)) return;
    std::lock_guard<std::recursive_mutex> l(mx);
    // Модель повертає весь оновлений список. Порожній або різко коротший список схожий на збій: лише додаємо.
    std::vector<std::string> nf;
    cJSON *it;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "facts")) if (cJSON_IsString(it) && *it->valuestring) nf.push_back(utf8_cut(it->valuestring, 300));
    if (nf.size() * 2 >= facts.size() && !nf.empty()) facts = nf;
    else for (auto &f : nf) add_fact(f);
    std::string s = trim(jstr(j, "summary"));
    if (!s.empty()) sums.push_back({utf8_cut(s, 500), (long)time(nullptr)});
    trim_all(); dirty = true;
}
std::string facts_json() {
    std::lock_guard<std::recursive_mutex> l(mx);
    JsonPtr a(cJSON_CreateArray());
    for (auto &f : facts) cJSON_AddItemToArray(a, cJSON_CreateString(f.c_str()));
    return json_print(a);
}
std::string for_prompt() {
    std::lock_guard<std::recursive_mutex> l(mx);
    std::string o;
    if (!facts.empty()) { o += "Що ти знаєш про людину:\n"; for (auto &f : facts) o += "- " + f + "\n"; }
    if (!sums.empty()) {
        o += "Попередні розмови:\n";
        for (size_t i = sums.size() > 6 ? sums.size() - 6 : 0; i < sums.size(); i++) o += "- " + today(sums[i].t) + ": " + sums[i].text + "\n";
    }
    auto f = fixes;
    std::stable_sort(f.begin(), f.end(), [](auto &a, auto &b) { return a.n != b.n ? a.n > b.n : a.t > b.t; });
    if (!f.empty()) {
        o += "Типові помилки людини (інколи ненавʼязливо повторюй правильні форми):\n";
        for (size_t i = 0; i < f.size() && i < 10; i++) o += "- «" + f[i].f.wrong + "» → «" + f[i].f.right + "» (" + std::to_string(f[i].n) + ")\n";
    }
    return o;
}
void forget_all() {
    { std::lock_guard<std::recursive_mutex> l(mx); facts.clear(); fixes.clear(); sums.clear(); turns.clear(); dirty = true; }
    save();
}
}
