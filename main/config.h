#pragma once
#include <cJSON.h>
#include <string>
#include <vector>
// Налаштування: /data/config.json поверх типових значень. Ключі API назовні не віддаються.
namespace cfg {
void init();                                   // монтує LittleFS і читає файл
std::string str(const char *key);
int num(const char *key);
std::vector<std::string> list(const char *key);     // рядок через кому або з нових рядків
bool is_secret(const std::string &key);
bool is_user(const std::string &key);           // можна міняти без пароля адміністратора
cJSON *public_json(bool admin = true);         // для вебсторінки: замість секретів true/false
bool update(const cJSON *patch, bool admin = true);   // лише відомі ключі; порожній секрет = не міняти, "-" = стерти
void set(const char *key, const std::string &v);
void tweak(const char *key, const std::string &v);     // діє одразу, а у flash потрапить із flush(): запис посеред розмови рве звук
void flush();
}
bool file_write(const char *path, const std::string &data);   // атомарно: через .tmp
std::string file_read(const char *path);
struct JsonPtr {                                // cJSON з автоматичним звільненням
    cJSON *p;
    explicit JsonPtr(cJSON *x = nullptr) : p(x) {}
    ~JsonPtr() { cJSON_Delete(p); }
    JsonPtr(const JsonPtr &) = delete; JsonPtr &operator=(const JsonPtr &) = delete;
    operator cJSON *() const { return p; }
};
std::string json_print(const cJSON *j);
std::string jstr(const cJSON *o, const char *key);
