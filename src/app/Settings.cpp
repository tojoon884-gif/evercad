#include "app/Settings.h"

#include "app/Platform.h"
#include "io/TextUtil.h"

#include <filesystem>
#include <fstream>

std::string Settings::filePath() { return (textutil::pathFromUtf8(platform::configDir()) / "settings.ini").u8string(); }

void Settings::load() {
    std::ifstream in(textutil::pathFromUtf8(filePath()));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "units") units = v;
        else if (k == "lastDir") lastDir = v;
        else if (k == "trayOpen") trayOpen = v;
        else if (k == "trayKnown") trayKnown = v;
        else if (k == "trayShown") trayShown = v != "0";
        else if (k == "commandLogTools") commandLogTools = v == "1";
        else if (k == "antialias") {
            int n = 0;
            if (textutil::parseInt(v, n) && (n == 0 || n == 2 || n == 4 || n == 8)) antialias = n;
        } else if (k == "uiScale") {
            float f = 0.f;
            if (textutil::parseFloat(v, f) && f >= 0.5f && f <= 4.f) uiScale = f;
        }
    }
}

bool Settings::save() const {
    std::error_code ec;
    std::filesystem::create_directories(textutil::pathFromUtf8(platform::configDir()), ec);
    std::ofstream out(textutil::pathFromUtf8(filePath()), std::ios::trunc);
    if (!out) return false;
    out << "units=" << units << "\n" << "lastDir=" << lastDir << "\n" << "uiScale=" << uiScale << "\n"
        << "antialias=" << antialias << "\n"
        << "trayOpen=" << trayOpen << "\n"
        << "trayKnown=" << trayKnown << "\n"
        << "trayShown=" << (trayShown ? 1 : 0) << "\n"
        << "commandLogTools=" << (commandLogTools ? 1 : 0) << "\n";
    return bool(out);
}
