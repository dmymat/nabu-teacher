#include "reminders.h"
#include "config.h"
#include "text.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <vector>

using reminders::Item;
static const char *PATH = "/data/reminders.json";
static std::mutex mx;
static std::vector<Item> items;
static int last_id;
static std::atomic<int64_t> soonest{0};
static std::string fired;
static int64_t fired_at;
static int64_t clock_now() { int64_t t = time(nullptr); return t > 1750000000 ? t : 0; }     // годинник ще не звірили: нічого не настало

static std::string dump() {
    JsonPtr a(cJSON_CreateArray());
    for (auto &i : items) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "id", i.id); cJSON_AddNumberToObject(o, "at", i.at); cJSON_AddStringToObject(o, "text", i.text.c_str());
        cJSON_AddStringToObject(o, "repeat", i.repeat.c_str()); cJSON_AddBoolToObject(o, "timer", i.timer); cJSON_AddNumberToObject(o, "rings", i.rings);
        cJSON_AddItemToArray(a, o);
    }
    return json_print(a);
}
static void changed() {
    std::sort(items.begin(), items.end(), [](auto &a, auto &b) { return a.at < b.at; });
    soonest = items.empty() ? 0 : items[0].at;
    file_write(PATH, dump());
}
static std::string when(int64_t at) {
    static const char *DAY[] = {"у неділю", "у понеділок", "у вівторок", "у середу", "у четвер", "у пʼятницю", "у суботу"};
    time_t t = at, n = time(nullptr);
    tm x, y;
    localtime_r(&t, &x); localtime_r(&n, &y);
    tm a = x, b = y;
    a.tm_hour = b.tm_hour = 12; a.tm_min = b.tm_min = a.tm_sec = b.tm_sec = 0; a.tm_isdst = b.tm_isdst = -1;
    int d = std::lround(difftime(mktime(&a), mktime(&b)) / 86400);
    char c[24], day[24];
    snprintf(c, sizeof c, " о %d:%02d", x.tm_hour, x.tm_min);
    snprintf(day, sizeof day, "%02d.%02d", x.tm_mday, x.tm_mon + 1);
    return (d == 0 ? "сьогодні" : d == 1 ? "завтра" : d == 2 ? "післязавтра" : d > 0 && d < 7 ? std::string(DAY[x.tm_wday]) + ", " + day : std::string(day)) + c;
}
static std::string rep(const std::string &r) { return r == "daily" ? ", щодня" : r == "weekdays" ? ", у будні" : r == "weekly" ? ", щотижня" : ""; }
static std::string left(int64_t s) {
    s = std::max<int64_t>(0, s);
    std::string o;
    if (s >= 3600) o = std::to_string(s / 3600) + " год ";
    if (s >= 60 && s % 3600 / 60) o += std::to_string(s % 3600 / 60) + " хв ";
    if (s < 600 && s % 60) o += std::to_string(s % 60) + " с ";
    return o.empty() ? "0 с" : trim(o);
}
static std::string line(const Item &i, int64_t now) {
    if (i.timer) return "таймер" + (i.text.empty() ? "" : " «" + i.text + "»") + ": лишилося " + left(i.at - now);
    return "«" + i.text + "» " + when(i.at) + rep(i.repeat);
}
static std::string clean(const std::string &s) { std::string o = trim(utf8_cut(s, 160)); std::replace(o.begin(), o.end(), '\n', ' '); return o; }
static double num(const cJSON *a, const char *k) { cJSON *v = cJSON_GetObjectItem(a, k); return cJSON_IsNumber(v) ? v->valuedouble : cJSON_IsString(v) ? atof(v->valuestring) : 0; }
static bool put(Item i) {
    if (items.size() >= 40) return false;
    i.id = ++last_id;
    items.push_back(i);
    changed();
    return true;
}

namespace reminders {
void init() {
    std::lock_guard<std::mutex> l(mx);
    items.clear(); last_id = 0;
    JsonPtr j(cJSON_Parse(file_read(PATH).c_str()));
    cJSON *it;
    cJSON_ArrayForEach(it, j.p) {
        Item i;
        i.id = num(it, "id"); i.at = num(it, "at"); i.text = jstr(it, "text"); i.repeat = jstr(it, "repeat");
        i.timer = cJSON_IsTrue(cJSON_GetObjectItem(it, "timer")); i.rings = num(it, "rings");
        if (i.at <= 0) continue;
        last_id = std::max(last_id, i.id);
        items.push_back(i);
    }
    std::sort(items.begin(), items.end(), [](auto &a, auto &b) { return a.at < b.at; });
    soonest = items.empty() ? 0 : items[0].at;
}
bool due() { int64_t s = soonest; return s && clock_now() >= s; }
int64_t next_time(int64_t at, const std::string &r, int64_t now) {
    if (r.empty()) return 0;
    time_t t = at;
    tm x;
    localtime_r(&t, &x);
    for (int n = 0; n < 4000; n++) {                             // дні додаємо в календарі: перехід на літній час не зсуває годину
        x.tm_mday += r == "weekly" ? 7 : 1; x.tm_isdst = -1;
        tm y = x;
        time_t k = mktime(&y);
        if (k > now && !(r == "weekdays" && (y.tm_wday == 0 || y.tm_wday == 6))) return k;
    }
    return 0;
}
bool take(Item &o, int &late) {
    int64_t now = clock_now();
    std::lock_guard<std::mutex> l(mx);
    while (now && !items.empty() && items[0].at <= now) {
        o = items[0]; late = now - o.at;
        items.erase(items.begin());
        if (int64_t n = next_time(o.at, o.repeat, now)) { Item i = o; i.at = n; i.rings = 0; items.push_back(i); }
        changed();
        if (late > (o.timer ? 1800 : o.repeat.empty() ? 86400 : 7200)) continue;      // пристрій був вимкнений надто довго: уже не до речі
        fired = o.timer ? (o.text.empty() ? "таймер" : "таймер «" + o.text + "»") : "нагадування «" + o.text + "»"; fired_at = now;
        return true;
    }
    return false;
}
void again(const Item &o, int minutes) {
    std::lock_guard<std::mutex> l(mx);
    Item i = o;
    i.at = clock_now() + minutes * 60; i.repeat.clear(); i.rings++;
    put(i);
}
std::string speech(const Item &i, int late) {
    std::string t = i.text;
    if (!t.empty() && !strchr(".!?", t.back())) t += ".";
    if (i.timer) return (late > 90 ? "Таймер сплив " + std::to_string(late / 60) + " хв тому" : std::string("Час вийшов")) + (t.empty() ? "." : ": " + t);
    return (late > 300 && !i.rings ? "Нагадую із запізненням: " : "Нагадую: ") + t;
}
int64_t parse_when(const std::string &s) {
    int y, m, d, h, n;
    char c;
    if (sscanf(s.c_str(), "%d-%d-%d%c%d:%d", &y, &m, &d, &c, &h, &n) != 6) return 0;
    if (y < 2025 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31 || h < 0 || h > 23 || n < 0 || n > 59) return 0;
    tm x = {};
    x.tm_year = y - 1900; x.tm_mon = m - 1; x.tm_mday = d; x.tm_hour = h; x.tm_min = n; x.tm_isdst = -1;
    time_t t = mktime(&x);
    return x.tm_mday == d ? t : 0;                               // 31 лютого не буває
}
static std::string known(const std::string &r) { return r == "daily" || r == "weekdays" || r == "weekly" ? r : ""; }
std::string tool(const std::string &name, const cJSON *a, bool dry) {
    bool tm_ = name == "timer";
    std::string act = jstr(a, "action"), text = clean(jstr(a, "text"));
    int64_t now = clock_now();
    if (!now) return "Годинник ще не звірено з інтернетом. Скажи, що за хвилину вийде.";
    std::lock_guard<std::mutex> l(mx);
    if (act == "list") {
        std::string o;
        for (auto &i : items) if (i.timer == tm_) o += (o.empty() ? "" : "; ") + line(i, now);
        return o.empty() ? (tm_ ? "Таймерів немає." : "Нагадувань немає.") : o + ". Скажи стисло, розмовною мовою.";
    }
    if (act == "cancel") {
        std::vector<Item> keep, gone;
        size_t same = std::count_if(items.begin(), items.end(), [&](auto &i) { return i.timer == tm_; });
        bool all = cJSON_IsTrue(cJSON_GetObjectItem(a, "all"));
        for (auto &i : items) (i.timer == tm_ && (all || (text.empty() ? same == 1 : mentions(i.text, text) || mentions(text, i.text))) ? gone : keep).push_back(i);
        if (gone.empty()) {
            std::string o;
            for (auto &i : items) if (i.timer == tm_) o += (o.empty() ? "" : "; ") + line(i, now);
            return o.empty() ? "Скасовувати нічого." : "Незрозуміло, що саме скасувати. Є: " + o + ". Перепитай одним реченням.";
        }
        std::string o;
        for (auto &i : gone) o += (o.empty() ? "" : "; ") + line(i, now);
        if (!dry) { items = keep; changed(); }
        return "Скасовано: " + o + ". Підтвердь одним реченням.";
    }
    Item i;
    i.timer = tm_; i.text = text;
    if (tm_) {
        double s = num(a, "minutes") * 60 + num(a, "seconds");
        if (s < 1) return "Не зрозуміло, на скільки. Перепитай одним реченням.";
        if (s > 86400) return "Таймер працює щонайбільше добу; для довшого є нагадування.";
        i.at = now + std::lround(s);
        if (!dry && !put(i)) return "Забагато записів, спершу скасуй щось.";
        return "Таймер запущено на " + left(std::lround(s)) + ". Підтвердь кількома словами.";
    }
    if (text.empty()) return "Не зрозуміло, про що нагадати. Перепитай.";
    i.repeat = known(jstr(a, "repeat"));
    double in = num(a, "in_minutes");
    i.at = in > 0 ? now + std::lround(in * 60) : parse_when(jstr(a, "when"));
    if (!i.at) return "Не зрозуміло, на коли. Спитай день і годину одним реченням.";
    if (i.at <= now) {
        int64_t n = next_time(i.at, i.repeat, now);
        if (!n) return "Цей час уже минув (" + when(i.at) + "). Перепитай, на коли.";
        i.at = n;
    } else if (i.repeat == "weekdays") {
        time_t t = i.at; tm x;
        localtime_r(&t, &x);
        if (x.tm_wday == 0 || x.tm_wday == 6) i.at = next_time(i.at, i.repeat, now);
    }
    if (i.at > now + 400LL * 86400) return "Це надто далеко: щонайбільше на рік уперед.";
    if (!dry && !put(i)) return "Забагато записів, спершу скасуй щось.";
    return "Записано: " + line(i, now) + ". Підтвердь одним реченням, назвавши день і час.";
}
std::string for_prompt() {
    int64_t now = clock_now();
    std::lock_guard<std::mutex> l(mx);
    std::string o;
    int n = 0;
    for (auto &i : items) if (n++ < 8) o += (o.empty() ? "" : "; ") + line(i, now);
    if (!o.empty()) o = "Таймери й нагадування (сам про них не заводь мови, пристрій озветься вчасно): " + o + ".\n";
    if (!fired.empty() && now - fired_at < 600) o += "Щойно спрацювало " + fired + ". «Відклади на пʼять хвилин» означає викликати " +
        (fired[0] == '\xd1' ? "timer" : "reminder") + " з тим самим текстом; «дякую» чи «стоп» нічого не потребує.\n";
    return o;
}
std::string json() { std::lock_guard<std::mutex> l(mx); return dump(); }
bool edit(const cJSON *j) {
    std::lock_guard<std::mutex> l(mx);
    if (int id = num(j, "del")) {
        size_t n = items.size();
        items.erase(std::remove_if(items.begin(), items.end(), [&](auto &i) { return i.id == id; }), items.end());
        if (items.size() == n) return false;
        changed();
        return true;
    }
    Item i;
    i.text = clean(jstr(j, "text")); i.repeat = known(jstr(j, "repeat")); i.at = parse_when(jstr(j, "when"));
    int64_t now = clock_now();
    if (now && i.at && i.at <= now) i.at = next_time(i.at, i.repeat, now);
    return !i.text.empty() && i.at && put(i);
}
}
