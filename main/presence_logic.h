// Чи є хтось поруч, за відстанню з ультразвукового датчика. Без залежностей, тестується на ПК (tests/run.sh).
#pragma once
#include <algorithm>
#include <cmath>

class PresenceLogic {
public:
    enum class Event { None, Arrived, Left };
    static constexpr float FAR = 999, GAP = 15, STILL = 4, LEARN_S = 600;   // см, см, см, с

    // cm: виміряна відстань, FAR = нічого не видно; t: час у секундах
    Event step(float cm, float t, float limit, float hold_s) {
        h_[n_++ % 5] = cm;
        if (n_ < 5) { seen_ = t; anchor_t_ = t; return Event::None; }
        float s[5];
        std::copy(h_, h_ + 5, s);
        std::nth_element(s, s + 2, s + 5);                    // медіана: поодинокі хибні відлуння не рахуються
        med_ = s[2];

        // Те, що стоїть нерухомо 10 хвилин, вважаємо меблями; коли його прибрали, забуваємо
        if (fabsf(med_ - anchor_) > STILL) { anchor_ = med_; anchor_t_ = t; }
        else if (med_ < FAR && t - anchor_t_ > LEARN_S) bg_ = anchor_;
        if (med_ <= bg_ + GAP) bg_seen_ = t;
        else if (t - bg_seen_ > 3) bg_ = FAR;

        bool near = med_ < limit && med_ < bg_ - GAP;
        if (near) {
            if (t - near_ > 3) since_ = t;                    // перерва понад 3 с: відлік спочатку
            near_ = t;
            seen_ = t;
            if (!present_) { present_ = true; away_ = t - left_; return Event::Arrived; }
        } else if (present_ && t - seen_ > hold_s) {
            present_ = false; left_ = seen_;
            return Event::Left;
        }
        return Event::None;
    }
    void keep(float t) { seen_ = std::max(seen_, t); anchor_t_ = t; if (near_ > 0 && t - near_ <= 3) near_ = t; }       // вимірювання на паузі: стан не змінюємо
    void reset(float t) { *this = PresenceLogic(); left_ = t; }
    float steady(float t) const { return near_ > 0 && t - near_ <= 3 ? t - since_ : 0; }   // кіт пробігає, людина лишається
    bool present() const { return present_; }
    float cm() const { return med_; }
    float away() const { return away_; }                      // скільки секунд нікого не було перед останньою появою

private:
    float h_[5] = {FAR, FAR, FAR, FAR, FAR};
    unsigned n_ = 0;
    float med_ = FAR, anchor_ = FAR, anchor_t_ = 0, bg_ = FAR, bg_seen_ = 0, seen_ = 0, left_ = 0, away_ = 0, near_ = -10, since_ = 0;
    bool present_ = false;
};
