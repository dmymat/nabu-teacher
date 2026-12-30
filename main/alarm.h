#pragma once
#include <string>
// Повітряна тривога: два відкриті джерела без ключа, окрема задача. Не заміна офіційному застосунку.
namespace siren {
enum class St { Off, Unknown, Clear, Active };
void init();
St state();
std::string text();             // одне речення для моделі та сторінки
bool urgent();                  // почалася тривога, про яку ще не сказали: розмову час перервати
int take();                     // 1 = оголосити тривогу, -1 = відбій, 0 = нічого; скидається читанням
}
