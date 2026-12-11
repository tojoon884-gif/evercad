#include "app/Platform.h"

#include "io/TextUtil.h"

#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace platform {

static std::string env(const char* name) {
#ifdef _WIN32
    // getenv would return the ANSI code page; read the wide variable and convert to UTF-8.
    const std::wstring wname(name, name + std::char_traits<char>::length(name));
    const DWORD n = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (n == 0) return {};
    std::wstring w(n, L'\0');
    GetEnvironmentVariableW(wname.c_str(), &w[0], n);
    w.resize(n - 1);
    return fs::path(w).u8string();
#else
    const char* v = std::getenv(name);
    return v ? v : "";
#endif
}

std::string homeDir() {
#ifdef _WIN32
    std::string h = env("USERPROFILE");
    if (h.empty()) h = "C:\\";
    return h;
#else
    std::string h = env("HOME");
    return h.empty() ? "/" : h;
#endif
}

std::string configDir() {
#ifdef _WIN32
    std::string base = env("APPDATA");
    if (base.empty()) base = homeDir();
#else
    std::string base = env("XDG_CONFIG_HOME");
    if (base.empty()) base = homeDir() + "/.config";
#endif
    const auto dir = textutil::pathFromUtf8(base) / "EverCad";
    // Settings and the user's library from the program's earlier name move over once.
    static bool migrated = false;
    if (!migrated) {
        migrated = true;
        std::error_code ec;
        const auto old = textutil::pathFromUtf8(base) / "MiniSketch";
        if (!std::filesystem::exists(dir, ec) && std::filesystem::is_directory(old, ec)) std::filesystem::rename(old, dir, ec);
    }
    return dir.u8string();
}

std::string tempDir() {
    std::error_code ec;
    const fs::path p = fs::temp_directory_path(ec);
    return ec ? homeDir() : p.u8string();
}

bool openWithDefaultApp(const std::string& path) {
#ifdef _WIN32
    const std::wstring w = textutil::pathFromUtf8(path).wstring();
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    // Single quotes keep the shell from interpreting the path.
    std::string q = "'";
    for (char c : path) {
        if (c == '\'') q += "'\\''";
        else q += c;
    }
    q += "'";
    const std::string cmd = "xdg-open " + q + " >/dev/null 2>&1 &";
    return std::system(cmd.c_str()) == 0;
#endif
}

std::vector<std::string> roots() {
#ifdef _WIN32
    std::vector<std::string> out;
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
        if (mask & (1u << i)) out.push_back(std::string(1, char('A' + i)) + ":\\");
    if (out.empty()) out.push_back("C:\\");
    return out;
#else
    return {"/"};
#endif
}

}  // namespace platform
