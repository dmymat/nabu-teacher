#include "../main/face.h"
#include "../main/lesson.h"
#include "../main/presence_logic.h"
#include "../main/speaker.h"
#include "../main/text.h"
#include <cmath>
#include <cstdio>
static int bad = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); bad++; } } while (0)
static void eq(const std::string &a, const std::string &b, int l) { if (a != b) { printf("FAIL :%d\n  got  «%s»\n  want «%s»\n", l, a.c_str(), b.c_str()); bad++; } }
#define EQ(a, b) eq(a, b, __LINE__)
static void dump(Face &f, const char *n) {
    char p[64]; snprintf(p, sizeof p, "out/%s.pbm", n);
    FILE *o = fopen(p, "w"); fprintf(o, "P1 128 64\n");
    for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fprintf(o, "%d ", f.px(x, y));
    fclose(o);
}
int main() {
    {
        auto v = rss_items("<channel><title>Стрічка</title><item><title><![CDATA[Кіт &amp; пес]]></title><link>x</link><description>&lt;p&gt;Вони \n дружать&lt;/p&gt;</description></item><item> <title>Зорі</title> <media:title>Зорі</media:title><media:description type=\"plain\">Їх багато</media:description><description>довге</description></item><item><title>Без змісту</title><description/></item><item><title>обірв", 9);
        CHECK(v.size() == 3 && v[0].first == "Кіт & пес" && v[0].second == "Вони дружать" && v[1].second == "Їх багато" && v[2].second.empty());
        CHECK(is_grim("Ракета влучила в склад") && !is_grim("Кріт виліз на три метри вгору"));
    }
    Reply r = parse_reply("<think>hmm</think>[[mood:happy]]Чудово! Краще казати «наступна зупинка».[[fix:слідуюча зупинка|наступна зупинка|калька]][[mem:має кота]]");
    EQ(r.speech, "Чудово! Краще казати «наступна зупинка».");
    EQ(r.mood, "happy"); CHECK(r.fixes.size() == 1); EQ(r.fixes[0].right, "наступна зупинка"); EQ(r.fixes[0].why, "калька");
    CHECK(r.memories.size() == 1); CHECK(!r.bye);
    CHECK(parse_reply("Бувай![[bye]]").bye);
    CHECK(parse_reply("[[fix:Кіт|кіт|]]a").fixes.empty());         // регістр не помилка
    EQ(parse_reply("Добре.[[mem:обрізан").speech, "Добре.");
    EQ(parse_reply("").speech, "");
    EQ(for_speech("**Привіт** 😀 [сайт](https://a.b/c) https://x.y z"), "Привіт сайт z");
    EQ(for_speech("Зараз 5°C, 30%"), "Зараз 5 градусів, 30 відсотків");
    EQ(for_speech("Раз\nДва"), "Раз. Два");
    EQ(for_speech("за́мок"), "замок");
    auto s = split_sentences("Так. Це доволі довге перше речення для тесту. А це вже друге речення, теж не коротке!");
    CHECK(s.size() == 2); EQ(s[0], "Так. Це доволі довге перше речення для тесту.");
    std::string lng; for (int i = 0; i < 200; i++) lng += "слово, ";
    size_t tot = 0; for (auto &x : split_sentences(lng)) { CHECK(x.size() <= 362); tot += x.size() + 1; }
    CHECK(tot >= lng.size() - 2);
    std::string nosp; for (int i = 0; i < 500; i++) nosp += "ї";
    std::string j; for (auto &x : split_sentences(nosp)) j += x; EQ(j, nosp);
    EQ(utf8_cut("їжак", 3), "ї"); EQ(utf8_cut("їжак", 4), "їж");
    EQ(lower_uk("ЇЖАК Ґанок ABC Єва"), "їжак ґанок abc єва");
    EQ(url_encode("Київ a"), "%D0%9A%D0%B8%D1%97%D0%B2%20a");
    for (std::string x : {"", "a", "ab", "abc", "abcd"}) {
        std::string e = b64_encode((const uint8_t *)x.data(), x.size()); auto d = b64_decode(e.data(), e.size());
        EQ(std::string(d.begin(), d.end()), x);
    }
    CHECK(is_stop_phrase("Стоп!")); CHECK(is_stop_phrase("До побачення.")); CHECK(!is_stop_phrase("Стоп-кран у потязі"));
    CHECK(!is_stop_phrase("Дякую")); CHECK(is_noise_transcript("Дякую за перегляд!")); CHECK(is_noise_transcript(" ... "));
    CHECK(!is_noise_transcript("Дякую, розкажи ще"));
    CHECK(version_cmp("v1.10.0", "1.9.3") > 0); CHECK(version_cmp("v1.0.0", "1.0.0") == 0); CHECK(version_cmp("0.9", "1.0.0") < 0);
    std::vector<int16_t> in(2400); for (int i = 0; i < 2400; i++) in[i] = 10000 * sin(2 * M_PI * 440 * i / 24000);
    auto o = resample(in.data(), in.size(), 24000, 16000); CHECK(o.size() == 1600);
    double e = 0; for (int i = 10; i < 1590; i++) e += fabs(o[i] - 10000 * sin(2 * M_PI * 440 * i / 16000)); CHECK(e / 1580 < 150);

    CHECK(hour_in(8, 8, 22)); CHECK(!hour_in(22, 8, 22)); CHECK(hour_in(23, 20, 2)); CHECK(hour_in(1, 20, 2)); CHECK(!hour_in(3, 20, 2)); CHECK(hour_in(5, 0, 0));
    {   // передискретизація потоком: шматками й одним куском однаково, тон чистий, частота та сама
        std::vector<int16_t> a(24000), whole, parts;
        for (int f : {300, 3000, 6000}) {
            for (int i = 0; i < 24000; i++) a[i] = 12000 * sin(2 * M_PI * f * i / 24000.0);
            whole.clear(); parts.clear();
            Down24to16 d1, d2;
            d1.push(a.data(), a.size(), whole);
            for (size_t i = 0, k = 1; i < a.size(); i += k, k = k * 7 % 641 + 1) d2.push(&a[i], std::min(k, a.size() - i), parts);
            CHECK(whole.size() == 16000); CHECK(whole == parts);
            double c = 0, s = 0, e = 0; int N = 0;
            for (int i = 100; i < 15900; i++, N++) { c += whole[i] * cos(2 * M_PI * f * i / 16000.0); s += whole[i] * sin(2 * M_PI * f * i / 16000.0); }
            c = 2 * c / N; s = 2 * s / N;
            for (int i = 100; i < 15900; i++) e += pow(whole[i] - c * cos(2 * M_PI * f * i / 16000.0) - s * sin(2 * M_PI * f * i / 16000.0), 2);
            double amp = hypot(c, s), err = sqrt(e / N);
            if (!(amp > 10500 && amp < 12500 && err < 250)) { printf("resample %d Hz: amp %.0f err %.0f\n", f, amp, err); bad++; }
        }
    }
    {   // динамік: немає стрибків на краях, немає перевантаження, тихе гучнішає
        Speaker s; std::vector<int16_t> out; int left = 16000, pos = 0;
        for (int b = 0; b < 120; b++) {
            int16_t d[256];
            int have = b < 5 ? 1000 : left;                            // спершу даних мало
            size_t w = s.want(have, 256), n = std::min<size_t>(w, left);
            for (size_t i = 0; i < n; i++, pos++) d[i] = 30000 * cos(2 * M_PI * 200 * pos / 16000.0);
            left -= n; s.process(d, n, 256, 1, 2.5f); out.insert(out.end(), d, d + 256);
        }
        int jump = 0, peak = 0;
        for (size_t i = 1; i < out.size(); i++) { jump = std::max(jump, abs(out[i] - out[i - 1])); peak = std::max(peak, abs(out[i])); }
        CHECK(left == 0); CHECK(out[256 * 4] == 0); if (jump > 5000 || peak > 32100) { printf("speaker jump %d peak %d\n", jump, peak); bad++; }
        CHECK(s.gaps == 0);
        Speaker q; int16_t d[256]; int m = 0; q.want(9999, 256);
        for (int k = 0; k < 4; k++) { for (int i = 0; i < 256; i++) d[i] = 3000 * sin(2 * M_PI * 200 * i / 16000.0); q.process(d, 256, 256, 1, 2.5f); for (int x : d) m = std::max(m, abs(x)); }
        CHECK(m > 7000 && m < 7600);
        Speaker t; int got = 0; for (int b = 0; b < 20; b++) got += t.want(900, 256) > 0; CHECK(got > 0);   // короткий сигнал теж звучить
    }
    {   // кіт пробіг за 4 с, людина сидить
        PresenceLogic p; float t = 100; p.reset(t);
        auto run = [&](float cm, float s) { float m = 0; for (float e = t + s; t < e; t += 0.18f) { p.step(cm, t, 120, 20); m = std::max(m, p.steady(t)); } return m; };
        run(PresenceLogic::FAR, 10);
        CHECK(run(60, 4) < 6); CHECK(run(PresenceLogic::FAR, 10) < 9); CHECK(p.steady(t) == 0);
        run(60, 4); CHECK(p.steady(t) < 5);                                // нова поява рахується спочатку
        run(70, 20); CHECK(p.steady(t) > 20);
        run(PresenceLogic::FAR, 2); run(70, 2); CHECK(p.steady(t) > 20);   // коротка втрата не збиває
    }
    {   // уроки
        using namespace lesson;
        Card c; c.f = {"приймати участь", "брати участь", ""}; long t = 1000000;
        miss(c, t, t - 60); CHECK(c.n == 2 && c.box == 0 && due(c, t));
        miss(c, t + 30, t - 60); CHECK(c.n == 2);                         // та сама розмова
        CHECK(right(c, t + 60) && c.box == 1 && !due(c, t + 3600)); CHECK(!right(c, t + 120) && c.box == 1);
        CHECK(due(c, t + 60 + DAY));
        for (int i = 0; i < 6; i++) { t += 40 * DAY; right(c, t); }
        CHECK(c.box == LEARNED && !due(c, t + 40 * DAY));
        miss(c, t + DAY, 0); CHECK(c.box == 0 && due(c, t + DAY));
        CHECK(same("Брати участь.", "брати участь")); CHECK(same("я хочу брати участь", "брати участь"));
        CHECK(!same("кіт", "кітель")); CHECK(!same("", "а")); CHECK(!same("рік", "цього рік"));
    }
    {   // «забудь про…», закриті теми, гучність голосом
        CHECK(mentions("Людина планує відвідати театр драми", "театру")); CHECK(mentions("Говорили про розлучення", "розлучилася"));
        CHECK(!mentions("Людина любить каву", "театр")); CHECK(!mentions("Будь-що", "про це")); CHECK(!mentions("Будь-що", ""));
        CHECK(mentions("У мами день народження", "мама")); CHECK(mentions("Памʼятає про здоров'я брата", "здоровʼя брата"));
        CHECK(!mentions("Любить собак", "собака сусіда")); CHECK(!mentions("Кіт спить", "китай"));
        CHECK(similar("Людина працює лікарем у Львові", "Працює у Львові лікарем")); CHECK(!similar("Людина має брата", "Людина має сестру"));
        CHECK(!similar("Любить каву", "Любить каву з молоком і корицею вранці"));
        CHECK(is_rude("Ну і хуй з ним") && is_rude("Бля, забув") && !is_rude("Нова сукня з Херсона, бляха-муха") && !is_rude("гребати небо"));
        CHECK(volume_step(36, "louder") == 49 && volume_step(36, "quieter") == 27 && volume_step(90, "much_louder") == 100 && volume_step(6, "quieter") == 5);
        CHECK(volume_step(5, "louder") == 9 && volume_step(40, "") == 40);
        auto f = wiki_facts("== 1 ==\n* [[Nissan|Японський автовиробник]] радить сильно стукати по капоту для '''[[Неко Банбан|порятунку котів]]'''<!--.-- [[Користувач:X|X]] (UTC)-->\n"
                            "[[Файл:a.jpg|праворуч]]\n* коротко\n* Основу сучасного унітазу <small>''(на рисунку)''</small> розробив [[Александр Каммінг|'''годинникар''']] {{x|y}}");
        CHECK(f.size() == 2 && f[0] == "Японський автовиробник радить сильно стукати по капоту для порятунку котів" && f[1] == "Основу сучасного унітазу розробив годинникар");
    }
    {
        auto q = speech_chunks("Так! Це правильна відповідь, і ти молодець. Тепер спробуймо інше. Скажи речення. Я слухаю тебе.");
        CHECK(q.size() == 2);
        std::string all; for (auto &x : q) all += x; CHECK(all.find("слухаю") != std::string::npos && all.find("Так") == 0);
        CHECK(speech_chunks("Привіт.").size() == 1);
    }
    {   // присутність: 5 вимірів на секунду
        using E = PresenceLogic::Event;
        const float FAR = PresenceLogic::FAR;
        PresenceLogic p; float t = 0; int in = 0, out = 0; uint32_t rs = 1;
        auto rnd = [&] { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0f; };
        auto run = [&](float s, float cm, float jitter) {
            in = out = 0;
            for (int i = 0; i < s * 5; i++) { t += .2f; auto e = p.step(cm >= FAR ? FAR : cm + (rnd() - .5f) * jitter, t, 120, 20); in += e == E::Arrived; out += e == E::Left; }
        };
        run(60, FAR, 0); CHECK(!in && !p.present());
        p.step(40, t += .2f, 120, 20); run(10, FAR, 0); CHECK(!in);                 // одне хибне відлуння
        run(2, 70, 10); CHECK(in == 1 && p.present() && p.away() > 60);
        run(3600, 70, 20); CHECK(!in && !out && p.present());                       // година за столом
        run(10, FAR, 0); CHECK(!out); run(5, 70, 10); CHECK(!in && !out);           // відхилилися на 10 с
        run(30, FAR, 0); CHECK(out == 1 && !p.present());
        run(700, 100, 2); CHECK(in == 1 && out == 1 && !p.present());               // поставили стілець: через 10 хв це меблі
        run(5, 60, 10); CHECK(in == 1 && p.present());                              // людина перед стільцем
        run(60, 100, 2); CHECK(out == 1);
        run(10, FAR, 0); run(3, 100, 10); CHECK(in == 1);                           // стілець прибрали, на його місці людина
        run(60, 200, 5); CHECK(out == 1); run(60, 200, 5); CHECK(!in);              // далі за межу
    }

    struct { FaceState s; const char *mood, *name; float lvl; } F[] = {
        {FaceState::Idle, "", "idle", 0}, {FaceState::Listen, "", "listen", .6f}, {FaceState::Think, "", "think", 0},
        {FaceState::Speak, "", "speak", .8f}, {FaceState::Idle, "happy", "happy", 0}, {FaceState::Idle, "sad", "sad", 0},
        {FaceState::Idle, "surprised", "surprised", 0}, {FaceState::Idle, "love", "love", 0}, {FaceState::Idle, "strict", "strict", 0},
        {FaceState::Sleep, "", "sleep", 0}, {FaceState::Setup, "", "setup", 0}, {FaceState::Error, "", "error", 0}};
    for (auto &x : F) {
        Face f; f.set_state(x.s); f.set_mood(x.mood); f.set_level(x.lvl); f.set_caption("NABU-SETUP 192.168.4.1");
        for (int i = 0; i < 45; i++) f.render(.04f);
        dump(f, x.name);
    }
    struct { FaceState s; const char *mood, *name, *foot; float lvl; } N[] = {
        {FaceState::Idle, "", "ip_idle", "192.168.100.200", 0}, {FaceState::Speak, "", "ip_speak", "192.168.1.27", 1}, {FaceState::Listen, "surprised", "ip_listen", "192.168.1.27", .6f},
        {FaceState::Idle, "", "seek", "чекаю Wi-Fi...", 0}, {FaceState::Setup, "", "joined", "192.168.1.27", 0}, {FaceState::Update, "", "update", "192.168.1.27", 0}};
    for (auto &x : N) {
        Face f; f.set_state(x.s); f.set_mood(x.mood); f.set_level(x.lvl); f.set_footer(x.foot);
        if (x.s == FaceState::Update) f.set_caption("UPDATE 40%");
        for (int i = 0; i < 45; i++) {
            f.render(.04f);
            if (i > 30 && x.s != FaceState::Setup && x.s != FaceState::Update)         // між обличчям і адресою лишається просвіт
                for (int k = 0; k < 128; k++) CHECK(!f.px(k, 54) && !f.px(k, 55));
        }
        dump(f, x.name);
    }
    printf(bad ? "%d failed\n" : "all ok\n", bad);
    return bad != 0;
}
