#pragma once

#include <filesystem>
#include <string>
#include <vector>

// A file Open / Save dialog drawn with Dear ImGui, so the program needs no toolkit dialogs on either system.
// Paths are UTF-8. Call draw() every frame; it returns true once, in the frame the user confirmed a file.
class FileBrowser {
public:
    enum class Mode { Open, Save };

    // extensions: lower case, no dot, e.g. {"evc","obj"}; empty = every file. defaultExt is appended to a Save
    // name typed without one.
    void open(Mode mode, const std::string& title, const std::string& startDir, const std::string& defaultName,
              std::vector<std::string> extensions, const std::string& defaultExt);
    bool isOpen() const { return m_open; }
    bool draw(std::string& chosenPath);
    const std::string& currentDir() const { return m_dir; }

private:
    struct Entry {
        std::string name;
        bool isDir;
        std::uintmax_t size;
    };
    void goTo(const std::filesystem::path& dir);
    void refresh();
    bool accept(const std::string& name, std::string& chosen);
    bool matches(const std::string& name) const;

    bool m_open = false, m_request = false, m_focusName = false;
    Mode m_mode = Mode::Open;
    std::string m_title, m_dir, m_defaultExt, m_error;
    std::vector<std::string> m_exts;
    std::vector<Entry> m_entries;
    char m_pathBuf[1024] = {};
    char m_nameBuf[512] = {};
    bool m_showAll = false;
    bool m_confirmOverwrite = false;
    std::string m_pendingPath;
};
