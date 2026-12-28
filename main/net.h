#pragma once
#include <functional>
#include <string>
#include <vector>
namespace net {
void init();                    // Wi-Fi; без мережі піднімає точку «Nabu-Setup» зі сторінкою налаштувань
void apply_tz();
bool online();
bool time_ok();
bool ap_active();
std::string ip();
std::string scan_json();
int rssi();

using Headers = std::vector<std::pair<std::string, std::string>>;
struct Resp {
    int status = 0;             // 0 = мережева помилка
    std::string body, err, location;
    int retry_after = 0;
    bool ok() const { return status >= 200 && status < 300; }
};
// cancel повертає true -> запит кидаємо (користувач перебив)
Resp http(const char *method, const std::string &url, const Headers &h, const std::string &body,
          int timeout_ms = 30000, const std::function<bool()> &cancel = nullptr, size_t max = 4 << 20);
}
