#include "app/FileBrowser.h"

#include "app/Platform.h"
#include "io/TextUtil.h"

#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace fs = std::filesystem;
using textutil::pathFromUtf8;

static void copyTo(char* dst, size_t cap, const std::string& s) {
    std::snprintf(dst, cap, "%s", s.c_str());
}

void FileBrowser::open(Mode mode, const std::string& title, const std::string& startDir, const std::string& defaultName,
                       std::vector<std::string> extensions, const std::string& defaultExt) {
    m_mode = mode;
    m_title = title;
    m_exts = std::move(extensions);
    m_defaultExt = defaultExt;
    m_showAll = false;
    m_error.clear();
    m_confirmOverwrite = false;
    std::error_code ec;
    fs::path dir = pathFromUtf8(startDir);
    if (startDir.empty() || !fs::is_directory(dir, ec)) dir = pathFromUtf8(platform::homeDir());
    copyTo(m_nameBuf, sizeof m_nameBuf, defaultName);
    goTo(dir);
    m_open = true;
    m_request = true;  // OpenPopup on the next draw()
    m_focusName = true;
}

void FileBrowser::goTo(const fs::path& dir) {
    std::error_code ec;
    fs::path p = fs::weakly_canonical(dir, ec);
    if (ec || !fs::is_directory(p, ec)) {
        m_error = "Cannot open that folder";
        return;
    }
    m_dir = p.u8string();
    copyTo(m_pathBuf, sizeof m_pathBuf, m_dir);
    m_error.clear();
    refresh();
}

bool FileBrowser::matches(const std::string& name) const {
    if (m_showAll || m_exts.empty()) return true;
    return std::find(m_exts.begin(), m_exts.end(), textutil::extension(name)) != m_exts.end();
}

void FileBrowser::refresh() {
    m_entries.clear();
    std::error_code ec;
    for (fs::directory_iterator it(pathFromUtf8(m_dir), fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const bool dir = it->is_directory(e2);
        const std::string name = it->path().filename().u8string();
        if (name.empty() || name[0] == '.') continue;  // hidden files stay hidden
        if (!dir && !matches(name)) continue;
        m_entries.push_back({name, dir, dir ? 0 : (it->is_regular_file(e2) ? it->file_size(e2) : 0)});
    }
    std::sort(m_entries.begin(), m_entries.end(), [](const Entry& a, const Entry& b) {
        if (a.isDir != b.isDir) return a.isDir;
        return textutil::lower(a.name) < textutil::lower(b.name);
    });
}

// Turns what the user typed into a full path; false if it is not usable yet (message in m_error).
bool FileBrowser::accept(const std::string& nameIn, std::string& chosen) {
    std::string name = nameIn;
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (name.empty()) {
        m_error = "Type a file name";
        return false;
    }
    fs::path p = pathFromUtf8(name);
    if (!p.is_absolute()) p = pathFromUtf8(m_dir) / p;
    std::error_code ec;
    if (fs::is_directory(p, ec)) {
        goTo(p);
        return false;
    }
    if (m_mode == Mode::Save && !m_defaultExt.empty() && p.extension().empty()) p += "." + m_defaultExt;
    if (m_mode == Mode::Open && !fs::is_regular_file(p, ec)) {
        m_error = "That file does not exist";
        return false;
    }
    chosen = p.u8string();
    if (m_mode == Mode::Save && fs::exists(p, ec)) {
        m_pendingPath = chosen;
        m_confirmOverwrite = true;
        return false;
    }
    return true;
}

bool FileBrowser::draw(std::string& chosenPath) {
    if (!m_open) return false;
    const std::string popupId = m_title + "##filebrowser";
    if (m_request) {
        ImGui::OpenPopup(popupId.c_str());
        m_request = false;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 42, em * 28), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool opened = true;
    bool result = false;
    if (!ImGui::BeginPopupModal(popupId.c_str(), &opened, ImGuiWindowFlags_NoSavedSettings)) {
        if (!opened) m_open = false;
        return false;
    }

    // Row 1: up / home / drives / path
    if (ImGui::Button("Up")) {
        fs::path parent = pathFromUtf8(m_dir).parent_path();
        if (!parent.empty()) goTo(parent);
    }
    ImGui::SameLine();
    if (ImGui::Button("Home")) goTo(pathFromUtf8(platform::homeDir()));
    const std::vector<std::string> roots = platform::roots();
    if (roots.size() > 1 || roots[0] != "/") {
        for (const std::string& r : roots) {
            ImGui::SameLine();
            if (ImGui::Button(r.c_str())) goTo(pathFromUtf8(r));
        }
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##path", m_pathBuf, sizeof m_pathBuf, ImGuiInputTextFlags_EnterReturnsTrue)) goTo(pathFromUtf8(m_pathBuf));

    // File list
    const float footer = ImGui::GetFrameHeightWithSpacing() * 3 + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("##files", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
        std::string goInto;
        if (ImGui::BeginTable("##list", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, em * 6);
            for (const Entry& e : m_entries) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const std::string label = (e.isDir ? "[dir]  " : "         ") + e.name;
                const bool selected = !e.isDir && m_mode == Mode::Open ? (e.name == m_nameBuf) : false;
                if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (e.isDir) {
                        if (ImGui::IsMouseDoubleClicked(0)) goInto = e.name;
                    } else {
                        copyTo(m_nameBuf, sizeof m_nameBuf, e.name);
                        if (ImGui::IsMouseDoubleClicked(0) && accept(e.name, chosenPath)) result = true;
                    }
                }
                ImGui::TableNextColumn();
                if (!e.isDir) {
                    char buf[32];
                    if (e.size >= 1048576) std::snprintf(buf, sizeof buf, "%.1f MB", double(e.size) / 1048576.0);
                    else std::snprintf(buf, sizeof buf, "%.1f KB", double(e.size) / 1024.0);
                    ImGui::TextUnformatted(buf);
                }
            }
            ImGui::EndTable();
        }
        if (!goInto.empty()) goTo(pathFromUtf8(m_dir) / pathFromUtf8(goInto));
    }
    ImGui::EndChild();

    // Name row + buttons
    ImGui::TextUnformatted(m_mode == Mode::Open ? "File:" : "Name:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-em * 14);
    if (m_focusName) {
        ImGui::SetKeyboardFocusHere();  // typing a name works right away
        m_focusName = false;
    }
    if (ImGui::InputText("##name", m_nameBuf, sizeof m_nameBuf,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
        if (accept(m_nameBuf, chosenPath)) result = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(m_mode == Mode::Open ? "Open" : "Save", ImVec2(em * 6, 0))) {
        if (accept(m_nameBuf, chosenPath)) result = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(em * 6, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsPopupOpen("Replace file?"))) {
        if (!m_confirmOverwrite && !ImGui::IsPopupOpen("Replace file?")) {
            m_open = false;
            ImGui::CloseCurrentPopup();
        }
    }
    if (!m_exts.empty()) {
        if (ImGui::Checkbox("Show all files", &m_showAll)) refresh();
    }
    if (!m_error.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1), "%s", m_error.c_str());
    }

    // Overwrite question
    if (m_confirmOverwrite) {
        ImGui::OpenPopup("Replace file?");
        m_confirmOverwrite = false;
    }
    if (ImGui::BeginPopupModal("Replace file?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("%s already exists. Replace it?", textutil::fileName(m_pendingPath).c_str());
        if (ImGui::Button("Replace", ImVec2(em * 7, 0))) {
            chosenPath = m_pendingPath;
            result = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel##r", ImVec2(em * 7, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (result) {
        m_open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return result;
}
