#pragma once
#include <cJSON.h>
#include <cstdint>
#include <string>
// Інструменти, які викликає модель: один перелік і для живої розмови, і для запасного ланцюжка.
namespace skills {
struct Result { std::string text = "ok"; bool silent = true, end = false; };     // silent: модель бере до відома й нічого не каже; end: договорить, і розмову закінчуємо
cJSON *for_live();                                  // functionDeclarations
cJSON *for_chat();                                  // формат OpenAI; без тих, що там замінені тегами
Result run(const std::string &name, const cJSON *args, bool dry = false);      // dry: перевірка, нічого не змінює
int64_t hush_until();                               // до цієї миті не озиватися першим
}
