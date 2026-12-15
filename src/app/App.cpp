#include "app/App.h"

#include "app/IconArt.h"

#include "app/Manual.h"
#include "app/Platform.h"
#include "core/Units.h"
#include "io/ImageIO.h"
#include "io/TextUtil.h"
#include "render/GL.h"

#include "imgui.h"
#include "imgui_internal.h"  // ClosePopupToLevel

#include <algorithm>
#include <cmath>
#include <fstream>
#include <ctime>

namespace {

ImGuiKey imguiKeyFor(int code) {
    if (code >= 'A' && code <= 'Z') return ImGuiKey(ImGuiKey_A + (code - 'A'));
    if (code >= '0' && code <= '9') return ImGuiKey(ImGuiKey_0 + (code - '0'));
    switch (code) {
    case Key::Space: return ImGuiKey_Space;
    case Key::Left: return ImGuiKey_LeftArrow;
    case Key::Right: return ImGuiKey_RightArrow;
    case Key::Up: return ImGuiKey_UpArrow;
    case Key::Down: return ImGuiKey_DownArrow;
    default: return ImGuiKey_None;
    }
}

std::string keyName(int code) {
    if (code == 0) return "";
    if (code == Key::Space) return "Space";
    return std::string(1, char(code));
}

// A shortcut with exactly these modifiers, not auto-repeating.
bool chord(ImGuiKey key, bool ctrl, bool shift = false) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl != ctrl || io.KeyShift != shift || io.KeyAlt) return false;
    return ImGui::IsKeyPressed(key, false);
}

std::string today() {
    char buf[64];
    const std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tmv);
    return buf;
}

}  // namespace

void App::setupStyle() {
    ImGui::StyleColorsLight();
    ImGuiStyle& st = ImGui::GetStyle();
    st.FrameBorderSize = 1.f;
    st.WindowBorderSize = 1.f;
    st.PopupBorderSize = 1.f;
    st.FrameRounding = 3.f;
    st.PopupRounding = 3.f;
    st.WindowRounding = 3.f;
    st.Colors[ImGuiCol_Border] = ImVec4(0.55f, 0.58f, 0.64f, 1.f);
    st.Colors[ImGuiCol_FrameBg] = ImVec4(1.f, 1.f, 1.f, 1.f);
}

App::App() {
    registerBuiltinFormats(m_formats);
    m_settings.load();
    if (const UnitInfo* info = unitById(m_settings.units)) {
        setCurrentUnit(info->unit);
        m_view.commandLog().add(std::string("unit ") + info->id);  // typed lengths depend on it
    }
    m_view.onStatus = [this](const Str& s) { m_status = s; };
    if (m_view.tools().find("select")) m_view.setTool("select");
    else if (!m_view.tools().tools().empty()) m_view.setTool(m_view.tools().tools().front().id);
}

bool App::initGL() { return m_view.initGL(); }

void App::message(const std::string& title, const std::string& text) {
    m_msgTitle = title;
    m_msgText = text;
    m_showMessage = true;
}

void App::updateTitle() {
    m_title = m_currentPath.empty() ? "EverCad" : "EverCad - " + textutil::fileName(m_currentPath);
}

std::string App::browseDir() const {
    if (!m_settings.lastDir.empty()) return m_settings.lastDir;
    return platform::homeDir();
}

void App::rememberDir(const std::string& path) {
    m_settings.lastDir = textutil::pathFromUtf8(path).parent_path().u8string();
    m_settings.save();
}

// ------------------------------------------------------------------ files

void App::tryQuit() {
    if (isModified()) m_askSave = true;
    else m_quit = true;
}

void App::newDocument() {
    m_view.replaceDocument(Document());
    m_view.commandLog().add("new");
    m_currentPath.clear();
    m_title = "EverCad";
    markSaved();
}

void App::applyUnit(int unit) {
    const Unit u = Unit(unit);
    setCurrentUnit(u);
    m_view.commandLog().add(std::string("unit ") + unitInfo(u).id);
    m_settings.units = unitInfo(u).id;
    m_settings.save();
    m_view.unitsChanged();
    say(Str("Units: %1 (the model is stored in meters; only the display changes)").arg(unitInfo(u).name));
}

void App::loadFile(const std::string& path) {
    const FileFormat* fmt = m_formats.forPath(path, /*forImport=*/true);
    if (!fmt) {
        message("Open", "Unsupported file type: ." + textutil::extension(path));
        return;
    }
    Document doc;
    std::string error;
    if (!fmt->importFile(path, doc, error)) {
        message("Could not open file", error);
        return;
    }
    m_view.replaceDocument(std::move(doc));
    m_view.commandLog().add("load " + path);
    m_view.zoomExtents();
    // Save writes back only to EverCad files; an imported OBJ asks for a new name first.
    m_currentPath = textutil::extension(path) == "evc" ? path : std::string();
    m_title = "EverCad - " + textutil::fileName(path);
    markSaved();
}

bool App::saveTo(const std::string& path) {
    const FileFormat* fmt = m_formats.forPath(path, /*forImport=*/false);
    if (!fmt || textutil::extension(path) != "evc") {
        message("Save", "Save writes EverCad (.evc) files. Use File > Export for other formats.");
        return false;
    }
    std::string error;
    if (!fmt->exportFile(path, m_view.document(), error)) {
        message("Save failed", error);
        return false;
    }
    m_currentPath = path;
    updateTitle();
    markSaved();
    say(Str("Saved %1").arg(path));
    if (m_quitAfterSave) m_quit = true;
    return true;
}

void App::startOpen() {
    m_pending = Pending::Open;
    m_browser.open(FileBrowser::Mode::Open, "Open", browseDir(), "", m_formats.extensions(true), "");
}

void App::startSave(bool askForName) {
    if (!askForName && !m_currentPath.empty()) {
        saveTo(m_currentPath);
        return;
    }
    m_pending = Pending::SaveAs;
    m_browser.open(FileBrowser::Mode::Save, "Save", browseDir(), "model.evc", {"evc"}, "evc");
}

void App::startExport() {
    m_pending = Pending::Export;
    m_browser.open(FileBrowser::Mode::Save, "Export", browseDir(), "model.obj", m_formats.extensions(false), "obj");
}

bool App::exportPng(const std::string& path) {
    const float ratio = std::max(1.f, m_fbScaleX);
    int w = int(m_view.width() * ratio), h = int(m_view.height() * ratio);
    const float k = std::min(2.f, 4096.f / float(std::max(w, h)));  // up to twice the screen size
    w = std::max(16, int(w * k));
    h = std::max(16, int(h * k));
    const std::vector<std::uint8_t> px = m_view.renderToImage(w, h);
    if (px.empty()) {
        message("Export PNG", "Could not render the image (no off-screen buffer available).");
        return false;
    }
    std::string error;
    if (!imageio::writePng(path, w, h, px, error)) {
        message("Export PNG failed", error);
        return false;
    }
    say(Str("Saved %1").arg(path));
    return true;
}

bool App::printToPdf(const std::string& path, bool openAfter) {
    const float aspect = float(m_view.width()) / float(std::max(1, m_view.height()));
    const int longSide = 2000;  // about 200 dpi on an A4 page
    int w = aspect >= 1.f ? longSide : int(longSide * aspect);
    int h = aspect >= 1.f ? int(longSide / aspect) : longSide;
    w = std::max(16, w);
    h = std::max(16, h);
    const std::vector<std::uint8_t> px = m_view.renderToImage(w, h);
    if (px.empty()) {
        message("Print", "Could not render the image (no off-screen buffer available).");
        return false;
    }
    const std::string name = m_currentPath.empty() ? "EverCad model" : textutil::fileName(m_currentPath);
    std::string error;
    if (!imageio::writePdf(path, w, h, px, name, today(), error)) {
        message("Print failed", error);
        return false;
    }
    if (openAfter) {
        if (!platform::openWithDefaultApp(path)) {
            message("Print", "The page was saved as\n" + path + "\nbut no PDF viewer could be started. Open it yourself to print.");
            return false;
        }
        say("Opened the page in your PDF viewer; print it from there");
    } else {
        say(Str("Saved %1").arg(path));
    }
    return true;
}

// -------------------------------------------------------------------- UI

void App::ui(float fbScaleX, float fbScaleY) {
    m_fbScaleX = fbScaleX;
    m_fbScaleY = fbScaleY;
    const ImGuiIO& io = ImGui::GetIO();
    const float frameH = ImGui::GetFrameHeight();
    const float pad = ImGui::GetStyle().WindowPadding.y;
    const float barH = frameH + 2 * pad;

    menus();
    const float menuH = frameH;  // main menu bar height
    const float panelW = toolPanelWidth();  // left tool panel: two columns of icon buttons
    toolbar(menuH, panelW, std::max(1.f, io.DisplaySize.y - menuH - barH));
    statusBar(io.DisplaySize.y - barH, barH);

    m_viewX = panelW;
    m_viewY = menuH;
    m_viewW = std::max(1.f, io.DisplaySize.x - panelW);
    m_viewH = std::max(1.f, io.DisplaySize.y - m_viewY - barH);
    m_view.setSize(int(m_viewW), int(m_viewH), fbScaleX);

    handleInput();
    viewMenu();
    dialogs();
    manualWindow();
    logWindow();

    // Labels, the selection box and the scale bar go on the background layer, above the 3D scene and below windows.
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->PushClipRect(ImVec2(m_viewX, m_viewY), ImVec2(m_viewX + m_viewW, m_viewY + m_viewH), true);
    m_view.drawOverlay(dl, m_viewX, m_viewY);
    dl->PopClipRect();
}

void App::renderScene(int fbWidth, int fbHeight) {
    const int x = int(std::lround(m_viewX * m_fbScaleX));
    const int w = int(std::lround(m_viewW * m_fbScaleX));
    const int h = int(std::lround(m_viewH * m_fbScaleY));
    const int y = fbHeight - int(std::lround((m_viewY + m_viewH) * m_fbScaleY));  // GL origin is bottom-left
    (void)fbWidth;
    m_view.renderAntialiased(x, y, std::max(1, w), std::max(1, h));
    glViewport(x, y, std::max(1, w), std::max(1, h));
}

void App::menus() {
    auto item = [](const char* label, const char* shortcut, bool enabled = true) {
        return ImGui::MenuItem(label, shortcut, false, enabled);
    };
    if (!ImGui::BeginMainMenuBar()) return;

    if (ImGui::BeginMenu("File")) {
        if (item("New", "Ctrl+N")) newDocument();
        if (item("Open...", "Ctrl+O")) startOpen();
        if (item("Save", "Ctrl+S")) startSave(false);
        if (item("Save As...", "Ctrl+Shift+S")) startSave(true);
        if (item("Export...", "Ctrl+Shift+E")) startExport();
        if (item("Export PNG...", "")) {
            m_pending = Pending::Png;
            m_browser.open(FileBrowser::Mode::Save, "Export PNG", browseDir(), "view.png", {"png"}, "png");
        }
        ImGui::Separator();
        if (item("Print...", "Ctrl+P")) {
            const std::string p = (textutil::pathFromUtf8(platform::tempDir()) / "EverCad_print.pdf").u8string();
            printToPdf(p, true);
        }
        if (item("Save as PDF...", "")) {
            m_pending = Pending::Pdf;
            m_browser.open(FileBrowser::Mode::Save, "Save as PDF", browseDir(), "view.pdf", {"pdf"}, "pdf");
        }
        ImGui::Separator();
        if (item("Settings...", "Ctrl+,")) {
            m_settingsUnit = int(currentUnit());
            m_showSettings = true;
        }
        ImGui::Separator();
        if (item("Quit", "Ctrl+Q")) tryQuit();
        ImGui::EndMenu();
    }

    // Tools are listed in the menu they name; "Edit" gets them after Undo/Redo.
    std::vector<std::string> menuNames;
    for (const ToolInfo& t : m_view.tools().tools())
        if (!t.menu.empty() && t.menu != "Edit" && std::find(menuNames.begin(), menuNames.end(), t.menu) == menuNames.end())
            menuNames.push_back(t.menu);
    auto toolItems = [&](const std::string& menuName) {
        for (const ToolInfo& t : m_view.tools().tools()) {
            if (t.menu != menuName) continue;
            const std::string k = keyName(t.shortcut);
            if (ImGui::MenuItem(t.name.c_str(), k.c_str(), m_view.toolId() == t.id)) m_view.setTool(t.id);
        }
    };

    if (ImGui::BeginMenu("Edit")) {
        if (item("Undo", "Ctrl+Z")) m_view.undo();
        if (item("Redo", "Ctrl+Y")) m_view.redo();
        ImGui::Separator();
        toolItems("Edit");
        ImGui::Separator();
        if (item("Group", "Ctrl+G")) m_view.groupSelection();
        if (item("Ungroup", "Ctrl+Shift+G")) m_view.ungroupSelection();
        if (item("Delete", "Delete")) m_view.deleteSelection();
        if (item("Hide", "")) m_view.hideSelection();
        if (item("Unhide All", "Shift+H")) m_view.showAllHidden();
        if (ImGui::MenuItem("See Through", nullptr, m_view.document().selectionAllSeeThrough(),
                            !m_view.document().selectedGroups().empty()))
            m_view.seeThroughSelection(!m_view.document().selectionAllSeeThrough());
        if (ImGui::BeginMenu("Flip Along", m_view.document().hasSelection())) {
            if (item("Red Direction", "")) m_view.flipSelection(0);
            if (item("Green Direction", "")) m_view.flipSelection(1);
            if (item("Blue Direction", "")) m_view.flipSelection(2);
            ImGui::EndMenu();
        }
        if (item("Select All", "Ctrl+A")) m_view.selectAll();
        if (item("Delete All Guides", "")) m_view.deleteAllGuides();
        if (item("Select None", "Ctrl+Shift+A")) m_view.selectNone();
        ImGui::EndMenu();
    }
    for (const std::string& name : menuNames)
        if (ImGui::BeginMenu(name.c_str())) {
            toolItems(name);
            ImGui::EndMenu();
        }

    if (ImGui::BeginMenu("View")) {
        if (item("Zoom Extents", "Shift+Z")) m_view.zoomExtents();
        if (ImGui::BeginMenu("Standard Views")) {
            struct Std { const char* name; const char* key; Camera::StdView v; };
            const Std views[] = {{"Top", "Ctrl+1", Camera::StdView::Top},     {"Bottom", "Ctrl+2", Camera::StdView::Bottom},
                                 {"Front", "Ctrl+3", Camera::StdView::Front}, {"Back", "Ctrl+4", Camera::StdView::Back},
                                 {"Left", "Ctrl+5", Camera::StdView::Left},   {"Right", "Ctrl+6", Camera::StdView::Right},
                                 {"Iso", "Ctrl+7", Camera::StdView::Iso}};
            for (const Std& s : views)
                if (item(s.name, s.key)) m_view.setStandardView(s.v);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Show Grid", "Ctrl+Shift+D", &m_grid)) m_view.setGridVisible(m_grid);
        if (ImGui::MenuItem("Parallel Projection", "Ctrl+Shift+P", &m_parallel)) {
            m_view.setParallelProjection(m_parallel);
            say(m_parallel ? "Parallel projection" : "Perspective projection");
        }
        ImGui::Separator();
        ImGui::Text("Surface transparency: %d%%", int(m_transparency));
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
        if (ImGui::SliderFloat("##transp", &m_transparency, 0.f, 90.f, "")) m_view.setSurfaceOpacity(1.f - m_transparency / 100.f);
        if (item("Opaque Surfaces", "")) {
            m_transparency = 0.f;
            m_view.setSurfaceOpacity(1.f);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Help")) {
        if (item("User Manual", "F1")) m_showManual = true;
        if (item("Command Log", "F12")) m_showLog = true;
        ImGui::Separator();
        if (item("About EverCad", "")) m_showAbout = true;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

namespace {

// Paints the shared icon drawings (app/IconArt) into an ImGui draw list: grid point (x, y) lands at origin + scale * (x, y).
class ImGuiIconSink : public IconSink {
public:
    ImGuiIconSink(ImDrawList* dl, ImVec2 origin, float scale) : m_dl(dl), m_o(origin), m_s(scale) {}
    void fill(const std::vector<IconPt>& poly, IconColor c) override {
        const std::vector<ImVec2> pts = map(poly);
        m_dl->AddConcavePolyFilled(pts.data(), int(pts.size()), IM_COL32(c.r, c.g, c.b, c.a));
    }
    void stroke(const std::vector<IconPt>& pts, bool closed, IconColor c, float width) override {
        const std::vector<ImVec2> q = map(pts);
        m_dl->AddPolyline(q.data(), int(q.size()), IM_COL32(c.r, c.g, c.b, c.a), closed ? ImDrawFlags_Closed : 0,
                          std::max(1.f, width * m_s));
    }

private:
    std::vector<ImVec2> map(const std::vector<IconPt>& pts) const {
        std::vector<ImVec2> out;
        out.reserve(pts.size());
        for (const IconPt& p : pts) out.push_back(ImVec2(m_o.x + p.x * m_s, m_o.y + p.y * m_s));
        return out;
    }
    ImDrawList* m_dl;
    ImVec2 m_o;
    float m_s;
};

}  // namespace

float App::toolPanelWidth() const {
    const ImGuiStyle& st = ImGui::GetStyle();
    return 2 * toolButtonSize() + st.ItemSpacing.x + 2 * st.WindowPadding.x;
}

float App::toolButtonSize() const { return std::round(ImGui::GetFontSize() * 2.4f); }

// The left tool panel, laid out like the Qt version's: groups of icon buttons, two to a row. The active tool's button
// stays pressed; tools without a picture get a full-width text button.
void App::toolbar(float top, float width, float height) {
    ImGui::SetNextWindowPos(ImVec2(0, top));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##toolbar", nullptr, flags);
    const float s = toolButtonSize();
    const float bw = ImGui::GetContentRegionAvail().x;
    int column = 0;  // 0 or 1: where the next button goes
    auto header = [&](const char* name) {
        column = 0;
        ImGui::Spacing();
        ImGui::TextDisabled("%s", name);
    };
    auto place = [&] {
        if (column == 1) ImGui::SameLine();
        column = 1 - column;
    };
    // An icon button; true when clicked.
    auto iconButton = [&](const std::string& id, const std::string& tip, bool active) {
        place();
        ImGui::PushID(id.c_str());
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImVec4(0, 0, 0, 0));
        const bool clicked = ImGui::Button("##icon", ImVec2(s, s));
        ImGui::PopStyleColor();
        const ImVec2 mn = ImGui::GetItemRectMin();
        const float inset = std::round(s * 0.14f);
        ImGuiIconSink sink(ImGui::GetWindowDrawList(), ImVec2(mn.x + inset, mn.y + inset), (s - 2 * inset) / 32.f);
        drawToolIcon(id, sink);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip.c_str());
        ImGui::PopID();
        return clicked;
    };
    std::vector<std::string> placed;
    auto tool = [&](const std::string& id) {
        const ToolInfo* t = m_view.tools().find(id);
        if (!t) return;
        placed.push_back(id);
        const bool active = m_view.toolId() == t->id;
        const std::string k = keyName(t->shortcut);
        const std::string tip = t->name + (k.empty() ? "" : " (" + k + ")");
        if (hasToolIcon(t->id)) {
            if (iconButton(t->id, tip, active)) m_view.setTool(t->id);
            return;
        }
        if (column == 1) column = 0;  // a text button takes a whole row
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button(t->name.c_str(), ImVec2(bw, 0))) m_view.setTool(t->id);
        if (active) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip.c_str());
    };

    header("Principal");
    for (const char* id : {"select", "eraser", "paint"}) tool(id);
    place();
    const Color c = m_view.paintColor();
    const float sw = std::round(s * 0.7f);
    const ImVec2 at = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(at.x + (s - sw) / 2, at.y + (s - sw) / 2));
    if (ImGui::ColorButton("##paintcolor", ImVec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f), ImGuiColorEditFlags_NoTooltip,
                           ImVec2(sw, sw)))
        showColorDialog();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Paint color (used by the Paint tool)");
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPos().x, at.y + s + ImGui::GetStyle().ItemSpacing.y));

    header("Draw");
    for (const char* id : {"line", "arc", "rectangle", "circle"}) tool(id);
    header("Pipe & Duct");
    for (const char* id : {"pipe", "duct"}) tool(id);
    header("Edit");
    for (const char* id : {"move", "pushpull", "rotate", "followme", "scale", "offset"}) tool(id);
    header("Objects");
    if (iconButton("group", "Make Group (Ctrl+G)", false)) m_view.groupSelection();
    if (iconButton("ungroup", "Ungroup (Ctrl+Shift+G)", false)) m_view.ungroupSelection();
    if (iconButton("hide", "Hide the selection", false)) m_view.hideSelection();
    if (iconButton("unhide", "Unhide All (Shift+H)", false)) m_view.showAllHidden();
    header("Camera");
    for (const char* id : {"orbit", "pan", "zoom"}) tool(id);
    if (iconButton("extents", "Zoom Extents: fit the whole model (Shift+Z)", false)) m_view.zoomExtents();
    // Every other registered tool (Tape Measure, and any added later).
    bool any = false;
    for (const ToolInfo& t : m_view.tools().tools()) {
        if (std::find(placed.begin(), placed.end(), t.id) != placed.end()) continue;
        if (!any) header("Construction");
        any = true;
        tool(t.id);
    }
    ImGui::End();
}

void App::statusBar(float top, float height) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, top));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, height));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##status", nullptr, flags);

    // The exact-value box on the right: a tool turns it on with a label ("Angle"); digits typed while a tool is
    // waiting for a number land here (see handleInput).
    const float em = ImGui::GetFontSize();
    const float boxW = em * 9;
    const std::string label = (m_view.valueActive() ? m_view.valueLabel() : std::string("Value")) + ":";
    const float labelW = ImGui::CalcTextSize(label.c_str()).x;
    const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
    // Only as much of the message as fits left of the value box; the full text shows as a tooltip.
    const float room = right - boxW - labelW - ImGui::GetStyle().ItemSpacing.x * 2 - ImGui::GetCursorPosX();
    std::string brief = m_status;
    if (ImGui::CalcTextSize(brief.c_str()).x > room) {
        while (!brief.empty() && ImGui::CalcTextSize((brief + "...").c_str()).x > room) {
            do brief.pop_back();
            while (!brief.empty() && (static_cast<unsigned char>(brief.back()) & 0xC0) == 0x80);  // keep UTF-8 whole
        }
        brief += "...";
    }
    ImGui::TextUnformatted(brief.c_str());
    if (brief != m_status && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m_status.c_str());
    ImGui::SameLine(right - boxW - labelW - ImGui::GetStyle().ItemSpacing.x);
    if (!m_view.valueActive()) ImGui::BeginDisabled();
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float fh = ImGui::GetFrameHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + boxW, p.y + fh), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);
    dl->AddRect(p, ImVec2(p.x + boxW, p.y + fh), ImGui::GetColorU32(ImGuiCol_Border), 3.f);
    const std::string shown = m_view.valueText().empty() ? (m_view.valueActive() ? "type a number" : "") : m_view.valueText() + "|";
    const ImU32 tc = m_view.valueText().empty() ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : ImGui::GetColorU32(ImGuiCol_Text);
    dl->AddText(ImVec2(p.x + 5, p.y + (fh - em) * 0.5f), tc, shown.c_str());
    ImGui::Dummy(ImVec2(boxW, fh));
    if (!m_view.valueActive()) ImGui::EndDisabled();
    ImGui::End();
}

// ----------------------------------------------------------------- input

void App::handleInput() {
    ImGuiIO& io = ImGui::GetIO();
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool modal = m_browser.isOpen() || ImGui::IsPopupOpen("Settings") || ImGui::IsPopupOpen("Select Color") || ImGui::IsPopupOpen("Save changes?") || m_askSave || m_showColor || ImGui::IsPopupOpen("About EverCad") ||
                       ImGui::IsPopupOpen("##message") || m_showSettings || m_showAbout || m_showMessage;
    const bool dialogOpen = popup || modal;
    // Esc closes an open menu (keyboard navigation of menus is not enabled).
    if (popup && !modal && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::ClosePopupToLevel(0, false);
    const bool keysOk = !io.WantTextInput && !dialogOpen;

    Modifiers mods;
    mods.set(Mod::Shift, io.KeyShift);
    mods.set(Mod::Control, io.KeyCtrl);
    mods.set(Mod::Alt, io.KeyAlt);

    const ImVec2 mp = io.MousePos;
    const bool inView = mp.x >= m_viewX && mp.y >= m_viewY && mp.x < m_viewX + m_viewW && mp.y < m_viewY + m_viewH;
    const IPoint pt(int(mp.x - m_viewX), int(mp.y - m_viewY));
    const bool mouseOk = inView && !io.WantCaptureMouse && !dialogOpen;

    // --- mouse
    if (mouseOk && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_leftDown = true;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_view.mouseDoubleClick(pt, mods);
        else m_view.mouseDown(pt, mods);
    }
    if (m_leftDown && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        m_leftDown = false;
        m_view.mouseUp(pt, mods);
    }
    if (mouseOk && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) m_navigating = true;
    // A right click that did not drag (a drag orbits) opens the view's menu, as in SketchUp.
    if (mouseOk && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16.f) {
        m_menuPt = pt;
        m_openViewMenu = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_navigating = false;

    const bool moved = io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f;
    if (m_navigating && moved) {
        const int dx = int(std::lround(io.MouseDelta.x)), dy = int(std::lround(io.MouseDelta.y));
        if (io.KeyShift) m_view.pan(pt, dx, dy);
        else m_view.orbit(pt, dx, dy);
    } else if (!m_navigating && moved && (mouseOk || m_leftDown)) {
        m_view.mouseMove(pt, mods);
    }
    if (mouseOk && io.MouseWheel != 0.f) m_view.wheel(pt, io.MouseWheel * 120.f);

    if (!keysOk) return;

    // --- value box: typed characters go to the box while a tool wants a number
    bool consumed[256] = {};
    for (int i = 0; i < io.InputQueueCharacters.Size; ++i) {
        const unsigned c = io.InputQueueCharacters[i];
        if (m_view.valueChar(c)) {
            if (c < 128) consumed[std::toupper(int(c))] = true;
        }
    }
    bool valueKey = false;
    if (m_view.valueActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) {
            m_view.valueBackspace();
            valueKey = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
            m_view.valueEnter();
            valueKey = true;
        }
    }
    (void)valueKey;

    // --- commands
    const bool ctrlOnly = io.KeyCtrl && !io.KeyShift && !io.KeyAlt;
    (void)ctrlOnly;
    if (chord(ImGuiKey_N, true)) newDocument();
    if (chord(ImGuiKey_O, true)) startOpen();
    if (chord(ImGuiKey_S, true)) startSave(false);
    if (chord(ImGuiKey_S, true, true)) startSave(true);
    if (chord(ImGuiKey_E, true, true)) startExport();
    if (chord(ImGuiKey_P, true)) printToPdf((textutil::pathFromUtf8(platform::tempDir()) / "EverCad_print.pdf").u8string(), true);
    if (chord(ImGuiKey_Comma, true)) {
        m_settingsUnit = int(currentUnit());
        m_showSettings = true;
    }
    if (chord(ImGuiKey_Q, true)) tryQuit();
    if (chord(ImGuiKey_Z, true)) m_view.undo();
    if (chord(ImGuiKey_Y, true) || chord(ImGuiKey_Z, true, true)) m_view.redo();
    if (chord(ImGuiKey_G, true)) m_view.groupSelection();
    if (chord(ImGuiKey_G, true, true)) m_view.ungroupSelection();
    if (chord(ImGuiKey_A, true)) m_view.selectAll();
    if (chord(ImGuiKey_A, true, true)) m_view.selectNone();
    if (chord(ImGuiKey_0, true)) m_view.zoomExtents();
    const Camera::StdView std7[] = {Camera::StdView::Top,  Camera::StdView::Bottom, Camera::StdView::Front, Camera::StdView::Back,
                                    Camera::StdView::Left, Camera::StdView::Right,  Camera::StdView::Iso};
    for (int i = 0; i < 7; ++i)
        if (chord(ImGuiKey(ImGuiKey_1 + i), true)) m_view.setStandardView(std7[i]);
    if (chord(ImGuiKey_D, true, true)) {
        m_grid = !m_grid;
        m_view.setGridVisible(m_grid);
    }
    if (chord(ImGuiKey_P, true, true)) {
        m_parallel = !m_parallel;
        m_view.setParallelProjection(m_parallel);
        say(m_parallel ? "Parallel projection" : "Perspective projection");
    }
    if (chord(ImGuiKey_Delete, false)) m_view.deleteSelection();
    if (chord(ImGuiKey_H, false, true)) m_view.showAllHidden();  // H alone is the Pan tool, as in SketchUp
    if (chord(ImGuiKey_Z, false, true)) m_view.zoomExtents();    // as in SketchUp
    if (chord(ImGuiKey_F1, false)) m_showManual = true;
    if (chord(ImGuiKey_F12, false)) m_showLog = !m_showLog;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_view.cancelCurrent();

    // --- tools: one-key shortcuts (not with Ctrl/Alt/Shift), and the keys the tools read themselves
    if (!io.KeyCtrl && !io.KeyAlt && !io.KeyShift) {
        for (const ToolInfo& t : m_view.tools().tools()) {
            const ImGuiKey k = imguiKeyFor(t.shortcut);
            if (k == ImGuiKey_None) continue;
            if (t.shortcut < 256 && consumed[std::toupper(t.shortcut)]) continue;
            // While a gesture is going on, X / Y / Z lock an axis instead of switching tools (Z is also Zoom).
            if ((t.shortcut == Key::X || t.shortcut == Key::Y || t.shortcut == Key::Z) && m_view.toolBusy()) continue;
            if (ImGui::IsKeyPressed(k, false)) m_view.setTool(t.id);
        }
    }
    if (!io.KeyCtrl && !io.KeyAlt) {
        static const int toolKeys[] = {Key::X, Key::Y, Key::Z, Key::Left, Key::Right, Key::Up, Key::Down};
        for (int code : toolKeys) {
            if (code < 256 && consumed[code]) continue;
            if (ImGui::IsKeyPressed(imguiKeyFor(code), false)) m_view.keyPress(code);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_LeftShift, false) || ImGui::IsKeyPressed(ImGuiKey_RightShift, false)) m_view.keyPress(Key::Shift);
    }
}

// --------------------------------------------------------------- dialogs

void App::showColorDialog() {
    m_colorBefore = m_view.paintColor();
    m_cR = m_colorBefore.r;
    m_cG = m_colorBefore.g;
    m_cB = m_colorBefore.b;
    colorFromRgb();
    m_showColor = true;
}

void App::colorFromRgb() {
    float h = 0, s = 0, v = 0;
    ImGui::ColorConvertRGBtoHSV(m_cR / 255.f, m_cG / 255.f, m_cB / 255.f, h, s, v);
    if (s > 0.f && v > 0.f) m_cH = std::clamp(int(std::lround(h * 360.f)), 0, 359);  // keep the hue for gray/black
    m_cS = std::clamp(int(std::lround(s * 255.f)), 0, 255);
    m_cV = std::clamp(int(std::lround(v * 255.f)), 0, 255);
}

void App::colorFromHsv() {
    float r = 0, g = 0, b = 0;
    ImGui::ColorConvertHSVtoRGB(m_cH / 360.f, m_cS / 255.f, m_cV / 255.f, r, g, b);
    m_cR = std::clamp(int(std::lround(r * 255.f)), 0, 255);
    m_cG = std::clamp(int(std::lround(g * 255.f)), 0, 255);
    m_cB = std::clamp(int(std::lround(b * 255.f)), 0, 255);
}

// A "Select Color" dialog in the familiar layout: basic colors, custom colors, a hue/saturation square with a
// brightness bar, a preview and numeric fields for hue/sat/val and red/green/blue.
void App::colorDialog() {
    const float em = ImGui::GetFontSize();
    if (m_showColor) {
        ImGui::OpenPopup("Select Color");
        m_showColor = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Select Color", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto u32 = [](int r, int g, int b) { return IM_COL32(r, g, b, 255); };
    bool apply = false;  // the paint color follows what is chosen

    ImGui::BeginGroup();  // left: basic and custom colors
    ImGui::TextUnformatted("Basic colors");
    static const int kBasic[48][3] = {
        {0, 0, 0},       {170, 0, 0},     {0, 85, 0},      {170, 85, 0},    {0, 170, 0},     {170, 170, 0},   {0, 255, 0},     {170, 255, 0},
        {0, 0, 127},     {170, 0, 127},   {0, 85, 127},    {170, 85, 127},  {0, 170, 127},   {170, 170, 127}, {0, 255, 127},   {170, 255, 127},
        {0, 0, 255},     {170, 0, 255},   {0, 85, 255},    {170, 85, 255},  {0, 170, 255},   {170, 170, 255}, {0, 255, 255},   {170, 255, 255},
        {85, 0, 0},      {255, 0, 0},     {85, 85, 0},     {255, 85, 0},    {85, 170, 0},    {255, 170, 0},   {85, 255, 0},    {255, 255, 0},
        {85, 0, 127},    {255, 0, 127},   {85, 85, 127},   {255, 85, 127},  {85, 170, 127},  {255, 170, 127}, {85, 255, 127},  {255, 255, 127},
        {85, 0, 255},    {255, 0, 255},   {85, 85, 255},   {255, 85, 255},  {85, 170, 255},  {255, 170, 255}, {85, 255, 255},  {255, 255, 255}};
    const float sw = em * 1.25f, gap = 3.f;
    auto swatch = [&](const char* id, ImU32 fill, bool empty) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool hit = ImGui::InvisibleButton(id, ImVec2(sw, sw * 0.9f));
        dl->AddRectFilled(p, ImVec2(p.x + sw, p.y + sw * 0.9f), empty ? IM_COL32(255, 255, 255, 255) : fill);
        dl->AddRect(p, ImVec2(p.x + sw, p.y + sw * 0.9f), IM_COL32(120, 120, 120, 255));
        return hit;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (int i = 0; i < 48; ++i) {
        if (i % 8) ImGui::SameLine();
        ImGui::PushID(i);
        if (swatch("b", u32(kBasic[i][0], kBasic[i][1], kBasic[i][2]), false)) {
            m_cR = kBasic[i][0];
            m_cG = kBasic[i][1];
            m_cB = kBasic[i][2];
            colorFromRgb();
            apply = true;
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, em * 0.6f));
    ImGui::TextUnformatted("Custom colors");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (int i = 0; i < 16; ++i) {
        if (i % 8) ImGui::SameLine();
        ImGui::PushID(100 + i);
        const Color& c = m_custom[size_t(i)];
        if (swatch("c", c.set ? u32(c.r, c.g, c.b) : 0, !c.set) && c.set) {
            m_cR = c.r;
            m_cG = c.g;
            m_cB = c.b;
            colorFromRgb();
            apply = true;
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, em * 0.4f));
    if (ImGui::Button("Add to Custom Colors", ImVec2(8 * sw + 7 * gap, 0))) {
        m_custom[size_t(m_customNext)] = Color::rgb(std::uint8_t(m_cR), std::uint8_t(m_cG), std::uint8_t(m_cB));
        m_customNext = (m_customNext + 1) % 16;
    }
    ImGui::EndGroup();

    ImGui::SameLine(0, em * 1.5f);
    ImGui::BeginGroup();  // right: picker, preview and numbers
    {
        const float W = em * 11.f, H = em * 10.f, barW = em * 1.1f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        // hue (left to right) x saturation (top = full) at full brightness
        const int nx = 96, ny = 64;
        for (int ix = 0; ix < nx; ++ix)
            for (int iy = 0; iy < ny; ++iy) {
                float r, g, b;
                ImGui::ColorConvertHSVtoRGB((ix + 0.5f) / nx, 1.f - (iy + 0.5f) / ny, 1.f, r, g, b);
                dl->AddRectFilled(ImVec2(p.x + W * ix / nx, p.y + H * iy / ny),
                                  ImVec2(p.x + W * (ix + 1) / nx + 0.5f, p.y + H * (iy + 1) / ny + 0.5f), ImColor(r, g, b));
            }
        ImGui::InvisibleButton("##hs", ImVec2(W, H));
        if (ImGui::IsItemActive()) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            m_cH = std::clamp(int((m.x - p.x) / W * 360.f), 0, 359);
            m_cS = std::clamp(int((1.f - (m.y - p.y) / H) * 255.f + 0.5f), 0, 255);
            colorFromHsv();
            apply = true;
        }
        const ImVec2 cp(p.x + W * m_cH / 360.f, p.y + H * (1.f - m_cS / 255.f));
        dl->AddLine(ImVec2(cp.x - 6, cp.y), ImVec2(cp.x + 6, cp.y), IM_COL32(0, 0, 0, 255), 2.f);
        dl->AddLine(ImVec2(cp.x, cp.y - 6), ImVec2(cp.x, cp.y + 6), IM_COL32(0, 0, 0, 255), 2.f);
        dl->AddRect(p, ImVec2(p.x + W, p.y + H), IM_COL32(120, 120, 120, 255));

        // brightness bar: the chosen hue/saturation at full brightness down to black
        ImGui::SameLine(0, em * 1.f);
        const ImVec2 q = ImGui::GetCursorScreenPos();
        float tr, tg, tb;
        ImGui::ColorConvertHSVtoRGB(m_cH / 360.f, m_cS / 255.f, 1.f, tr, tg, tb);
        dl->AddRectFilledMultiColor(q, ImVec2(q.x + barW, q.y + H), ImColor(tr, tg, tb), ImColor(tr, tg, tb), IM_COL32_BLACK, IM_COL32_BLACK);
        ImGui::InvisibleButton("##val", ImVec2(barW + em * 0.8f, H));
        if (ImGui::IsItemActive()) {
            m_cV = std::clamp(int((1.f - (ImGui::GetIO().MousePos.y - q.y) / H) * 255.f + 0.5f), 0, 255);
            colorFromHsv();
            apply = true;
        }
        const float my = q.y + H * (1.f - m_cV / 255.f);
        dl->AddTriangleFilled(ImVec2(q.x + barW + 1, my), ImVec2(q.x + barW + em * 0.6f, my - 5), ImVec2(q.x + barW + em * 0.6f, my + 5), IM_COL32(0, 0, 0, 255));
        dl->AddRect(q, ImVec2(q.x + barW, q.y + H), IM_COL32(120, 120, 120, 255));
    }
    ImGui::Dummy(ImVec2(0, em * 0.5f));
    ImGui::BeginGroup();  // preview
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + em * 3.f, p.y + em * 4.6f), u32(m_cR, m_cG, m_cB));
        dl->AddRect(p, ImVec2(p.x + em * 3.f, p.y + em * 4.6f), IM_COL32(120, 120, 120, 255));
        ImGui::Dummy(ImVec2(em * 3.f, em * 4.6f));
    }
    ImGui::EndGroup();
    ImGui::SameLine(0, em * 1.f);
    ImGui::BeginGroup();
    {
        const float fw = em * 6.5f;
        auto field = [&](const char* label, const char* id, int* v, int hi) {
            const float lx = ImGui::GetCursorPosX();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(0, 0);
            ImGui::SetCursorPosX(lx + em * 3.6f);
            ImGui::SetNextItemWidth(fw);
            const bool ch = ImGui::InputInt(id, v, 1, 10);
            *v = std::clamp(*v, 0, hi);
            return ch;
        };
        const float x0 = ImGui::GetCursorPosX();
        bool hsv = false, rgb = false;
        hsv |= field("Hue:", "##h", &m_cH, 359);
        ImGui::SameLine(0, em * 1.5f);
        rgb |= field("Red:", "##r", &m_cR, 255);
        hsv |= field("Sat:", "##s", &m_cS, 255);
        ImGui::SameLine(0, em * 1.5f);
        rgb |= field("Green:", "##g", &m_cG, 255);
        hsv |= field("Val:", "##v", &m_cV, 255);
        ImGui::SameLine(0, em * 1.5f);
        rgb |= field("Blue:", "##b", &m_cB, 255);
        (void)x0;
        if (hsv) colorFromHsv();
        else if (rgb) colorFromRgb();
        apply = apply || hsv || rgb;
    }
    ImGui::EndGroup();
    ImGui::EndGroup();

    ImGui::Dummy(ImVec2(0, em * 0.4f));
    const float bw = em * 8.f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 2 * bw - ImGui::GetStyle().ItemSpacing.x);
    if (apply) m_view.setPaintColor(Color::rgb(std::uint8_t(m_cR), std::uint8_t(m_cG), std::uint8_t(m_cB)));
    if (ImGui::Button("OK", ImVec2(bw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(bw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        m_view.setPaintColor(m_colorBefore);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::viewMenu() {
    Document& doc = m_view.document();
    if (m_openViewMenu) {
        m_openViewMenu = false;
        // Like SketchUp, right-clicking a group that is not selected selects it first.
        const int under = m_view.groupAt(m_menuPt);
        if (under >= 0) {
            const std::vector<int> sel = doc.selectedGroups();
            if (std::find(sel.begin(), sel.end(), under) == sel.end()) m_view.selectGroupInOutliner(under);
        }
        ImGui::OpenPopup("##viewmenu");
    }
    if (!ImGui::BeginPopup("##viewmenu")) return;
    const IPoint pt = m_menuPt;
    const int under = m_view.groupAt(pt);
    const std::vector<int> groups = doc.selectedGroups();
    const bool any = doc.hasSelection();
    bool locked = false, unlocked = false;
    for (int g : groups) (doc.groupLockedFlag(g) ? locked : unlocked) = true;
    Vec3 center;
    const bool circle = m_view.centerAt(pt, center);
    bool shown = false;
    auto item = [&](const char* label, bool enabled = true, bool checked = false) {
        shown = true;
        return ImGui::MenuItem(label, nullptr, checked, enabled);
    };
    if (under >= 0 && item("Edit Group", !doc.isLocked(under))) m_view.editGroupAt(pt);
    if (doc.context() >= 0 && item("Close Group")) m_view.closeGroup();
    if (any && item("Make Group")) m_view.groupSelection();
    if (unlocked && item("Explode")) m_view.ungroupSelection();
    if (unlocked && item("Lock")) m_view.lockSelection(true);
    if (locked && item("Unlock")) m_view.lockSelection(false);
    if (any && ImGui::BeginMenu("Flip Along")) {
        shown = true;
        if (ImGui::MenuItem("Red Direction")) m_view.flipSelection(0);
        if (ImGui::MenuItem("Green Direction")) m_view.flipSelection(1);
        if (ImGui::MenuItem("Blue Direction")) m_view.flipSelection(2);
        ImGui::EndMenu();
    } else if (any) {
        shown = true;
    }
    if (!groups.empty()) {
        const bool all = doc.selectionAllSeeThrough();
        if (item("See Through", true, all)) m_view.seeThroughSelection(!all);
    }
    if (shown) ImGui::Separator();
    if (any) {
        if (item("Cut", !locked)) m_view.cutSelection();
        if (item("Copy")) m_view.copySelection();
    }
    if (m_view.hasClipboard()) {
        if (item("Paste")) m_view.paste();
        if (item("Paste in Place")) m_view.pasteInPlace();
    }
    if (circle) {
        ImGui::Separator();
        if (item("Find Center")) m_view.findCenter(pt);
    }
    if (!shown) ImGui::TextDisabled("Nothing here: right-click an object");
    ImGui::EndPopup();
}

void App::dialogs() {
    std::string path;
    if (m_browser.draw(path)) {
        rememberDir(path);
        const Pending what = m_pending;
        m_pending = Pending::None;
        switch (what) {
        case Pending::Open: loadFile(path); break;
        case Pending::SaveAs: saveTo(path); break;
        case Pending::Export: {
            const FileFormat* fmt = m_formats.forPath(path, /*forImport=*/false);
            std::string error;
            if (!fmt) message("Export", "Unsupported file type: ." + textutil::extension(path));
            else if (!fmt->exportFile(path, m_view.document(), error)) message("Export failed", error);
            else say(Str("Exported %1").arg(path));
            break;
        }
        case Pending::Png: exportPng(path); break;
        case Pending::Pdf: printToPdf(path, false); break;
        case Pending::Log:
            if (saveCommandLog(path)) say(Str("Saved command log %1").arg(path));
            else message("Command log", "Could not write the file.");
            break;
        case Pending::None: break;
        }
    }

    if (!m_browser.isOpen() && !m_askSave && !ImGui::IsPopupOpen("Save changes?")) m_quitAfterSave = false;  // Save As was cancelled

    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 center = vp->GetCenter();
    const float em = ImGui::GetFontSize();

    if (m_askSave) {
        ImGui::OpenPopup("Save changes?");
        m_askSave = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Save changes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string name = m_currentPath.empty() ? "this model" : textutil::fileName(m_currentPath);
        ImGui::Text("Do you want to save the changes to %s before closing?", name.c_str());
        ImGui::TextDisabled("If you don't save, your changes are lost.");
        ImGui::Dummy(ImVec2(0, em * 0.5f));
        if (ImGui::Button("Save", ImVec2(em * 7, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
            ImGui::CloseCurrentPopup();
            m_quitAfterSave = true;
            if (!m_currentPath.empty()) {
                if (!saveTo(m_currentPath)) m_quitAfterSave = false;  // an error message is showing; stay open
            } else {
                startSave(true);  // pick a name first; quits when the file is written
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save", ImVec2(em * 7, 0))) {
            ImGui::CloseCurrentPopup();
            m_quit = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(em * 7, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    colorDialog();

    if (m_showSettings) ImGui::OpenPopup("Settings");
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        m_showSettings = false;
        const auto& units = allUnits();
        ImGui::TextUnformatted("Length units:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::BeginCombo("##units", unitInfo(Unit(m_settingsUnit)).name)) {
            for (const UnitInfo& u : units)
                if (ImGui::Selectable(u.name, int(u.unit) == m_settingsUnit)) m_settingsUnit = int(u.unit);
            ImGui::EndCombo();
        }
        ImGui::PushTextWrapPos(em * 30);
        ImGui::TextWrapped("Changes how lengths are shown and how coarse snapping and the grid are.\n"
                           "Existing geometry is not changed or rescaled.");
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(em * 6, 0))) {
            applyUnit(m_settingsUnit);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(em * 6, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (m_showAbout) ImGui::OpenPopup("About EverCad");
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("About EverCad", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        m_showAbout = false;
        ImGui::TextUnformatted("EverCad");
        ImGui::TextUnformatted("A small SketchUp-style 3D modeler for Linux and Windows.");
        ImGui::TextUnformatted("C++17, OpenGL 3.3, GLFW and Dear ImGui.");
        ImGui::Spacing();
        ImGui::TextUnformatted("Help > User Manual (F1) explains every tool.");
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(em * 6, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (m_showMessage) ImGui::OpenPopup("##message");
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("##message", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        m_showMessage = false;
        ImGui::TextUnformatted(m_msgTitle.c_str());
        ImGui::Separator();
        ImGui::PushTextWrapPos(em * 32);
        ImGui::TextWrapped("%s", m_msgText.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(em * 6, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

bool App::saveCommandLog(const std::string& path) const {
    std::ofstream out(textutil::pathFromUtf8(path), std::ios::binary);
    if (!out) return false;
    out << m_view.commandLog().text();
    return bool(out);
}

void App::saveSessionLog() const {
    if (m_view.commandLog().lines().size() < 3) return;  // nothing worth keeping
    saveCommandLog((textutil::pathFromUtf8(Settings::filePath()).parent_path() / "last_session.log").u8string());
}

// A window that shows, as plain text, everything done in this session (tool, clicks, typed values, commands).
// Copy it or save it, and send it with a bug report: evercad_replay plays it back and reproduces the model.
void App::logWindow() {
    if (!m_showLog) return;
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 34, em * 24), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - em * 36, em * 4), ImGuiCond_Appearing);
    if (!ImGui::Begin("Command log", &m_showLog)) {
        ImGui::End();
        return;
    }
    const CommandLog& log = m_view.commandLog();
    if (m_logRevision != log.revision()) {
        m_logRevision = log.revision();
        m_logShown = log.tail(1500);
        m_logScroll = true;
    }
    ImGui::TextWrapped("Every step you do is written here as a command. Copy or save it and send it along with a problem report: "
                       "it replays the same steps exactly.");
    if (ImGui::Button("Copy all")) ImGui::SetClipboardText(log.text().c_str());
    ImGui::SameLine();
    if (ImGui::Button("Save...")) {
        m_pending = Pending::Log;
        m_browser.open(FileBrowser::Mode::Save, "Save command log", browseDir(), "evercad_commands.log", {"log", "txt"}, "log");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%d lines", int(log.lines().size()));
    ImGui::BeginChild("##logtext", ImVec2(0, 0), true);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(m_logShown.c_str());
    ImGui::PopTextWrapPos();
    if (m_logScroll) {
        ImGui::SetScrollHereY(1.f);
        m_logScroll = false;
    }
    ImGui::EndChild();
    ImGui::End();
}

void App::manualWindow() {
    if (!m_showManual) return;
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 52, em * 40), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(em * 6, em * 5), ImGuiCond_Appearing);
    if (!ImGui::Begin("EverCad manual", &m_showManual)) {
        ImGui::End();
        return;
    }
    if (m_toolRows.empty()) {
        // Each tool is created once, with a throw-away context, only to read its hint text.
        Document doc;
        History history;
        ToolContext ctx{doc, history, [](const Str&) {}, Color::rgb(231, 76, 60), nullptr};
        for (const ToolInfo& info : m_view.tools().tools())
            m_toolRows.push_back({info.name, keyName(info.shortcut), info.menu.empty() ? "Toolbar" : info.menu + " menu",
                                  info.create(ctx)->hint()});
    }
    const float base = ImGui::GetStyle().FontSizeBase;
    for (const ManualBlock& b : manualBlocks()) {
        switch (b.kind) {
        case MB_H1:
            ImGui::PushFont(nullptr, base * 1.6f);
            ImGui::TextWrapped("%s", b.text);
            ImGui::PopFont();
            ImGui::Spacing();
            break;
        case MB_H2:
            ImGui::Spacing();
            ImGui::PushFont(nullptr, base * 1.25f);
            ImGui::TextWrapped("%s", b.text);
            ImGui::PopFont();
            ImGui::Separator();
            break;
        case MB_P:
            ImGui::TextWrapped("%s", b.text);
            ImGui::Spacing();
            break;
        case MB_LI:
            ImGui::Bullet();
            ImGui::TextWrapped("%s", b.text);
            break;
        case MB_TABLE: {
            std::vector<std::vector<std::string>> rows;
            std::string text = b.text;
            size_t pos = 0;
            while (pos <= text.size()) {
                size_t e = text.find('\n', pos);
                if (e == std::string::npos) e = text.size();
                std::vector<std::string> cells;
                size_t cp = pos;
                const std::string line = text.substr(pos, e - pos);
                cp = 0;
                while (cp <= line.size()) {
                    size_t t = line.find('\t', cp);
                    if (t == std::string::npos) t = line.size();
                    cells.push_back(line.substr(cp, t - cp));
                    cp = t + 1;
                }
                rows.push_back(cells);
                pos = e + 1;
            }
            if (rows.empty()) break;
            if (ImGui::BeginTable("##t", int(rows[0].size()), ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                for (const std::string& h : rows[0]) ImGui::TableSetupColumn(h.c_str());
                ImGui::TableHeadersRow();
                for (size_t r = 1; r < rows.size(); ++r) {
                    ImGui::TableNextRow();
                    for (const std::string& c : rows[r]) {
                        ImGui::TableNextColumn();
                        ImGui::TextWrapped("%s", c.c_str());
                    }
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            break;
        }
        case MB_TOOLS:
            if (ImGui::BeginTable("##tools", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Tool", 0, 1.f);
                ImGui::TableSetupColumn("Key", 0, 0.6f);
                ImGui::TableSetupColumn("Where", 0, 1.f);
                ImGui::TableSetupColumn("How to use it", 0, 5.f);
                ImGui::TableHeadersRow();
                for (const ToolRow& r : m_toolRows) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextWrapped("%s", r.name.c_str());
                    ImGui::TableNextColumn(); ImGui::TextWrapped("%s", r.key.c_str());
                    ImGui::TableNextColumn(); ImGui::TextWrapped("%s", r.where.c_str());
                    ImGui::TableNextColumn(); ImGui::TextWrapped("%s", r.hint.c_str());
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            break;
        }
    }
    ImGui::End();
}
