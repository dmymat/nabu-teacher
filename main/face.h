// Анімоване обличчя 128x64, 1 біт. Без залежностей: на ПК рендериться в PNG (tests/run.sh).
#pragma once
#include <cstdint>
#include <string>

enum class FaceState { Boot, Idle, Listen, Think, Speak, Error, Sleep, Setup, Update };

class Face {
public:
    static const int W = 128, H = 64;
    uint8_t fb[W * H / 8];                         // сторінковий формат SH1106/SSD1306

    void set_state(FaceState s) { if (s != state_) { state_ = s; since_ = t_; } }
    void set_mood(const std::string &m) { mood_ = m; mood_until_ = t_ + 12; }
    void set_level(float v) { level_ = v; }       // гучність 0..1: голос робота або користувача
    void set_caption(const std::string &s) { caption_ = s; }   // ASCII, рядок унизу
    void set_footer(const std::string &s) { footer_ = s; }     // UTF-8 під обличчям: адреса в мережі
    void render(float dt);
    bool px(int x, int y) const { return fb[x + (y >> 3) * W] >> (y & 7) & 1; }

private:
    void set(int x, int y, bool on = true);
    void rrect(float cx, float cy, float w, float h, float r, bool on = true);
    void line(float x0, float y0, float x1, float y1, int th);
    void text(int x, int y, const char *s);
    void text10(int x, int y, const std::string &utf8);
    void setup_page();
    void eye(float cx, float cy, bool left);
    void mouth();
    float rnd();

    FaceState state_ = FaceState::Boot;
    std::string mood_, caption_, footer_;
    float t_ = 0, since_ = 0, mood_until_ = 0, level_ = 0, lev_ = 0;
    float blink_at_ = 2, blink_ = 0, look_at_ = 1, lx_ = 0, ly_ = 0, tx_ = 0, ty_ = 0;
    float open_ = 0, smile_ = 0.4f, brow_ = 0, lift_ = 0;
    uint32_t seed_ = 12345;
};
