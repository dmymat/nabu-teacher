#include "skills.h"
#include "ai.h"
#include "alarm.h"
#include "config.h"
#include "display.h"
#include "memory.h"
#include "news.h"
#include "podcast.h"
#include "reminders.h"
#include "text.h"
#include "topics.h"
#include <algorithm>
#include <esp_log.h>
#include <cstring>
#include <esp_timer.h>

static const char *TAG = "skills";
static int64_t hush, asked_all;
int64_t skills::hush_until() { return hush; }

// BLOCKING: модель чекає на відповідь, а не вигадує її. "live" = лише для живої розмови
static const char SPEC[] = R"([
{"name":"correct_mistake","live":1,"description":"Записати в зошит безсумнівну помилку: слово не українською, суржик, хибне значення слова, відмінок чи керування. Правильний вислів, який можна сказати інакше чи багатше («Як справи?»), не помилка: не викликай. Викликай щоразу, коли виправляєш. Лайку, імена й назви не записуй.","parameters":{"type":"OBJECT","properties":{"wrong":{"type":"STRING","description":"дослівно, як сказала людина, 1-4 слова"},"right":{"type":"STRING","description":"правильна форма, 1-4 слова"},"why":{"type":"STRING","description":"коротке правило українською"}},"required":["wrong","right","why"]}},
{"name":"practice_result","live":1,"description":"Людина спробувала вжити форму зі списку на повторення або щойно виправлену.","parameters":{"type":"OBJECT","properties":{"word":{"type":"STRING","description":"правильна форма, як у списку"},"ok":{"type":"BOOLEAN","description":"чи вжила правильно"}},"required":["word","ok"]}},
{"name":"remember_fact","live":1,"description":"Запамʼятати про людину те, що матиме значення і через місяць: імʼя, рідні, робота, мрії, захоплення, важливі плани, ставлення до чогось. НЕ записуй: разові запитання (погода, курс, час, дорога), жарти, лайку, перевірки, настрій хвилини.","parameters":{"type":"OBJECT","properties":{"fact":{"type":"STRING","description":"одне речення від третьої особи"},"importance":{"type":"INTEGER","description":"3 = головне про людину, 2 = корисне"},"days":{"type":"INTEGER","description":"для тимчасового (поїздка, іспит): через скільки днів втратить сенс"}},"required":["fact","importance"]}},
{"name":"topic","behavior":"BLOCKING","description":"Викликай і тоді, коли назвали лише галузь («щось про моду»). Нова розмова на одну з цікавих для людини тем: психологія, мистецтво, таємниці, економіка, космос та інші. Викликай, коли людина хоче поговорити про щось цікаве, нудьгує, каже «скажи щось» чи «розкажи щось», не знає, про що говорити, просить щось пояснити чи навчити або погодилася на запропоновану тему. Викликай мовчки, до будь-яких слів: загадку дасть план, своєї не вигадуй.","parameters":{"type":"OBJECT","properties":{"about":{"type":"STRING","description":"якнайконкретніше те, про що людина згадала («Місяць», «інфляція»), або назва галузі. Нудно, хоче чогось цікавого чи іншого: порожньо, тему обере план"}}}},
{"name":"web_search","behavior":"BLOCKING","description":"Пошук в інтернеті: подробиці новин, ціни, події, посади, адреси, будь-який факт, у якому ти не певен. Не обіцяй пошукати, а одразу викликай.","parameters":{"type":"OBJECT","properties":{"query":{"type":"STRING","description":"повний самодостатній запит"}},"required":["query"]}},
{"name":"recall","behavior":"BLOCKING","description":"Згадати минулі розмови: «про що ми говорили», «памʼятаєш, я казала…», «що було минулого тижня». Викликай завжди, коли питають про минуле спілкування: з голови не відповідай.","parameters":{"type":"OBJECT","properties":{"about":{"type":"STRING","description":"1-2 ключові слова в називному відмінку; порожньо = останні розмови"}}}},
{"name":"news","behavior":"BLOCKING","description":"Свіжі заголовки: «що нового у світі», новини науки чи культури, що сталося цього дня в історії.","parameters":{"type":"OBJECT","properties":{"about":{"type":"STRING","description":"«що нового», «новини», «що у світі» = головне; інакше наука, культура, економіка, техніка, життя, цей день або конкретна тема; порожньо = усього потроху"}}}},
{"name":"encyclopedia","behavior":"BLOCKING","description":"Українська Вікіпедія: хто це, що це, коли й чому, біографії, місця, поняття. Швидко й докладно; бери її для сталих знань, а web_search для того, що змінюється.","parameters":{"type":"OBJECT","properties":{"query":{"type":"STRING","description":"назва статті або 1-4 слова"}},"required":["query"]}},
{"name":"weather","behavior":"BLOCKING","description":"Погода зараз і прогноз на 3 дні","parameters":{"type":"OBJECT","properties":{"place":{"type":"STRING","description":"місто, називний відмінок"}},"required":["place"]}},
{"name":"exchange_rate","behavior":"BLOCKING","description":"Офіційний курс гривні від Національного банку на сьогодні","parameters":{"type":"OBJECT","properties":{"currency":{"type":"STRING","description":"код валюти: USD, EUR, PLN"}},"required":["currency"]}},
{"name":"set_volume","behavior":"BLOCKING","description":"Змінити гучність твого голосу: «говори голосніше», «тихіше», «гучність пʼятдесят».","parameters":{"type":"OBJECT","properties":{"step":{"type":"STRING","enum":["louder","much_louder","quieter","much_quieter"],"description":"якщо числа не назвали"},"level":{"type":"INTEGER","description":"0-100, якщо назвали число; максимум = 100"}}}},
{"name":"set_initiative","behavior":"BLOCKING","description":"Наскільки часто ти озиваєшся першим: «говори до мене частіше», «озивайся раз на годину», «не починай розмову сам».","parameters":{"type":"OBJECT","properties":{"mode":{"type":"STRING","enum":["talk","signal","off"],"description":"talk = заговорювати, signal = лише тихий сигнал, off = не озиватися"},"step":{"type":"STRING","enum":["more","less"],"description":"частіше чи рідше"},"every_min":{"type":"INTEGER","description":"через скільки хвилин тиші, якщо назвали час"}}}},
{"name":"air_alerts","behavior":"BLOCKING","description":"Повітряна тривога: увімкнути чи вимкнути голосові сповіщення про неї або сказати, чи є вона зараз.","parameters":{"type":"OBJECT","properties":{"mode":{"type":"STRING","enum":["on","off","status"]}},"required":["mode"]}},
{"name":"timer","behavior":"BLOCKING","description":"Таймер: «засічи десять хвилин», «скільки лишилося?», «скасуй таймер».","parameters":{"type":"OBJECT","properties":{"action":{"type":"STRING","enum":["set","list","cancel"]},"minutes":{"type":"NUMBER","description":"для set; пів години = 30, півтори хвилини = 1.5"},"seconds":{"type":"NUMBER"},"text":{"type":"STRING","description":"для чого таймер, якщо сказали: «макарони»"},"all":{"type":"BOOLEAN","description":"для cancel: скасувати всі"}},"required":["action"]}},
{"name":"reminder","behavior":"BLOCKING","description":"Нагадування вголос у призначений час: «нагадай завтра о девʼятій подзвонити мамі», «щодня о восьмій нагадуй про ліки», «що ти маєш нагадати?», «скасуй нагадування про…». Поточні дату й час знаєш із вказівок. Не сказали годину, спершу перепитай.","parameters":{"type":"OBJECT","properties":{"action":{"type":"STRING","enum":["add","list","cancel"]},"text":{"type":"STRING","description":"про що, коротко, так, щоб звучало після слова «Нагадую:»: «подзвонити мамі»"},"when":{"type":"STRING","description":"місцевий час у вигляді 2026-12-31 09:00; для повторюваного перший раз"},"in_minutes":{"type":"NUMBER","description":"якщо сказали «за годину», «через двадцять хвилин», «відклади»: замість when"},"repeat":{"type":"STRING","enum":["none","daily","weekdays","weekly"]},"all":{"type":"BOOLEAN","description":"для cancel: скасувати всі"}},"required":["action"]}},
{"name":"podcast","behavior":"BLOCKING","description":"Увімкнути український подкаст: «увімкни подкаст про історію», «постав щось послухати», «продовж подкаст», «інший випуск», «вимкни подкаст», «які є подкасти про кіно?». Викликай одразу, без запитань.","parameters":{"type":"OBJECT","properties":{"action":{"type":"STRING","enum":["play","resume","next","stop","list"],"description":"play = знайти й увімкнути; resume = далі з того самого місця; next = інший випуск того самого подкасту"},"about":{"type":"STRING","description":"назва подкасту або 1-3 слова теми українською, називний відмінок; порожньо = щось з улюблених"}},"required":["action"]}},
{"name":"abilities","behavior":"BLOCKING","description":"Що ти вмієш: «що ти вмієш?», «чим можеш допомогти?», «які в тебе функції?», «як тобою користуватися?», «як увімкнути…?». Викликай завжди, з голови не відповідай.","parameters":{"type":"OBJECT","properties":{"about":{"type":"STRING","description":"якщо питають про щось одне: подкасти, нагадування, гучність; інакше порожньо"}}}},
{"name":"quiet_for","description":"Людина зайнята або просить поки не турбувати: якийсь час не озиватися першим. Для «ніколи не починай сам» є set_initiative.","parameters":{"type":"OBJECT","properties":{"minutes":{"type":"INTEGER"}},"required":["minutes"]}},
{"name":"forget","behavior":"BLOCKING","description":"Людина просить щось забути, не памʼятати, стерти. Викликай одразу, не відмовляй і не розпитуй навіщо.","parameters":{"type":"OBJECT","properties":{"scope":{"type":"STRING","enum":["about","last","all"],"description":"about = про щось певне; last = щойно сказане; all = геть усе про людину"},"about":{"type":"ARRAY","items":{"type":"STRING"},"description":"для about: 1-3 ключові слова в називному відмінку, кожне окремо; лише ті, що точно вказують на тему, без загальних"},"confirmed":{"type":"BOOLEAN","description":"для all: людина щойно підтвердила, що стерти треба все"}},"required":["scope"]}},
{"name":"close_topic","behavior":"BLOCKING","description":"Закрити тему назавжди: «не говори зі мною про…», «ця тема мені неприємна».","parameters":{"type":"OBJECT","properties":{"topic":{"type":"STRING","description":"1-3 слова в називному відмінку"}},"required":["topic"]}},
{"name":"open_topic","behavior":"BLOCKING","description":"Зняти заборону з теми, коли людина сама цього просить.","parameters":{"type":"OBJECT","properties":{"topic":{"type":"STRING"}},"required":["topic"]}},
{"name":"end_conversation","live":1,"description":"Завершити розмову, коли людина прощається або просить замовкнути. Спершу коротко попрощайся.","parameters":{"type":"OBJECT","properties":{}}}
])";

static void lower_types(cJSON *o) {                              // Gemini Live пише типи великими, решта малими
    cJSON *it;
    cJSON_ArrayForEach(it, o) {
        if (it->string && !strcmp(it->string, "type") && cJSON_IsString(it)) for (char *c = it->valuestring; *c; c++) *c = tolower(*c);
        lower_types(it);
    }
}
cJSON *skills::for_live() {
    cJSON *a = cJSON_Parse(SPEC), *it;
    cJSON_ArrayForEach(it, a) cJSON_DeleteItemFromObject(it, "live");
    return a;
}
cJSON *skills::for_chat() {
    cJSON *o = cJSON_CreateArray();
    for (JsonPtr a(cJSON_Parse(SPEC)); cJSON_GetArraySize(a);) {
        cJSON *f = cJSON_DetachItemFromArray(a, 0);
        if (cJSON_GetObjectItem(f, "live")) { cJSON_Delete(f); continue; }
        cJSON_DeleteItemFromObject(f, "behavior");
        lower_types(f);
        cJSON *t = cJSON_CreateObject();
        cJSON_AddStringToObject(t, "type", "function"); cJSON_AddItemToObject(t, "function", f);
        cJSON_AddItemToArray(o, t);
    }
    return o;
}

static int num(const cJSON *a, const char *k, int def) { cJSON *v = cJSON_GetObjectItem(a, k); return cJSON_IsNumber(v) ? v->valueint : def; }
static std::string volume(const cJSON *a, bool dry) {
    int was = cfg::num("volume"), v = num(a, "level", -1);
    v = v >= 0 ? std::clamp(v, 5, 100) : volume_step(was, jstr(a, "step"));
    if (!dry) cfg::tweak("volume", std::to_string(v));
    return "Гучність була " + std::to_string(was) + ", тепер " + std::to_string(v) + " зі 100" + (v >= 100 ? ", це максимум" : v <= 5 ? ", це найтихіше" : "") +
           ". Одним коротким реченням спитай, чи так добре.";
}
static std::string initiative(const cJSON *a, bool dry) {
    std::string m = jstr(a, "mode"), st = jstr(a, "step");
    int mode = m == "talk" ? 2 : m == "signal" ? 1 : m == "off" ? 0 : cfg::num("proactive");
    int every = std::max(10, cfg::num("proactive_min")), times = std::max(1, cfg::num("proactive_max"));
    if (st == "more") { every = std::max(15, every / 2); times = std::min(12, times + 2); if (m.empty() && mode < 2) mode = 2; }
    if (st == "less") { every = std::min(720, every * 2); times = std::max(1, times - 1); }
    if (int e = num(a, "every_min", 0); e > 0) { every = std::clamp(e, 10, 1440); times = std::max(times, std::min(12, 720 / every)); if (m.empty() && mode < 1) mode = 2; }
    if (!dry) {
        cfg::tweak("proactive", std::to_string(mode)); cfg::tweak("proactive_min", std::to_string(every)); cfg::tweak("proactive_max", std::to_string(times));
        if (mode) hush = 0;
    }
    if (!mode) return "Більше не озиваєшся першим, доки не попросять. Скажи це одним реченням.";
    return std::string(mode == 2 ? "Озиватимешся першим" : "Подаватимеш лише тихий сигнал") + " після " + std::to_string(every) + " хвилин тиші, до " + std::to_string(times) +
           " разів на день, лише вдень і коли хтось поруч. Підтвердь одним коротким реченням.";
}
static std::string forget(const cJSON *a, bool dry) {
    std::string scope = jstr(a, "scope");
    int64_t now = esp_timer_get_time();
    if (scope == "all") {                                        // стерти все: лише після окремого «так»
        if (!cJSON_IsTrue(cJSON_GetObjectItem(a, "confirmed")) || !asked_all || now - asked_all > 90 * 1000000LL) {
            asked_all = now;
            return "Ще нічого не стерто. Перепитай: справді забути геть усе, разом із зошитом помилок і уроками? Лише якщо людина скаже «так», виклич forget ще раз із confirmed=true.";
        }
        asked_all = 0;
        if (!dry) { memory::forget_all(); topics::forget_all(); }
        return "Стерто все. Скажи про це одним реченням і почни знайомство наново.";
    }
    if (scope == "last") return (dry ? "" : memory::forget_last()) + " Коротко скажи, що забуто, і зміни тему. Сказаного більше не згадуй.";
    std::vector<std::string> w;
    cJSON *it, *l = cJSON_GetObjectItem(a, "about");
    cJSON_ArrayForEach(it, l) if (cJSON_IsString(it)) w.push_back(it->valuestring);
    if (cJSON_IsString(l)) w.push_back(l->valuestring);
    if (w.empty()) return "Не зрозуміло, що забути. Перепитай одним реченням.";
    if (dry) return "Стерто.";
    for (auto &x : w) topics::forget(x);
    return memory::forget(w) + " Коротко скажи, що забуто, не повторюючи подробиць, і більше цього не згадуй.";
}
static std::string topic_ban(const std::string &t0, bool close, bool dry) {
    std::string t = utf8_cut(trim(t0), 80), all;
    std::replace(t.begin(), t.end(), ',', ' '); std::replace(t.begin(), t.end(), '\n', ' ');
    if (words_of(t).empty()) return "Не зрозуміло, яка тема. Перепитай.";
    bool had = false;
    for (auto &x : cfg::list("closed_topics")) {
        bool same = lower_uk(x) == lower_uk(t) || (!close && (mentions(x, t) || mentions(t, x)));
        had = had || same;
        if (!same || close) all += (all.empty() ? "" : ", ") + x;
    }
    if (close && !had) all += (all.empty() ? "" : ", ") + t;
    if (!dry) { cfg::tweak("closed_topics", all); if (close && mentions(topics::question(topics::current()) + topics::current(), t)) topics::close(); }
    if (!close) return had ? "Тему знову можна обговорювати." : "Такої закритої теми не було.";
    return "Тему закрито. Скажи одним теплим реченням, що більше її не торкатимешся, не питай чому й запропонуй щось інше.";
}

static std::string abilities(const std::string &about) {
    static const char *A[][2] = {
        {"розмова й цікаві історії", "розмова, тема, історія: «розкажи щось цікаве», «поговорімо про моду», «давай про інше», «не говори зі мною про…»; закінчити «до побачення»"},
        {"українська мова", "українська мова, помилка, урок, переклад: сам підказує правильний варіант, ще «як українською сказати…», «чому так правильно?»"},
        {"подкасти", "подкаст, послухати: «увімкни подкаст про історію», «які є подкасти про кіно?», «продовж подкаст», «інший випуск»; зупинити: «Okay Nabu» і «вимкни подкаст» або кнопка"},
        {"таймери й нагадування", "таймер, нагадування, будильник: «засічи десять хвилин», «нагадай завтра о девʼятій подзвонити мамі», «щодня о восьмій нагадуй про ліки», «відклади», «скасуй таймер»"},
        {"погода, повітря, сонце, магнітні бурі, світло й тривоги", "погода, повітря, сонце, захід, магнітна буря, світло, відключення, тривога: «яка завтра погода?», «о котрій заходить сонце?», «чи буде магнітна буря?», «коли вимкнуть світло?», «вимкни сповіщення про тривоги»"},
        {"новини, енциклопедія, пошук і курс валют", "новини, пошук, енциклопедія, курс, валюта: «що нового у світі?», «хто така Леся Українка?», «який курс євро?»"},
        {"памʼять", "памʼять, забути, минула розмова: «запамʼятай, що…», «про що ми говорили вчора?», «забудь про…»"},
        {"гучність і вдача", "гучність, голос, тиша: «говори голосніше», «гучність сорок», «озивайся раз на годину», «не турбуй мене дві години»"}};
    std::string all, some;
    for (auto &a : A) {
        std::string l = std::string("- ") + a[0] + ". " + (strchr(a[1], ':') + 2) + "\n";
        all += l;
        if (!about.empty() && mentions(std::string(a[0]) + " " + a[1], about)) some += l;
    }
    if (!some.empty()) return some + "Поясни саме це двома реченнями й дай одну-дві фрази для прикладу.";
    return all + "Повний перелік є на nabu.local, вкладка «Що вміє».\nРозкажи живо, трьома-чотирма реченнями: назви пʼять-шість найкорисніших умінь і дві-три фрази для прикладу. Не зачитуй усього списку й нічого не додавай від себе.";
}

skills::Result skills::run(const std::string &n, const cJSON *a, bool dry) {
    ESP_LOGI(TAG, "%s %s", n.c_str(), utf8_cut(json_print(a), 180).c_str());
    if (n == "correct_mistake") { if (!dry) memory::add_fix({jstr(a, "wrong"), jstr(a, "right"), jstr(a, "why")}); return {}; }
    if (n == "practice_result") {
        bool ok = cJSON_IsTrue(cJSON_GetObjectItem(a, "ok"));
        if (!dry) { memory::practice(jstr(a, "word"), ok); if (ok) display::mood("proud"); }
        return {};
    }
    if (n == "remember_fact") { if (!dry) memory::add_fact(jstr(a, "fact"), num(a, "importance", 2), num(a, "days", 0)); return {}; }
    if (n == "quiet_for") { if (!dry) hush = esp_timer_get_time() + std::clamp(num(a, "minutes", 60), 10, 24 * 60) * 60000000LL; return {"Добре, не турбуватимеш."}; }
    if (n == "end_conversation") return {};
    if (n == "set_volume") return {volume(a, dry), false};
    if (n == "set_initiative") return {initiative(a, dry), false};
    if (n == "air_alerts") {
        std::string m = jstr(a, "mode");
        if (m == "status") return {siren::text(), false};
        if (!dry) cfg::tweak("alerts", m == "on" ? "1" : "0");
        return {m == "on" ? "Увімкнено: скажеш уголос про тривогу й відбій. Підтвердь одним реченням." : "Вимкнено: про тривоги більше не казатимеш. Підтвердь одним реченням.", false};
    }
    if (n == "abilities") return {abilities(jstr(a, "about")), false};
    if (n == "timer" || n == "reminder") return {reminders::tool(n, a, dry), false};
    if (n == "podcast") { bool go; std::string t = podcast::tool(a, dry, go); return {t, false, go}; }
    if (n == "forget") return {forget(a, dry), false};
    if (n == "close_topic" || n == "open_topic") return {topic_ban(jstr(a, "topic"), n == "close_topic", dry), false};
    if (n == "topic") { if (!dry) display::mood("happy"); return {topics::start(jstr(a, "about"), dry) + "Почни одразу з зачину й першої думки, 2-3 речення, без вступу й без «хочеш дізнатися?».", false}; }
    if (n == "recall") return {memory::recall(jstr(a, "about")), false};
    if (n == "news") return {news::text(jstr(a, "about")), false};
    return {ai::tool(n, a), false};
}
