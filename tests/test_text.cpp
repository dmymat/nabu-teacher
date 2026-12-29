#include "../main/face.h"
#include "../main/presence_logic.h"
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
    printf(bad ? "%d failed\n" : "all ok\n", bad);
    return bad != 0;
}
