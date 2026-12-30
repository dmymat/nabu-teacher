// Підготовка звуку перед динаміком: запас перед стартом, плавні краї й гучність без перевантаження. Тестується на ПК.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

class Speaker {
public:
    static const int START = 3200, EDGE = 96;       // 200 мс запасу; край 6 мс
    int gaps = 0;                                   // скільки разів звук скінчився і за мить пішов далі
    // Скільки відліків узяти з буфера. Починаємо, коли є запас, або коли 200 мс більше нічого не додається (короткий сигнал)
    size_t want(size_t avail, size_t block) {
        if (!run_) {
            idle_ += block;
            if (!avail) { wait_ = 0; return 0; }
            if (avail < (size_t)START && (wait_ += block) < START) return 0;
            if (played_ && idle_ < 16000 / 2) gaps++;
            run_ = true; in_ = 0; wait_ = 0; played_ = true;
        }
        return block;
    }
    void stop() { run_ = false; wait_ = 0; played_ = false; env_ = 0; }
    // n відліків прийшло; решту блоку заповнює тишею. vol 0..1, boost >= 1: тихе піднімає, піки притримує
    void process(int16_t *d, size_t n, size_t block, float vol, float boost, float cut_hz = 0) {
        if (cut_hz != hz_) {                        // фільтр Баттерворта: баси малий динамік не грає, а струм вони їдять
            hz_ = cut_hz;
            float w = tanf(3.14159265f * cut_hz / 16000), q = 1.41421356f, k = 1 / (1 + q * w + w * w);
            b_ = k; a1_ = 2 * k * (w * w - 1); a2_ = k * (1 - q * w + w * w); z1_ = z2_ = 0;
        }
        if (run_ && n < block) {                    // буфер вичерпався: плавно стихаємо, а не обриваємо
            size_t k = std::min<size_t>(n, EDGE);
            for (size_t i = 0; i < k; i++) d[n - 1 - i] = d[n - 1 - i] * (float)i / k;
            run_ = false; idle_ = 0;
        }
        for (size_t i = 0; i < n; i++) {
            float x = d[i];
            if (hz_ > 0) { float s = x, y = b_ * s + z1_; z1_ = -2 * b_ * s - a1_ * y + z2_; z2_ = b_ * s - a2_ * y; x = y; }
            if (in_ < EDGE) x *= (float)in_++ / EDGE;
            float a = fabsf(x) * boost;
            env_ = a > env_ ? env_ + (a - env_) * 0.2f : env_ * 0.9997f;
            float y = x * boost * (env_ > 26000 ? 26000 / env_ : 1);
            if (fabsf(y) > 26000) y = copysignf(26000 + 6000 * tanhf((fabsf(y) - 26000) / 6000), y);
            d[i] = (int16_t)(y * vol);
        }
        for (size_t i = n; i < block; i++) d[i] = 0;
    }
private:
    bool run_ = false, played_ = false;
    int in_ = 0, wait_ = 0, idle_ = 0;
    float env_ = 0, hz_ = 0, b_ = 1, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
};
