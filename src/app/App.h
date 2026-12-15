#pragma once

#include "app/FileBrowser.h"
#include "app/Settings.h"
#include "app/View.h"
#include "io/FileFormat.h"

#include <array>
#include <string>
#include <vector>

// The whole program on top of Dear ImGui: menus, toolbar, status bar, value box, dialogs and the 3D view.
// It knows nothing about GLFW: main.cpp creates the window, runs the ImGui frame and calls ui() and
// renderScene(); the tests do the same with a fake window.
class App {
public:
    App();

    // Light theme with visible frames; main.cpp and the tests call it once after creating the ImGui context.
    static void setupStyle();

    // Needs a current GL 3.3 context with gl::load() done. False if the shaders did not compile.
    bool initGL();
    const std::string& glError() const { return m_view.renderError(); }
    // Call before the GL context / window is destroyed (see View::releaseGL).
    void releaseGL() { m_view.releaseGL(); }

    // Build this frame's interface and handle input. Call between ImGui::NewFrame() and ImGui::Render().
    // `fbScale` = framebuffer pixels per ImGui unit (the HiDPI factor).
    void ui(float fbScaleX, float fbScaleY);
    // Draw the 3D view into its part of the window. Call after ImGui::Render(), before the ImGui draw data is
    // rendered. fbWidth/fbHeight = framebuffer size in pixels.
    void renderScene(int fbWidth, int fbHeight);

    bool wantsQuit() const { return m_quit; }
    void requestQuit() { m_quit = true; }  // quits at once, without asking
    // Quit, but first ask "Save changes?" if the model has unsaved changes (window close button, File > Quit, Ctrl+Q).
    void tryQuit();
    bool isModified() const { return m_view.history().stateId() != m_savedState; }
    std::string title() const { return m_title + (isModified() ? " *" : ""); }

    View& view() { return m_view; }
    float viewX() const { return m_viewX; }  // where the 3D view starts, in window (ImGui) units
    float viewY() const { return m_viewY; }
    void showColorDialog();  // the "Select Color" dialog for the paint color (also used by the tests)
    Settings& settings() { return m_settings; }
    void loadFile(const std::string& path);   // File > Open without the dialog (also the command line argument)
    bool saveTo(const std::string& path);
    bool printToPdf(const std::string& path, bool openAfter);
    bool exportPng(const std::string& path);
    void showManual(bool on) { m_showManual = on; }
    void showCommandLog(bool on) { m_showLog = on; }
    // The command log as text, and writing it to a file (also done at exit into the settings folder).
    std::string commandLogText() const { return m_view.commandLog().text(); }
    bool saveCommandLog(const std::string& path) const;
    void saveSessionLog() const;  // <settings folder>/last_session.log

private:
    enum class Pending { None, Open, SaveAs, Export, Png, Pdf, Log };

    void menus();
    void toolbar(float top, float width, float height);  // the left tool panel
    float toolPanelWidth() const;
    float toolButtonSize() const;
    void statusBar(float top, float height);
    void dialogs();
    void manualWindow();
    void logWindow();
    void viewMenu();  // right-click menu of the 3D view (a right click that did not drag: dragging orbits)
    void handleInput();
    void message(const std::string& title, const std::string& text);
    void newDocument();
    void startOpen();
    void startSave(bool askForName);
    void startExport();
    void updateTitle();
    void applyUnit(int unit);
    void say(const Str& s) { m_status = s; }
    std::string browseDir() const;
    void rememberDir(const std::string& path);

    View m_view;
    FormatRegistry m_formats;
    Settings m_settings;
    FileBrowser m_browser;
    Pending m_pending = Pending::None;

    std::string m_currentPath, m_title = "EverCad";
    std::string m_status;
    bool m_quit = false;
    unsigned long long m_savedState = 1;  // History::stateId() at the last save / open / new
    bool m_askSave = false, m_quitAfterSave = false;
    void markSaved() { m_savedState = m_view.history().stateId(); }

    // Layout (ImGui units) and what the view needs to know about the pointer.
    float m_viewX = 0, m_viewY = 0, m_viewW = 100, m_viewH = 100;
    float m_fbScaleX = 1, m_fbScaleY = 1;
    bool m_leftDown = false, m_navigating = false;
    bool m_openViewMenu = false;  // open the right-click menu this frame
    IPoint m_menuPt;              // where the right click was (view pixels)
    bool m_valueDirty = false;

    bool m_showManual = false, m_showSettings = false, m_showAbout = false, m_showMessage = false;
    bool m_showColor = false;
    bool m_showLog = false;
    std::string m_logShown;     // text of the command log window, rebuilt when the log changes
    unsigned m_logRevision = ~0u;
    bool m_logScroll = true;
    // "Select Color" dialog state: hue 0-359, saturation and value 0-255, red/green/blue 0-255.
    int m_cH = 0, m_cS = 0, m_cV = 0, m_cR = 0, m_cG = 0, m_cB = 0;
    Color m_colorBefore;                 // restored by Cancel
    std::array<Color, 16> m_custom{};    // the "Custom colors" slots
    int m_customNext = 0;
    void colorFromRgb();
    void colorFromHsv();
    void colorDialog();
    int m_settingsUnit = 0;
    std::string m_msgTitle, m_msgText;
    float m_transparency = 0.f;  // percent
    bool m_grid = true, m_parallel = false;

    struct ToolRow {
        std::string name, key, where, hint;
    };
    std::vector<ToolRow> m_toolRows;  // for the manual, built on first use
};
