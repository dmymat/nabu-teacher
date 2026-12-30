#include "info.h"
#include "alarm.h"
#include "config.h"
#include "net.h"
#include "podcast.h"
#include "power_logic.h"
#include "sky_logic.h"
#include "text.h"
#include <cJSON.h>
#include <cmath>
#include <ctime>
#include <esp_log.h>
#include <esp_timer.h>
#include <mutex>

static const char *TAG = "info";
static std::mutex mx;
static std::string sky, sky_city, group, power_at, notice;
static PowerDay days[2];
static long day0;                                                // початок доби, до якої належить days[0]
static time_t sky_t, power_t, air_t, storm_t;
static std::string air_s, sun_s;
static double lat, lon;
static std::string place;

static JsonPtr fetch(const std::string &u, size_t max) {
    auto r = net::http("GET", u, {}, "", 15000, nullptr, max);
    if (!r.ok()) ESP_LOGW(TAG, "%s: %s %d", utf8_cut(u, 60).c_str(), r.err.c_str(), r.status);
    return JsonPtr(r.ok() ? cJSON_Parse(r.body.c_str()) : nullptr);
}
static double val(const cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static double val(const cJSON *o, const char *k, int i) { cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(o, k), i); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static const char *wmo(int c) {
    return c == 0 ? "ясно" : c <= 2 ? "мінлива хмарність" : c == 3 ? "хмарно" : c <= 48 ? "туман" : c <= 57 ? "мряка" : c <= 65 ? "дощ" : c <= 67 ? "крижаний дощ" :
           c <= 77 ? "сніг" : c <= 82 ? "злива" : c <= 86 ? "снігопад" : "гроза";
}
static std::string deg(double t) { int d = (int)std::lround(t); return (d > 0 ? "+" : d < 0 ? "−" : "") + std::to_string(std::abs(d)) + "°"; }

static bool get_weather(const std::string &city) {
    if (place != city) {
        JsonPtr g = fetch("https://geocoding-api.open-meteo.com/v1/search?count=1&language=uk&name=" + url_encode(city), 32 << 10);
        cJSON *p = cJSON_GetArrayItem(cJSON_GetObjectItem(g, "results"), 0);
        if (!p) return false;
        lat = val(p, "latitude"); lon = val(p, "longitude"); place = city;
    }
    char u[520];
    snprintf(u, sizeof u, "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&timezone=auto&forecast_days=3&wind_speed_unit=ms"
             "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m"
             "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max,weather_code,sunrise,sunset,uv_index_max", lat, lon);
    JsonPtr w = fetch(u, 32 << 10);
    cJSON *c = cJSON_GetObjectItem(w, "current"), *d = cJSON_GetObjectItem(w, "daily");
    if (!c || !d) return false;
    std::string o = "зараз " + deg(val(c, "temperature_2m")) + ", відчувається як " + deg(val(c, "apparent_temperature")) + ", " + wmo(val(c, "weather_code")) +
                    ", вітер " + std::to_string((int)std::lround(val(c, "wind_speed_10m"))) + " м/с";
    static const char *D[] = {"сьогодні", "завтра", "післязавтра"};
    for (int i = 0; i < 3; i++)
        o += std::string("; ") + D[i] + " від " + deg(val(d, "temperature_2m_min", i)) + " до " + deg(val(d, "temperature_2m_max", i)) + ", " + wmo(val(d, "weather_code", i)) +
             ", імовірність опадів " + std::to_string((int)val(d, "precipitation_probability_max", i)) + "%";
    auto hm = [&](const char *k, int i) { cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(d, k), i); std::string s = cJSON_IsString(v) ? v->valuestring : ""; return s.size() >= 16 ? s.substr(11, 5) : "?"; };
    std::string su = "сьогодні схід о " + hm("sunrise", 0) + ", захід о " + hm("sunset", 0) + "; завтра схід о " + hm("sunrise", 1) + ", захід о " + hm("sunset", 1) +
                     "; ультрафіолет удень до " + std::to_string((int)std::lround(val(d, "uv_index_max", 0)));
    std::lock_guard<std::mutex> l(mx);
    sun_s = su;
    sky = o; sky_city = city; sky_t = time(nullptr);
    return true;
}
static bool get_air() {
    char u[200];
    snprintf(u, sizeof u, "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.2f&longitude=%.2f&timezone=auto&current=european_aqi,pm2_5", lat, lon);
    JsonPtr j = fetch(u, 16 << 10);
    cJSON *c = cJSON_GetObjectItem(j, "current");
    if (!cJSON_IsNumber(cJSON_GetObjectItem(c, "european_aqi"))) return false;
    std::lock_guard<std::mutex> l(mx);
    air_s = air_text(val(c, "european_aqi"), val(c, "pm2_5")); air_t = time(nullptr);
    return true;
}
static std::vector<std::pair<int64_t, double>> kps;
static bool get_storm() {                                        // прогноз американського Центру космічної погоди
    JsonPtr j = fetch("https://services.swpc.noaa.gov/products/noaa-planetary-k-index-forecast.json", 48 << 10);
    std::vector<std::pair<int64_t, double>> v;
    cJSON *it;
    cJSON_ArrayForEach(it, j.p) {
        int y, m, d, h;
        if (sscanf(jstr(it, "time_tag").c_str(), "%d-%d-%dT%d", &y, &m, &d, &h) == 4) v.push_back({utc_epoch(y, m, d, h), val(it, "kp")});
    }
    if (v.empty()) return false;
    std::lock_guard<std::mutex> l(mx);
    kps = v; storm_t = time(nullptr);
    return true;
}
static bool get_power(const std::string &g) {                    // відкриті дані з графіків ДТЕК, лише Київ
    JsonPtr j = fetch("https://raw.githubusercontent.com/Baskerville42/outage-data-ua/main/data/kyiv.json", 256 << 10);
    cJSON *f = cJSON_GetObjectItem(j, "fact"), *data = cJSON_GetObjectItem(f, "data");
    long today = (long)val(f, "today");
    if (!data || !today) return false;
    PowerDay n[2];
    for (int d = 0; d < 2; d++) {
        cJSON *day = nullptr, *it;                               // завтрашня доба може бути на годину довша чи коротша
        cJSON_ArrayForEach(it, data) { long x = atol(it->string) - today; if (std::labs(x - d * 86400L) <= 3600) day = it; }
        cJSON *h = cJSON_GetObjectItem(day, ("GPV" + g).c_str());
        if (!h) continue;
        for (int i = 0; i < 24; i++) n[d].hour(i, jstr(h, std::to_string(i + 1).c_str()));
        n[d].ok = true;
    }
    std::lock_guard<std::mutex> l(mx);
    days[0] = n[0]; days[1] = n[1]; day0 = today; group = g; power_at = jstr(j, "lastUpdated"); notice = utf8_cut(trim(jstr(cJSON_GetObjectItem(j, "attention"), "text")), 300); power_t = time(nullptr);
    return true;
}
static std::string want_group() {                                // «5», «5.1», «черга 5.1» → «5.1»
    std::string o;
    for (char c : cfg::str("power_group")) if (isdigit((unsigned char)c) || c == '.') o += c;
    if (!o.empty() && o.find('.') == std::string::npos) o += ".1";
    return o;
}

namespace info {
void tick() {
    static int64_t next_w, next_p, next_a, next_k;
    static std::string city, g;
    if (!net::online() || !net::time_ok()) return;
    int64_t now = esp_timer_get_time();
    std::string c = cfg::str("city"), q = want_group();
    if (!c.empty() && (now > next_w || c != city)) { city = c; next_a = 0; next_w = now + (get_weather(c) ? 1800 : 180) * 1000000LL; return; }     // за раз одне: тривога не чекає
    if (now > next_a && place == c) { next_a = now + (get_air() ? 3600 : 300) * 1000000LL; return; }
    if (now > next_k) { next_k = now + (get_storm() ? 3 * 3600 : 600) * 1000000LL; return; }
    if (q.empty()) g.clear();
    else if (now > next_p || q != g) { g = q; next_p = now + (get_power(q) ? 600 : 120) * 1000000LL; }
}
std::string weather() {
    std::lock_guard<std::mutex> l(mx);
    return sky.empty() || time(nullptr) - sky_t > 3 * 3600 || sky_city != cfg::str("city") ? "" : sky_city + ": " + sky + ".";
}
static bool fresh(time_t t, int hours) { return t && time(nullptr) - t < hours * 3600 && sky_city == cfg::str("city"); }
std::string air() { std::lock_guard<std::mutex> l(mx); return fresh(air_t, 4) ? air_s : ""; }
std::string sun() { std::lock_guard<std::mutex> l(mx); return fresh(sky_t, 3) ? sun_s : ""; }
std::string storm() {
    std::lock_guard<std::mutex> l(mx);
    if (!storm_t || time(nullptr) - storm_t > 12 * 3600) return "";
    int64_t mid[4];
    time_t n = time(nullptr);
    for (int d = 0; d < 4; d++) { tm x; localtime_r(&n, &x); x.tm_mday += d; x.tm_hour = x.tm_min = x.tm_sec = 0; x.tm_isdst = -1; mid[d] = mktime(&x); }
    return storm_text(kps, n, mid);
}
std::string power() {
    std::string q = want_group();
    if (q.empty()) return "";
    std::lock_guard<std::mutex> l(mx);
    if (q != group || !day0) return "Черга " + q + ": графік ще завантажується.";
    time_t t = time(nullptr);
    tm x;
    localtime_r(&t, &x);
    long d = (t - day0) / 86400;
    if (t < day0 || d > 1 || !days[d].ok) return "Черга " + q + ": на сьогодні графіка немає. " + notice;
    std::string o = (notice.empty() ? "" : "УВАГА: " + notice + " ") + "Черга " + q + ": " + days[d].now(x.tm_hour * 60 + x.tm_min) + ". Сьогодні " + days[d].text() + ".";
    if (d == 0) o += " Завтра " + days[1].text() + ".";
    return o;
}
std::string json() {
    JsonPtr j(cJSON_CreateObject());
    cJSON_AddStringToObject(j, "weather", weather().c_str());
    cJSON_AddStringToObject(j, "power", power().c_str());
    cJSON_AddStringToObject(j, "air", air().c_str()); cJSON_AddStringToObject(j, "sun", sun().c_str()); cJSON_AddStringToObject(j, "storm", storm().c_str());
    cJSON_AddStringToObject(j, "podcast", podcast::now().c_str()); cJSON_AddBoolToObject(j, "playing", podcast::wanted());
    cJSON_AddStringToObject(j, "alert", siren::text().c_str());
    cJSON_AddBoolToObject(j, "active", siren::state() == siren::St::Active);
    { std::lock_guard<std::mutex> l(mx); cJSON_AddNumberToObject(j, "weather_t", sky_t); cJSON_AddStringToObject(j, "power_t", power_at.c_str()); }
    return json_print(j);
}
}
