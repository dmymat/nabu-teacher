#pragma once
#include <string>
namespace app {
void post(const std::string &action, const std::string &arg = "");   // дія з вебсторінки, виконає головна задача
const char *phase();
std::string result();                                                // відповідь останньої дії
std::string log_text();
}
