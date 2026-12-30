#pragma once
#include <cstddef>
#include <string>
// Технічний журнал у гілку log репозиторію GitHub: збої, помилки, стан. Без розмов, імен, адрес і ключів.
namespace remote_log {
void init();
void line(const char *b, size_t n);             // з обробника журналу, під його замком: лише складає в буфер
void note(const std::string &s);                // власний технічний запис
void urgent();                                  // було падіння: надіслати, щойно зʼявиться мережа
bool time_to_send();
std::string send();                             // текст для людини
std::string preview();                          // рівно те, що піде назовні
}
