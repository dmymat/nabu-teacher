#include "podcast.h"
#include "audio.h"
#include "config.h"
#include "mp3_shim.h"
#include "net.h"
#include "podcast_logic.h"
#include "resampler.h"
#include "text.h"
#include <algorithm>
#include <atomic>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mutex>

static const char *TAG = "podcast", *PATH = "/data/podcast.json";
struct State { std::string feed, show, title, url, about; int64_t pos = 0; int sec = 0, secs = 0; };
static std::mutex mx;
static State cur;
static std::vector<double> heard;                                // відбитки адрес уже прослуханого
static std::atomic<bool> want{false};

static double mark(const std::string &s) { uint32_t h = 2166136261u; for (unsigned char c : s) h = (h ^ c) * 16777619u; return h; }
static bool was(const std::string &u) { return std::find(heard.begin(), heard.end(), mark(u)) != heard.end(); }
static void done(const std::string &u) { if (!was(u)) heard.push_back(mark(u)); if (heard.size() > 200) heard.erase(heard.begin()); }
static void save() {
    JsonPtr j(cJSON_CreateObject());
    cJSON_AddStringToObject(j, "feed", cur.feed.c_str()); cJSON_AddStringToObject(j, "show", cur.show.c_str()); cJSON_AddStringToObject(j, "title", cur.title.c_str());
    cJSON_AddStringToObject(j, "url", cur.url.c_str()); cJSON_AddStringToObject(j, "about", cur.about.c_str());
    cJSON_AddNumberToObject(j, "pos", cur.pos); cJSON_AddNumberToObject(j, "sec", cur.sec); cJSON_AddNumberToObject(j, "secs", cur.secs);
    cJSON *h = cJSON_AddArrayToObject(j, "heard");
    for (double x : heard) cJSON_AddItemToArray(h, cJSON_CreateNumber(x));
    file_write(PATH, json_print(j));
}
static bool banned(const std::string &s) { for (auto &t : cfg::list("closed_topics")) if (mentions(s, t)) return true; return false; }

static bool school(const std::string &s) {                       // уроки й казки дорослим самі не пропонуємо
    std::string l = lower_uk(s);
    for (auto w : {" клас", "дітей", "дитяч", "дітям", "казк", "школ", "зно", "нмт", "вчися вухами", "малюк"}) if (l.find(w) != std::string::npos) return true;
    return false;
}
struct Show { std::string name, feed; };
static std::vector<Show> search(const std::string &q) {
    std::vector<Show> o;
    auto r = net::http("GET", "https://itunes.apple.com/search?country=UA&media=podcast&limit=12&term=" + url_encode(q), {}, "", 9000, nullptr, 96 << 10);
    JsonPtr j(r.ok() ? cJSON_Parse(r.body.c_str()) : nullptr);
    if (!r.ok()) ESP_LOGW(TAG, "каталог: %s %d", r.err.c_str(), r.status);
    cJSON *it;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "results")) {
        Show s{jstr(it, "collectionName"), jstr(it, "feedUrl")};
        if (!s.feed.empty() && podcast_lang(s.name) >= 0 && !banned(s.name) && (!school(s.name) || school(q))) o.push_back(s);
    }
    std::stable_sort(o.begin(), o.end(), [](auto &a, auto &b) { return podcast_lang(a.name) > podcast_lang(b.name); });
    return o;
}
static bool load(const Show &s, const std::string &about, State &out) {
    std::string x = net::fetch_some(s.feed, 96 << 10, 8000);
    size_t i = x.find("<item");
    if (i == std::string::npos) { ESP_LOGW(TAG, "%s: стрічка не читається", s.name.c_str()); return false; }
    auto v = podcast_items(x);
    std::string sample = s.name + " " + xml_tag(x.substr(0, i), "description");
    for (auto &e : v) sample += " " + e.title + " " + e.about;
    if (!school(about) && !school(s.name) && !v.empty() && school(v[0].title)) { ESP_LOGI(TAG, "%s: для школярів", s.name.c_str()); return false; }
    if (podcast_lang(sample) <= 0) { ESP_LOGI(TAG, "%s: не українською", s.name.c_str()); return false; }
    v.erase(std::remove_if(v.begin(), v.end(), [](auto &e) { return was(e.url) || banned(e.title + " " + e.about); }), v.end());
    if (v.empty()) { ESP_LOGI(TAG, "%s: немає нових випусків у mp3", s.name.c_str()); return false; }
    const Episode *e = &v[0];
    if (!about.empty() && !mentions(s.name, about)) for (auto &k : v) if (mentions(k.title, about)) { e = &k; break; }
    out = {s.feed, s.name, e->title, e->url, e->about, 0, 0, e->secs};
    return true;
}
static bool find(const std::string &about, State &out) {
    int64_t until = esp_timer_get_time() + 14 * 1000000LL;
    auto fav = cfg::list("podcasts");
    std::vector<std::string> q;
    if (!about.empty()) q.push_back(about);
    else for (size_t n = fav.size(), k = n ? esp_random() % n : 0, i = 0; i < n && i < 3; i++) q.push_back(fav[(k + i) % n]);
    if (q.empty()) q.push_back("історія України");
    for (auto &t : q) {
        int n = 0;
        for (auto &s : search(t)) {
            if (load(s, about, out)) return true;
            if (++n >= 5 || esp_timer_get_time() > until) break;
        }
        if (esp_timer_get_time() > until) break;
    }
    return false;
}
static std::string mins(int s) { return s >= 60 ? std::to_string(s / 60) + " хв" : ""; }

namespace podcast {
void init() {
    JsonPtr j(cJSON_Parse(file_read(PATH).c_str()));
    auto n = [&](const char *k) { cJSON *v = cJSON_GetObjectItem(j, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; };
    cur = {jstr(j, "feed"), jstr(j, "show"), jstr(j, "title"), jstr(j, "url"), jstr(j, "about"), (int64_t)n("pos"), (int)n("sec"), (int)n("secs")};
    cJSON *it;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "heard")) if (cJSON_IsNumber(it)) heard.push_back(it->valuedouble);
}
bool wanted() { return want; }
void pause() { want = false; }
std::string now() { std::lock_guard<std::mutex> l(mx); return cur.url.empty() ? "" : "«" + cur.show + "»: " + cur.title; }
std::string for_prompt() {
    std::lock_guard<std::mutex> l(mx);
    if (cur.url.empty()) return "";
    std::string o = "Останній подкаст: «" + cur.show + "», випуск «" + cur.title + "»";
    if (cur.sec > 5) o += ", зупинилися на " + std::to_string(cur.sec / 60 + 1) + "-й хвилині" + (cur.secs ? " із " + std::to_string(cur.secs / 60) : "") + "; «продовж» чи «грай далі» означає podcast з action resume, «інший випуск» action next, «стоп» action stop";
    return o + ". Про що він: " + utf8_cut(cur.about, 300) + "\n";
}
std::string tool(const cJSON *a, bool dry, bool &start) {
    std::string act = jstr(a, "action"), about = trim(utf8_cut(jstr(a, "about"), 100));
    start = false;
    if (act == "stop") { want = false; return "Подкаст вимкнено, місце запамʼятав. Підтвердь одним словом."; }
    if (!net::online()) return "Немає інтернету, подкаст не ввімкнути. Скажи про це.";
    if (act == "list") {
        std::string o;
        int n = 0;
        if (about.empty()) for (auto &f : cfg::list("podcasts")) o += (o.empty() ? "" : "; ") + f;
        else for (auto &s : search(about)) if (podcast_lang(s.name) > 0 && n++ < 5) o += (o.empty() ? "" : "; ") + s.name;
        return o.empty() ? "Українських подкастів про це не знайшлося." : "Є такі подкасти: " + o + ". Назви два-три.";
    }
    State s;
    { std::lock_guard<std::mutex> l(mx); s = cur; }
    if (act == "resume" && s.url.empty()) act = "play";
    if (act == "next") {
        if (s.feed.empty()) act = "play";
        else {
            std::string old = s.url, show = s.show;
            done(old);
            if (!load({show, s.feed}, "", s)) return "Інших нових випусків у «" + show + "» не знайшлося. Запропонуй інший подкаст.";
        }
    }
    if (act != "next" && act != "resume" && !find(about, s))
        return "Українського подкасту" + (about.empty() ? std::string() : " про «" + about + "»") + " зараз не знайшлося. Скажи про це чесно й запропонуй іншу тему.";
    if (!dry) { std::lock_guard<std::mutex> l(mx); cur = s; save(); want = true; }
    start = true;
    std::string m = mins(s.secs);
    return (act == "resume" ? "Продовжуємо «" : "Знайдено: подкаст «") + s.show + "», випуск «" + s.title + "»" + (m.empty() ? "" : ", " + m) +
           ". Він заграє сам, щойно ти договориш: одним коротким реченням назви подкаст і про що випуск. Нічого не питай і більше нічого не кажи.";
}

End run(const std::function<bool()> &stop) {
    State c;
    { std::lock_guard<std::mutex> l(mx); c = cur; }
    ESP_LOGI(TAG, "граю «%s», з %d с", c.title.c_str(), c.sec);
    int64_t at = c.pos, base = at, fed = 0, ms = 0;              // at: байт у файлі, з якого читаємо далі
    const int sec0 = c.sec;
    int fails = 0, bad = 0, gaps0 = audio::gaps();
    std::vector<char> in(4096);
    std::vector<int16_t> pcm, out;
    Resampler rs;
    End res = End::Failed;
    // Запас у буфері ще не прозвучав: продовжувати треба з того, що людина справді чула
    auto place = [&] {
        int ahead = audio::buffered_ms();
        if (ms <= 0) return;
        c.pos = std::max(base, at - fed * std::min<int64_t>(ahead, ms) / ms);
        c.sec = sec0 + (ms - std::min<int64_t>(ahead, ms)) / 1000;
    };
    bool halt = false, end = false;
    audio::resume();
    while (!halt && !end && fails < 5) {
        if (stop()) { halt = true; break; }
        net::Stream s;
        Mp3Stream dec;
        if (!s.open(c.url, at, [&] { return halt = halt || stop(); }) || !dec.ok()) {
            if (halt) break;
            ESP_LOGW(TAG, "%s", s.err.c_str());
            fails++;
            for (int i = 0; i < 20 && !(halt = halt || stop()); i++) vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (s.start != at) { at = base = s.start; fed = ms = 0; }  // сервер не вміє з середини
        int64_t skip = 0;
        bool head = at == 0;
        size_t have = 0;
        for (;;) {
            if (stop()) { halt = true; break; }
            int n = s.read(in.data() + have, in.size() - have);
            if (n == net::Stream::WAIT) { place(); continue; }
            if (n < 0) { fails++; ESP_LOGW(TAG, "обрив на %lld, продовжую", at); break; }
            if (n == 0 && !have) { end = true; break; }
            have += n;
            if (head) {
                if (have < 10 && n) continue;
                head = false;
                skip = id3_size((uint8_t *)in.data(), have);
                if (skip > 60000) { at = base = skip; break; }   // велика обкладинка: просимо файл одразу після неї
            }
            size_t cut = std::min<int64_t>(skip, have);
            skip -= cut;
            pcm.clear(); out.clear();
            if (have > cut) {
                if (!dec.feed((uint8_t *)in.data() + cut, have - cut, pcm) && ++bad > 200) { ESP_LOGE(TAG, "звук не декодується"); fails = 5; break; }
                if (!pcm.empty()) { bad = 0; fails = 0; rs.rate(dec.rate); rs.push(pcm.data(), pcm.size(), out); }
            }
            at += have;
            if (cut) base = at; else { fed += have; ms += out.size() / 16; }
            have = 0;
            if (!out.empty() && !audio::play(out.data(), out.size())) { stop(); halt = true; break; }
            place();
        }
    }
    if (end) {                                                   // дослухати те, що в буфері
        while (!halt && audio::playing()) { if (stop()) { halt = true; break; } place(); vTaskDelay(pdMS_TO_TICKS(30)); }
        if (!halt) { res = End::Finished; c.pos = 0; c.sec = 0; }
    }
    if (halt) { res = End::Stopped; audio::stop(); }
    ESP_LOGI(TAG, "%s на %d с, запинок %d", halt ? "зупинено" : end ? "дослухали" : "не вийшло", c.sec, audio::gaps() - gaps0);
    std::lock_guard<std::mutex> l(mx);
    if (cur.url == c.url) { cur.pos = c.pos; cur.sec = c.sec; if (res == End::Finished) done(c.url); save(); }
    if (res != End::Stopped) want = false;
    return res;
}
}
