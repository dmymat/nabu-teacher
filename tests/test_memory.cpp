// Памʼять, теми й інструменти на ПК: налаштування, мережа й модель підмінені
#include "../main/ai.h"
#include "../main/alarm.h"
#include "../main/alarm_logic.h"
#include "../main/power_logic.h"
#include "../main/config.h"
#include "../main/display.h"
#include "../main/memory.h"
#include "../main/net.h"
#include "../main/news.h"
#include "../main/log_filter.h"
#include "../main/podcast.h"
#include "../main/podcast_logic.h"
#include "../main/reminders.h"
#include "../main/resampler.h"
#include "../main/sky_logic.h"
#include "../main/skills.h"
#include "../main/text.h"
#include "../main/topics.h"
#include <cmath>
#include <cstdio>
#include <ctime>
#include <esp_timer.h>
#include <map>

int64_t fake_us = 1000000;
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::map<std::string, std::string> files, conf = {{"volume", "36"}, {"proactive", "2"}, {"proactive_min", "120"}, {"proactive_max", "3"}, {"closed_topics", ""}, {"topic_fields", "фізика, економіка"}};
static std::string model_says, model_heard, all_heard;
std::string file_read(const char *p) { return files[p]; }
bool file_write(const char *p, const std::string &d) { files[p] = d; return true; }
std::string json_print(const cJSON *j) { char *s = cJSON_PrintUnformatted(j); std::string o = s ? s : ""; cJSON_free(s); return o; }
std::string jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
std::string cfg::str(const char *k) { return conf[k]; }
int cfg::num(const char *k) { return atoi(conf[k].c_str()); }
void cfg::tweak(const char *k, const std::string &v) { conf[k] = v; }
std::vector<std::string> cfg::list(const char *k) { std::vector<std::string> o; std::string c; for (char x : conf[k] + ",") if (x == ',' || x == '\n') { if (!trim(c).empty()) o.push_back(trim(c)); c.clear(); } else c += x; return o; }
std::string ai::article(const std::string &t, const Cancel &) { return t == "Вигадка" ? "" : t + "\nстаття про це"; }
std::string news::text(const std::string &a) { return "news " + a; }
std::string news::fresh(int) { return "- Слони саджають ліси\n"; }
std::string siren::text() { return "тривоги немає"; }
std::string podcast::tool(const cJSON *, bool, bool &go) { go = true; return "podcast"; }
void display::mood(const std::string &) {}
std::string ai::tool(const std::string &n, const cJSON *) { return "tool " + n; }
bool ai::chat(cJSON *m, std::string &a, bool, const Cancel &, const char *) { model_heard = json_print(m); all_heard += model_heard; a = model_says; return !a.empty(); }
net::Resp net::http(const char *, const std::string &, const Headers &, const std::string &, int, const std::function<bool()> &, size_t) { return {}; }

static std::string run(const char *n, const char *json, bool dry = false) { JsonPtr j(cJSON_Parse(json)); return skills::run(n, j, dry).text; }
static bool has(const std::string &s, const char *w) { return s.find(w) != std::string::npos; }

static std::string at_local(int64_t t) { time_t x = t; tm y; localtime_r(&x, &y); char b[32]; strftime(b, sizeof b, "%Y-%m-%d %H:%M", &y); return b; }
static void test_new() {
    setenv("TZ", "EET-2EEST,M3.5.0/3,M10.5.0/4", 1); tzset();
    // нагадування
    int64_t now = time(nullptr);
    reminders::init();
    CHECK(run("timer", R"({"action":"set","minutes":10,"text":"макарони"})").find("10 хв") != std::string::npos);
    CHECK(run("timer", R"({"action":"list"})").find("макарони") != std::string::npos);
    CHECK(run("timer", R"({"action":"set"})").find("Перепитай") != std::string::npos);
    CHECK(!reminders::due());
    CHECK(run("reminder", ("{\"action\":\"add\",\"text\":\"подзвонити мамі\",\"when\":\"" + at_local(now + 86400) + "\"}").c_str()).find("завтра") != std::string::npos);
    CHECK(run("reminder", ("{\"action\":\"add\",\"text\":\"ліки\",\"when\":\"" + at_local(now - 3600) + "\"}").c_str()).find("минув") != std::string::npos);
    CHECK(run("reminder", ("{\"action\":\"add\",\"text\":\"ліки\",\"repeat\":\"daily\",\"when\":\"" + at_local(now - 3600) + "\"}").c_str()).find("щодня") != std::string::npos);
    CHECK(run("reminder", R"({"action":"add","text":"щось"})").find("Спитай") != std::string::npos);
    CHECK(run("reminder", R"({"action":"cancel"})").find("Перепитай") != std::string::npos);
    CHECK(run("reminder", R"({"action":"cancel","text":"мама"})").find("подзвонити") != std::string::npos || run("reminder", R"({"action":"cancel","text":"подзвонити"})").find("Скасовано") != std::string::npos);
    CHECK(reminders::json().find("ліки") != std::string::npos);
    std::string kept = reminders::json();
    reminders::init();
    CHECK(reminders::json() == kept);                            // пережило перезапуск
    files["/data/reminders.json"] = "[{\"id\":5,\"at\":" + std::to_string(now - 5) + ",\"text\":\"ліки\",\"repeat\":\"daily\",\"timer\":false},{\"id\":6,\"at\":" + std::to_string(now - 7200) + ",\"text\":\"\",\"repeat\":\"\",\"timer\":true}]";
    reminders::init();
    reminders::Item i; int late;
    CHECK(reminders::due() && reminders::take(i, late) && i.text == "ліки" && late < 10);      // старий таймер мовчки зник
    CHECK(reminders::speech(i, late) == "Нагадую: ліки." && !reminders::due() && !reminders::take(i, late));
    CHECK(reminders::for_prompt().find("Щойно спрацювало нагадування") != std::string::npos && reminders::json().find("daily") != std::string::npos);
    reminders::again(i, 5);
    CHECK(reminders::json().find("\"rings\":1") != std::string::npos);
    int64_t t = reminders::parse_when("2026-03-28T09:00");       // ніч переходу на літній час: година та сама
    CHECK(t && at_local(reminders::next_time(t, "daily", t)) == "2026-03-29 09:00" && reminders::next_time(t, "daily", t) - t == 82800);
    CHECK(at_local(reminders::next_time(reminders::parse_when("2026-12-25 08:00"), "weekdays", reminders::parse_when("2026-12-25 08:00"))) == "2026-12-28 08:00");
    CHECK(!reminders::parse_when("2026-02-31 09:00") && !reminders::parse_when("завтра"));
    // у публічний журнал не потрапляє особисте
    std::string lg = log_public("I (1) live: людина: секрет\nW (2) live: gemini-4-live: HTTP 429 quota key TESTKEY1234567890abcdefXYZ\nE (3) app: минуле падіння: задача app, IllegalInstruction: 42001234 4200abcd\nW (4) topics: модель: Марія\n"
        "W (5) info: https://api.open-meteo.com/v1/forecast?latitude=12.34: немає звʼязку 0\nE (6) net: хост 10.0.0.27 aa:bb:cc:dd:ee:ff\nE (7) net: хост 10.0.0.27 aa:bb:cc:dd:ee:ff\nW (8) ai: Марія сказала «таємницю» з a@b.com\nN (9) app: причина запуску: живлення (1)\nW (10) wifi: MyHome\n", {"Марія", ""});
    for (auto x : {"секрет", "TESTKEY", "Марія", "latitude", "10.0.0", "aa:bb", "таємницю", "a@b", "MyHome", "live: людина"}) CHECK(lg.find(x) == std::string::npos);
    for (auto x : {"gemini-4-live: HTTP 429 quota", "42001234 4200abcd", "ще 1 разів", "причина запуску: живлення", "api.open-meteo.com"}) CHECK(lg.find(x) != std::string::npos);
    { std::string x = run("abilities", "{}"), y = run("abilities", R"({"about":"подкасти"})");
      CHECK(x.find("таймери") != std::string::npos && x.find("nabu.local") != std::string::npos && y.find("інший випуск") != std::string::npos && y.find("курс євро") == std::string::npos); }
    // повітря й бурі
    CHECK(air_text(18, 7).find("добра") != std::string::npos && air_text(75, 40).find("зачинити") != std::string::npos);
    CHECK(utc_epoch(2027, 1, 1, 18) == 1798826400);
    int64_t m = utc_epoch(2026, 12, 29, 22), mid[4] = {m, m + 86400, m + 2 * 86400, m + 3 * 86400};
    auto st = storm_text({{m + 7200, 2.33}, {m + 18000, 3}, {m + 86400 + 39600, 5.67}, {m + 2 * 86400 + 7200, 4.33}}, m + 8000, mid);
    CHECK(st.find("Очікується буря: завтра помірна буря близько 11:00.") == 0 && st.find("зараз спокійно, Kp 2") != std::string::npos && st.find("завтра найбільше Kp 6, помірна буря близько 11:00") != std::string::npos && st.find("післязавтра найбільше Kp 4") != std::string::npos);
    // подкасти
    auto v = podcast_items("<channel><title>x</title><item><title><![CDATA[Київ &amp; річка]]></title><enclosure length='1' type=\"audio/mpeg\" url=\"https://a.b/c.mp3?x=1&amp;y=2\"/><itunes:duration>1:02:03</itunes:duration></item><item><title>відео</title><enclosure url=\"https://a/b.m4a\" type=\"audio/mp4\"/></item><item><title>обрізано");
    CHECK(v.size() == 1 && v[0].title == "Київ & річка" && v[0].url == "https://a.b/c.mp3?x=1&y=2" && v[0].secs == 3723);
    CHECK(podcast_lang("Історія України") > 0 && podcast_lang("Попы и культура") < 0 && podcast_lang("Культура дизайну") == 0);
    uint8_t id[10] = {'I', 'D', '3', 3, 0, 0, 0, 0, 2, 1};
    CHECK(id3_size(id, 10) == 267 && id3_size((const uint8_t *)"abcdefghijk", 11) == 0);
    // перетворення частоти: корисний тон цілий, зависокий зникає, шматки не чути
    for (int rate : {44100, 48000, 22050}) for (int hz : {1000, 5000, 10500}) {
        if (hz * 2 > rate) continue;
        Resampler r; std::vector<int16_t> in(rate), out;
        for (int k = 0; k < rate; k++) in[k] = 12000 * sin(2 * M_PI * hz * k / rate);
        r.rate(rate);
        for (size_t p = 0; p < in.size(); p += 1152) r.push(&in[p], std::min<size_t>(1152, in.size() - p), out);
        CHECK(std::abs((int)out.size() - 16000) < 40);
        double c = 0, s = 0, e = 0; int n = 0;
        for (int k = 2000; k < 14000; k++, n++) { c += out[k] * cos(2 * M_PI * hz * k / 16000); s += out[k] * sin(2 * M_PI * hz * k / 16000); e += (double)out[k] * out[k]; }
        double amp = 2 * hypot(c, s) / n, rest = sqrt(std::max(0.0, e / n - amp * amp / 2));
        if (hz < 8000) CHECK(amp > 11000 && amp < 12600 && rest < 90); else CHECK(sqrt(e / n) < 90);
    }
}
int main() {
    test_new();
    // стара памʼять, де факти були рядками
    files["/data/memory.json"] = R"({"facts":["Людина цікавиться курсом валют.","Людина планує відвідати театр драми."],"fixes":[{"w":"хуй","r":"хай","n":1},{"w":"приймати участь","r":"брати участь","n":2,"t":1,"d":1}],"sums":[],"turns":[]})";
    memory::init();
    CHECK(has(memory::to_json(), "\"i\":2") && has(memory::for_prompt(), "театр"));
    CHECK(!has(memory::for_prompt(), "хуй") && has(memory::for_prompt(), "брати участь"));       // лайка не потрапляє в розмову
    memory::lesson_begin();
    CHECK(!memory::add_fact("Людина спитала про погоду", 1) && !memory::add_fact("Людину звати Хуй", 3) && !memory::add_fact("Так", 3));
    CHECK(memory::add_fact("Людина має брата Олега", 3)); CHECK(memory::add_fact("Людина має сестру Олену", 3));
    CHECK(memory::add_fact("Людина їде до Львова", 2, 5));
    memory::add_fix({"пизда", "капець", ""}); CHECK(!has(memory::to_json(), "капець"));
    // підсумок розмови: лише зміни
    memory::apply_reflection(R"(```json {"remember":[{"text":"Людина спитала курс","importance":1},{"text":"Людина захоплюється космосом","importance":2}],"drop":[1],"update":[{"id":2,"text":"Людина була в театрі драми"}],"summary":"Говорили про зорі.","next":"Повторити «брати участь»."} ```)");
    std::string p = memory::for_prompt();
    CHECK(!has(p, "курс") && has(p, "космосом") && has(p, "була в театрі") && has(p, "Говорили про зорі"));
    CHECK(p.find("брата Олега") < p.find("космосом"));                                           // головне попереду
    memory::apply_reflection(R"({"drop":[2,3,4,5,6],"summary":""})");
    CHECK(has(memory::for_prompt(), "брата Олега"));                                             // головне модель сама не стирає
    // «забудь про брата»
    memory::add_turn("user", "Мій брат Олег програміст"); memory::add_turn("assistant", "Цікава робота!");
    CHECK(has(run("forget", R"({"scope":"about","about":["брат"]})"), "Стерто"));
    CHECK(!has(memory::to_json(), "Олег\"") && !has(memory::to_json(), "брат") && has(memory::to_json(), "сестру"));
    CHECK(!memory::add_turn("user", "забудь про брата") && !memory::add_fact("Людина має брата", 3));                 // у цій розмові не повертається
    memory::apply_reflection(R"({"remember":[{"text":"Людина має брата","importance":3}],"summary":"Говорили про брата."})");
    CHECK(!has(memory::to_json(), "брат"));
    memory::lesson_begin(); CHECK(memory::add_fact("Людина має брата Петра", 3));                  // а в новій можна
    memory::add_turn("user", "Я сьогодні програв гроші"); memory::add_turn("assistant", "Буває.");
    run("forget", R"({"scope":"last"})"); CHECK(!has(memory::to_json(), "програв"));
    // «забудь усе»: лише після підтвердження
    memory::lesson_begin(); memory::add_fact("Людина любить каву", 2);
    CHECK(has(run("forget", R"({"scope":"all","confirmed":true})"), "Ще нічого") && has(memory::to_json(), "каву"));
    fake_us += 5000000; CHECK(has(run("forget", R"({"scope":"all"})"), "Ще нічого"));
    fake_us += 5000000; CHECK(has(run("forget", R"({"scope":"all","confirmed":true})"), "Стерто все") && !has(memory::to_json(), "каву"));

    // правильне «Як справи» не помилка, справжні помилки лишаються
    memory::add_fix({"Як справи?", "Як твої справи", ""}); memory::add_fix({"Як справи?", "Розкажи, як твої справи", ""}); CHECK(!has(memory::to_json(), "справи"));
    memory::add_fix({"дякую вас", "дякую вам", ""}); CHECK(has(memory::to_json(), "дякую вас"));
    // тривоги: вмикання голосом і логіка двох джерел
    run("air_alerts", R"({"mode":"on"})"); CHECK(conf["alerts"] == "1"); run("air_alerts", R"({"mode":"off"})"); CHECK(conf["alerts"] == "0");
    { AlarmLogic a; CHECK(a.update(0, false, 0) == 0 && a.update(1, false, 15) == 0 && a.known(20)); CHECK(a.update(1, true, 45) == 1 && a.update(0, false, 60) == 0 && a.on);      // основне ще не наздогнало
      CHECK(a.update(0, true, 90) == 0 && a.update(1, false, 105) == 0 && a.on && a.update(0, false, 120) == -1 && !a.on); }
    { AlarmLogic a; CHECK(a.update(0, true, 0) == 1 && a.update(1, true, 15) == 0 && a.update(1, false, 100) == 0 && a.on && a.update(1, false, 300) == -1); }      // основне замовкло
    { AlarmLogic a; CHECK(a.update(0, true, 0) == 1 && a.update(1, false, 300) == 0 && a.on && a.update(1, false, 700) == -1); }       // запасне тривоги не бачило: чекаємо
    { AlarmLogic a; a.update(0, false, 0); CHECK(a.update(1, true, 15) == 1); for (int t = 30; t < 600; t += 30) CHECK(a.update(0, false, t) == 0); CHECK(a.update(0, false, 640) == -1 && a.update(1, true, 655) == 0 && !a.on); }   // застрягло
    // графік світла
    { PowerDay d; const char *h[] = {"no", "no", "yes", "yes", "yes", "yes", "second"}; for (int i = 0; i < 24; i++) d.hour(i, i < 7 ? h[i] : i == 7 ? "no" : i == 8 ? "first" : i == 20 ? "maybe" : "yes"); d.ok = true;
      CHECK(d.text() == "без світла 00:00–02:00, 06:30–08:30; можливо без світла 20:00–21:00");
      CHECK(d.now(60) == "зараз за графіком світла немає, увімкнуть о 02:00" && d.now(150) == "зараз за графіком світло є, зміниться о 06:30" && d.now(1430) == "зараз за графіком світло є"); }

    // історія розмов
    memory::lesson_begin();
    CHECK(memory::unseen() == 0); memory::add_turn("user", "Мені подобається Рильський"); memory::add_turn("assistant", "Чудовий поет."); CHECK(memory::unseen() == 2);
    memory::apply_reflection(R"({"summary":"Говорили про поета Рильського.","title":"Поезія Рильського","points":["Улюблений вірш про троянди.","Зупинилися на рибалці."],"story":"Любить поезію. Не любить дощу.","next":"Повторити слово «троянда»."})");
    memory::mark_seen(); CHECK(memory::unseen() == 0);
    memory::save(); memory::init(); p = memory::for_prompt();
    CHECK(memory::unseen() == 0 && has(p, "сьогодні о") && has(p, "Поезія Рильського") && has(p, "про троянди") && has(p, "спільна історія: Любить поезію. Не любить дощу.") && has(p, "З мови варто повторити"));
    CHECK(has(run("recall", R"({"about":"троянди"})"), "Рильського") && has(run("recall", R"({"about":""})"), "Рильського") && has(run("recall", R"({"about":"футбол"})"), "нічого немає") && has(run("recall", R"({"about":"Рильський"})"), "людина: Мені"));
    memory::apply_reflection(R"({"story":"Так."})"); CHECK(has(memory::story_text(), "поезію"));                      // загублене давнє не приймаємо
    run("forget", R"({"scope":"about","about":["дощ"]})"); CHECK(memory::story_text() == "Любить поезію.");
    CHECK(memory::from_json(R"({"sums":[]})") && !has(memory::for_prompt(), "Рильського") && has(memory::story_text(), "поезію"));

    // гучність та ініціатива голосом
    run("set_volume", R"({"step":"louder"})"); CHECK(conf["volume"] == "49");
    run("set_volume", R"({"level":0})"); CHECK(conf["volume"] == "5"); run("set_volume", R"({"level":70})", true); CHECK(conf["volume"] == "5");
    run("set_initiative", R"({"step":"more"})"); CHECK(conf["proactive_min"] == "60" && conf["proactive_max"] == "5");
    run("set_initiative", R"({"mode":"off"})"); CHECK(conf["proactive"] == "0");
    run("set_initiative", R"({"every_min":45})"); CHECK(conf["proactive"] == "2" && conf["proactive_min"] == "45");
    run("quiet_for", R"({"minutes":120})"); CHECK(skills::hush_until() > fake_us);

    // теми
    topics::init();
    CHECK(topics::to_json() == "[]" && topics::suggest().empty());                                // запасу ще немає
    p = topics::start(""); CHECK((has(p, "Тема «фізика»") || has(p, "Тема «економіка»")) && has(p, "вирішуєш ти") && topics::current().empty());
    CHECK(has(topics::start("Економіка"), "Тема «економіка»") && has(topics::start("щось цікаве"), "вирішуєш ти") && has(topics::start("в'язання"), "Тема «в'язання»"));
    CHECK(has(topics::start("інфляція"), "мільйон") && !topics::current().empty()); topics::close();         // просили певне: є готове
    model_says = R"({"subjects":[{"field":"фізика","article":"Вигадка"},{"field":"фізика","article":"Ковзани"},{"field":"економіка","article":"Камені раї"}],"topics":[{"field":"Фізика","title":"Чому ковзани ковзають","ask":"Скло теж гладеньке, а ковзани на ньому не їдуть. Чому?","steps":["а","б","в","г"]},{"field":"кулінарія","title":"Борщ","ask":"Не обрана тема","steps":["а","б","в"]},{"field":"економіка","title":"Острови Яп","ask":"Гроші, які неможливо зрушити","steps":["а","б","в"]}]})";
    fake_us += 1; CHECK(topics::refill(nullptr) && has(model_heard, "стаття про це") && has(model_heard, "Ковзани") && !has(model_heard, "Вигадка") && has(all_heard, "Слони саджають") && !has(topics::to_json(), "Борщ"));
    CHECK(!topics::suggest().empty() && has(topics::start("фізика"), "ковзани")); std::string first = topics::current(); CHECK(has(topics::for_prompt(), first.c_str()));
    topics::result(false, "Зупинилися на льоді."); topics::close();
    CHECK(has(topics::for_prompt(), "Не договорили") && has(topics::start(first), "Минулого разу"));
    topics::result(true, ""); topics::close();
    for (int i = 0; i < 40; i++) CHECK(topics::suggest() == "Острови Яп");
    conf["topic_fields"] = "фізика"; CHECK(topics::suggest().empty() && has(topics::start(""), "Тема «фізика»")); conf["topic_fields"] = "фізика, економіка";      // зняту тему не чіпає
    run("close_topic", R"({"topic":"економіка"})"); run("close_topic", R"({"topic":"економіка"})"); CHECK(conf["closed_topics"] == "економіка");
    for (int i = 0; i < 10; i++) CHECK(has(topics::start(""), "Тема «фізика»"));
    run("open_topic", R"({"topic":"економіка"})"); CHECK(conf["closed_topics"].empty() && has(topics::to_json(), "Острови Яп"));
    CHECK(!topics::refill(nullptr));                             // щойно складали
    topics::save(); topics::init(); CHECK(has(topics::to_json(), "Острови Яп"));
    // опис інструментів
    JsonPtr l(skills::for_live()), c(skills::for_chat());
    CHECK(cJSON_GetArraySize(l) == 22 && cJSON_GetArraySize(c) == 18 && !has(json_print(c), "STRING") && !has(json_print(l), "\"live\""));
    printf(bad ? "memory: %d failed\n" : "memory: all ok\n", bad);
    return bad != 0;
}
