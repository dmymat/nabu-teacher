#pragma once
#include <string>
// Погода вдома й графік відключень світла: оновлюються самі у фоні, лежать окремо від розмов і памʼяті
namespace info {
void tick();                    // викликає фонова задача
std::string weather();          // готове речення або порожньо
std::string power();
std::string air();               // якість повітря
std::string sun();               // схід і захід
std::string storm();             // магнітні бурі
std::string json();             // для сторінки
}
