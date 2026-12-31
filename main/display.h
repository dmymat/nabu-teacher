#pragma once
#include "face.h"
// Обличчя на OLED (I2C, SH1106/SSD1306) і 8 світлодіодів. Без екрана все інше працює.
namespace display {
void init();
void state(FaceState s);
void mood(const std::string &m);
void caption(const std::string &ascii);
void footer(const std::string &utf8);     // рядок під обличчям
void power(bool on);                    // погасити екран, коли нікого немає
bool oled_found();
void frame(uint8_t *out1024);           // знімок для вебсторінки
}
