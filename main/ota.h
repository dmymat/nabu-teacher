#pragma once
#include <string>
#include <cstddef>
// Оновлення з релізів GitHub (файл ai_teacher.bin) з відкатом, якщо нова версія не запустилась.
namespace ota {
void init();
std::string version();
std::string check();            // повертає текст для людини; нову версію запамʼятовує
std::string latest();           // тег новішої версії або ""
bool update(std::string &msg);  // при успіху перезавантажує плату
void confirm();                 // нова прошивка здорова: відкат не потрібен
int progress();                 // 0..100 або -1
}
