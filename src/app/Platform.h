#pragma once

#include <string>
#include <vector>

// The few things that differ between Linux and Windows. All paths are UTF-8.
namespace platform {
std::string homeDir();
// Folder for the settings file: %APPDATA%\EverCad, $XDG_CONFIG_HOME/EverCad or ~/.config/EverCad.
std::string configDir();
std::string tempDir();
// Opens a file with the program the system has registered for it (xdg-open, ShellExecute). False on failure.
bool openWithDefaultApp(const std::string& path);
// Names of drive roots ("C:\", ...) on Windows; just "/" elsewhere.
std::vector<std::string> roots();
}  // namespace platform
