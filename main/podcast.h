#pragma once
#include <cJSON.h>
#include <functional>
#include <string>
// Подкасти: пошук у відкритому каталозі Apple без ключа, випуск грає просто зі стрічки автора.
namespace podcast {
enum class End { Finished, Stopped, Failed };
void init();
std::string tool(const cJSON *a, bool dry, bool &start);    // start: щойно розмова скінчиться, вмикаємо
bool wanted();                                              // є що грати
void pause();                                               // більше не грати, місце памʼятаємо
End run(const std::function<bool()> &stop);                 // грає, доки не скінчиться або stop() не скаже досить
std::string now();                                          // «Назва»: випуск; порожньо, якщо нічого не слухали
std::string for_prompt();
}
