// Потокове перетворення частоти на 16 кГц без клацань між шматками й без хибних тонів угорі. Тестується на ПК.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

class Resampler {
public:
    void rate(int in) {
        if (in == in_ || in < 8000) return;
        in_ = in; pos_ = rem_ = 0; n_ = TAPS;
        memset(buf_, 0, sizeof buf_);
        tab_.resize((PH + 1) * TAPS);
        float fc = 0.45f * (in < 16000 ? in : 16000) / in;       // частка частоти входу
        for (int p = 0; p <= PH; p++) {
            float sum = 0, *t = &tab_[p * TAPS];
            for (int i = 0; i < TAPS; i++) {
                float x = i - (TAPS / 2 - 1) - (float)p / PH, w = 0.5f + 0.5f * cosf(3.14159265f * x / (TAPS / 2));
                t[i] = (fabsf(x) < 1e-4f ? 2 * fc : sinf(6.2831853f * fc * x) / (3.14159265f * x)) * (fabsf(x) >= TAPS / 2 ? 0 : w);
                sum += t[i];
            }
            for (int i = 0; i < TAPS; i++) t[i] /= sum;
        }
    }
    void push(const int16_t *d, size_t n, std::vector<int16_t> &out) {
        if (!in_) return;
        const int step = in_ / 16000, frac = in_ % 16000;        // цілими числами: похибка не накопичується
        while (n) {
            size_t k = std::min<size_t>(n, BUF - n_);
            for (size_t i = 0; i < k; i++) buf_[n_ + i] = d[i];
            n_ += k; d += k; n -= k;
            while (pos_ + TAPS <= n_) {
                int i = pos_;
                float ph = rem_ * (PH / 16000.0f), f = ph - (int)ph, y = 0;
                const float *a = &tab_[(int)ph * TAPS], *b = a + TAPS, *x = buf_ + i;
                for (int j = 0; j < TAPS; j++) y += x[j] * (a[j] + (b[j] - a[j]) * f);
                out.push_back(y > 32767 ? 32767 : y < -32768 ? -32768 : (int16_t)lrintf(y));
                pos_ += step;
                if ((rem_ += frac) >= 16000) { rem_ -= 16000; pos_++; }
            }
            int used = std::min(pos_, n_);
            memmove(buf_, buf_ + used, (n_ - used) * sizeof(float));
            n_ -= used; pos_ -= used;
        }
    }
private:
    static const int TAPS = 48, PH = 32, BUF = 1024;
    int in_ = 0, n_ = 0, pos_ = 0, rem_ = 0;
    float buf_[BUF];
    std::vector<float> tab_;
};
