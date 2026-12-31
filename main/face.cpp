#include "face.h"
#include "font10.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static float ease(float a, float b, float dt, float speed) { return a + (b - a) * (1 - expf(-dt * speed)); }
float Face::rnd() { seed_ = seed_ * 1664525u + 1013904223u; return (seed_ >> 8) / 16777216.0f; }

void Face::set(int x, int y, bool on) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t &b = fb[x + (y >> 3) * W], m = 1 << (y & 7);
    if (on) b |= m; else b &= ~m;
}

void Face::rrect(float cx, float cy, float w, float h, float r, bool on) {
    float hw = w / 2, hh = h / 2;
    r = std::min(r, std::min(hw, hh));
    for (int y = (int)floorf(cy - hh); y <= (int)ceilf(cy + hh); y++)
        for (int x = (int)floorf(cx - hw); x <= (int)ceilf(cx + hw); x++) {
            float dx = std::max(fabsf(x - cx) - (hw - r), 0.0f), dy = std::max(fabsf(y - cy) - (hh - r), 0.0f);
            if (dx * dx + dy * dy <= r * r + 0.3f) set(x, y, on);
        }
}

void Face::line(float x0, float y0, float x1, float y1, int th) {
    int n = (int)std::max(fabsf(x1 - x0), fabsf(y1 - y0)) + 1;
    for (int i = 0; i <= n; i++) {
        float x = x0 + (x1 - x0) * i / n, y = y0 + (y1 - y0) * i / n;
        for (int k = 0; k < th; k++) set((int)lroundf(x), (int)lroundf(y) + k);
    }
}

void Face::eye(float cx, float cy, bool left) {
    bool happy = mood_ == "happy" || mood_ == "love" || mood_ == "proud";
    float w = 26, h = 30;
    if (state_ == FaceState::Listen) { w = 28; h = 34; }
    if (mood_ == "surprised") { w = 28; h = 35; }
    h *= (1 - 0.13f * lift_) * open_ * (1 - blink_);
    if (state_ == FaceState::Think && !left) h *= 0.72f;
    if (h < 4) { line(cx - w / 2 + 1, cy + 2, cx + w / 2 - 1, cy + 2, 3); return; }
    rrect(cx, cy, w, h, 10);
    if (h > 14) {                                                   // зіниця й відблиск
        float px = cx + lx_ * 6, py = cy + ly_ * std::min(6.0f, h / 5);
        float r = state_ == FaceState::Listen ? 13 : 11;
        if (mood_ == "love") {
            for (int y = -6; y <= 7; y++) for (int x = -7; x <= 7; x++) {
                float a = x / 5.5f, b = -y / 5.5f, q = a * a + b * b - 1;
                if (q * q * q - a * a * b * b * b <= 0) set((int)px + x, (int)py + y, false);
            }
        } else {
            rrect(px, py, r, r + 2, 6, false);
            rrect(px - 2.5f, py - 3.5f, 3, 3, 1.5f);
        }
    }
    if (happy)                                                       // щічка підрізає око знизу
        for (int x = -(int)w / 2 - 1; x <= w / 2 + 1; x++) {
            float e = cy + h / 2 - 9 + x * x * 0.045f;
            for (int y = (int)e; y <= cy + h / 2 + 1; y++) set((int)cx + x, y, false);
        }
    if (fabsf(brow_) > 0.15f) {                                      // повіка під кутом: сум (+) або строгість (-)
        float s = left ? 1 : -1;
        for (int x = -(int)w / 2 - 1; x <= w / 2 + 1; x++) {
            float cut = cy - h / 2 + (brow_ > 0 ? -s * x : s * x) * 0.33f * fabsf(brow_) + 4 * fabsf(brow_);
            for (int y = (int)(cy - h / 2) - 1; y < cut; y++) set((int)cx + x, y, false);
        }
    }
}

void Face::mouth() {
    float cx = 64 + lx_ * 2, cy = 54 - 10 * lift_;
    if (state_ == FaceState::Speak) {                               // губи рухаються за гучністю
        float o = 2 + lev_ * 13, w = 24 - lev_ * 7 + 2 * sinf(t_ * 9);
        rrect(cx, cy, w, o + 2, 6);
        if (o > 6) rrect(cx, cy, w - 5, o - 3, 4, false);
        return;
    }
    if (state_ == FaceState::Think) {
        for (int i = 0; i < 3; i++) rrect(54 + i * 10, cy - 2.5f * std::max(0.0f, sinf(t_ * 5 - i * 0.9f)), 4, 4, 2);
        return;
    }
    if (mood_ == "surprised") { rrect(cx, cy, 11, 11, 5.5f); rrect(cx, cy, 5, 5, 2.5f, false); return; }
    float hw = state_ == FaceState::Sleep ? 6 : 13;
    float px = 0, py = 0;
    for (int i = 0; i <= 14; i++) {
        float u = i / 7.0f - 1, x = cx + u * hw, y = cy + smile_ * 6 * (0.5f - u * u);
        if (i) line(px, py, x, y, 2);
        px = x; py = y;
    }
}

// Шрифт 3x5: цифри, A-Z, крапка, двокрапка, дефіс, %, /
static uint16_t glyph(char c) {
    static const uint16_t D[] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF};
    static const uint16_t A[] = {0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A,
                                 0x5BAD, 0x4927, 0x5FED, 0x6B6D, 0x2B6A, 0x6BA4, 0x2B7B, 0x6BAD, 0x388E, 0x7492,
                                 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7};
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c >= '0' && c <= '9') return D[c - '0'];
    if (c >= 'A' && c <= 'Z') return A[c - 'A'];
    if (c == '.') return 0x0002;
    if (c == ':') return 0x0410;
    if (c == '-') return 0x01C0;
    if (c == '%') return 0x52A5;
    if (c == '/') return 0x12A4;
    return 0;
}
void Face::text(int x, int y, const char *s) {
    for (; *s; s++, x += 4)
        for (int i = 0; i < 15; i++) if (glyph(*s) >> (14 - i) & 1) set(x + i % 3, y + i / 3);
}

static size_t chars(const std::string &s) { size_t n = 0; for (char c : s) n += (c & 0xC0) != 0x80; return n; }
void Face::text10(int x, int y, const std::string &s) {
    for (size_t i = 0; i < s.size(); x += 6) {
        uint8_t c = s[i++];
        uint16_t u = c;
        if (c >= 0xC0 && i < s.size()) u = (c & 0x1F) << 6 | (s[i++] & 0x3F);   // латиниця й кирилиця: до двох байтів
        auto *g = std::lower_bound(std::begin(FONT10), std::end(FONT10), u, [](const Glyph10 &a, uint16_t b) { return a.code < b; });
        if (g == std::end(FONT10) || g->code != u) continue;
        for (int r = 0; r < 10; r++) for (int k = 0; k < 6; k++) if (g->row[r] >> (7 - k) & 1) set(x + k, y + r);
    }
}

// Замість обличчя: як підключити до Wi-Fi, а щойно вдалося, куди заходити далі
void Face::setup_page() {
    memset(fb, 0, sizeof fb);
    auto mid = [&](int y, const std::string &s) { text10(64 - (int)chars(s) * 3, y, s); };
    if (!footer_.empty()) { mid(6, "Wi-Fi підключено!"); mid(24, "Моя сторінка:"); mid(40, footer_); return; }
    mid(0, "Немає Wi-Fi");
    for (int x = 0; x < W; x++) set(x, 10);
    text10(2, 12, "1. Телефон, Wi-Fi:");
    text10(20, 22, "Nabu-Setup");
    text10(2, 32, "2. Пароль: nabu12345");
    text10(2, 43, "3. У браузері:");
    text10(20, 53, "192.168.4.1");
}

void Face::render(float dt) {
    t_ += dt;
    memset(fb, 0, sizeof fb);
    if (t_ > mood_until_) mood_.clear();
    lev_ = ease(lev_, std::min(1.0f, level_), dt, level_ > lev_ ? 30 : 14);

    if (t_ > blink_at_) {                                           // кліпання, іноді подвійне
        float p = (t_ - blink_at_) / 0.18f;
        blink_ = p < 1 ? sinf(p * (float)M_PI) : 0;
        if (p >= 1) blink_at_ = t_ + (rnd() < 0.18f ? 0.1f : 1.8f + rnd() * 4);
    }
    if (t_ > look_at_) {                                            // погляд стрибає, як у живих очей
        look_at_ = t_ + 0.7f + rnd() * 2.6f;
        if (state_ == FaceState::Listen) { tx_ = (rnd() - 0.5f) * 0.3f; ty_ = 0; }
        else if (state_ == FaceState::Think) { tx_ = 0.5f + rnd() * 0.5f; ty_ = -1; }
        else if (rnd() < 0.4f) tx_ = ty_ = 0;
        else { float k = state_ == FaceState::Speak ? 0.8f : 1.8f; tx_ = (rnd() - 0.5f) * k; ty_ = (rnd() - 0.5f) * k * 0.7f; }
    }
    if (state_ == FaceState::Think && ty_ > -0.5f) { tx_ = 0.8f; ty_ = -1; }
    lx_ = ease(lx_, tx_, dt, 16); ly_ = ease(ly_, ty_, dt, 16);

    bool sad = mood_ == "sad" || state_ == FaceState::Error, strict = mood_ == "strict" || mood_ == "angry";
    float smile = sad ? -0.8f : strict ? -0.1f : (mood_ == "happy" || mood_ == "love" || mood_ == "proud") ? 1.2f : 0.5f;
    if (state_ == FaceState::Boot && t_ < 0.4f) open_ = 0;
    open_ = ease(open_, state_ == FaceState::Sleep ? 0 : 1, dt, 7);
    smile_ = ease(smile_, smile, dt, 8);
    brow_ = ease(brow_, sad ? 1 : strict ? -1 : 0, dt, 8);

    lift_ = ease(lift_, !footer_.empty() && state_ != FaceState::Update, dt, 6);
    float bob = sinf(t_ * (state_ == FaceState::Sleep ? 1.1f : 1.9f)) * 1.2f;   // «дихання»
    if (state_ == FaceState::Speak) bob -= lev_ * 1.5f;
    float ex = 27, cy = 24 - 4 * lift_ + bob, tilt = state_ == FaceState::Listen ? sinf(t_ * 1.3f) * 1.5f : 0;
    eye(64 - ex + lx_ * 3, cy + ly_ * 2 + tilt, true);
    eye(64 + ex + lx_ * 3, cy + ly_ * 2 - tilt, false);
    if (state_ == FaceState::Update) {
        for (int y = 50; y < H; y++) for (int x = 0; x < W; x++) set(x, y, false);
    } else mouth();

    if (state_ == FaceState::Setup) { setup_page(); return; }
    if (!footer_.empty() && state_ != FaceState::Update) {          // повільно зсувається, щоб напис не випалив екран
        for (int y = 55; y < H; y++) for (int x = 0; x < W; x++) set(x, y, false);
        text10(64 - (int)chars(footer_) * 3 + (int)lroundf(12 * sinf(t_ / 95)), 55, footer_);
    }
    if (state_ == FaceState::Sleep) {
        for (int i = 0; i < 2; i++) {
            float p = fmodf(t_ * 0.35f + i * 0.5f, 1);
            text(108 + (int)(p * 10), 22 - (int)(p * 20), "Z");
        }
    }
    if (state_ == FaceState::Listen) {                              // смужки рівня мікрофона з боків
        int h = 2 + (int)(lev_ * 26);
        for (int k = 0; k < 2; k++) line(k ? 125 : 1, 32 - h / 2.0f, k ? 125 : 1, 32 + h / 2.0f, 1),
                                    line(k ? 126 : 2, 32 - h / 2.0f, k ? 126 : 2, 32 + h / 2.0f, 1);
    }
    if (!caption_.empty() && (state_ == FaceState::Update || state_ == FaceState::Boot)) {
        std::string c = caption_.substr(0, 31);
        for (int y = 57; y < H; y++) for (int x = 0; x < W; x++) set(x, y, false);
        text(64 - (int)c.size() * 2, 58, c.c_str());
    }
}
