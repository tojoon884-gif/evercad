// Headless test of the whole interface: runs the real App with Dear ImGui and the real OpenGL renderer
// (Mesa software rendering under Xvfb on Linux), drives it with synthetic mouse and key events, checks the
// model, and saves screenshots. Only GLFW is left out: it just forwards window events to the same ImGui IO
// calls used here. Run:  xvfb-run -a ./gui_harness <output dir>
//
// No GLX headers are needed: the few GLX entry points are looked up in libGL.so.1 at run time.
#include "app/App.h"
#include "io/ImageIO.h"
#include "io/TextUtil.h"
#include "render/GL.h"
#include "render/Offscreen.h"

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

// --- minimal GLX
using GLXContext = void*;
using GLXFBConfig = void*;
using GLXDrawable = unsigned long;
using FnChoose = GLXFBConfig* (*)(Display*, int, const int*, int*);
using FnVisual = XVisualInfo* (*)(Display*, GLXFBConfig);
using FnMake = int (*)(Display*, GLXDrawable, GLXContext);
using FnCreate = GLXContext (*)(Display*, GLXFBConfig, GLXContext, int, const int*);
using FnProc = void* (*)(const unsigned char*);

const int W = 1280, H = 800;
}  // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(out);
    ::setenv("XDG_CONFIG_HOME", (out + "/cfg").c_str(), 1);  // never touch the real settings

    void* libgl = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!libgl) { std::puts("libGL.so.1 not found"); return 2; }
    auto choose = (FnChoose)dlsym(libgl, "glXChooseFBConfig");
    auto visual = (FnVisual)dlsym(libgl, "glXGetVisualFromFBConfig");
    auto makeCur = (FnMake)dlsym(libgl, "glXMakeContextCurrent");
    (void)makeCur;
    auto makeCurrent = (int (*)(Display*, GLXDrawable, GLXContext))dlsym(libgl, "glXMakeCurrent");
    auto getProc = (FnProc)dlsym(libgl, "glXGetProcAddressARB");
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) { std::puts("no X display (run under xvfb-run)"); return 2; }

    const int fbAttr[] = {0x8010, 1, 0x8011, 1, 8, 8, 9, 8, 10, 8, 12, 24, 5, 1, 0};
    int n = 0;
    GLXFBConfig* cfgs = choose(dpy, DefaultScreen(dpy), fbAttr, &n);
    if (!cfgs || n == 0) { std::puts("no FBConfig"); return 2; }
    XVisualInfo* vi = visual(dpy, cfgs[0]);
    XSetWindowAttributes swa{};
    swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
    Window win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, W, H, 0, vi->depth, InputOutput, vi->visual, CWColormap, &swa);
    XMapWindow(dpy, win);
    auto createCtx = (FnCreate)getProc((const unsigned char*)"glXCreateContextAttribsARB");
    const int ctxAttr[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
    GLXContext ctx = createCtx(dpy, cfgs[0], nullptr, 1, ctxAttr);
    if (!ctx || !makeCurrent(dpy, win, ctx)) { std::puts("could not make a GL 3.3 core context"); return 2; }
    const char* missing = nullptr;
    if (!gl::load([](const char* name) { return (void*)((FnProc)dlsym(dlopen("libGL.so.1", RTLD_NOW), "glXGetProcAddressARB"))((const unsigned char*)name); }, &missing)) {
        std::printf("GL function missing: %s\n", missing ? missing : "?");
        return 2;
    }
    std::printf("GL: %s | %s\n", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(W, H);
    App::setupStyle();
    ImGui_ImplOpenGL3_Init("#version 330 core");

    App app;
    if (!app.initGL()) { std::printf("renderer: %s\n", app.glError().c_str()); return 2; }

    Offscreen fbo;
    fbo.create(W, H);
    std::vector<std::uint8_t> last;
    auto frame = [&](int count = 1) {
        for (int i = 0; i < count; ++i) {
            io.DeltaTime = 1.f / 60.f;
            ImGui_ImplOpenGL3_NewFrame();
            ImGui::NewFrame();
            app.ui(1.f, 1.f);
            ImGui::Render();
            fbo.begin();
            glClearColor(0.5f, 0.5f, 0.5f, 1.f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            app.renderScene(W, H);
            glViewport(0, 0, W, H);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            last = fbo.readRgba();
            fbo.end();
        }
    };
    auto shot = [&](const char* name) {
        std::string err;
        imageio::writePng(out + "/" + name, W, H, last, err);
    };
    auto mouse = [&](float x, float y) { io.AddMousePosEvent(x, y); frame(2); };
    auto button = [&](int b, bool down) { io.AddMouseButtonEvent(b, down); frame(2); };
    auto click = [&](float x, float y) { mouse(x, y); button(0, true); button(0, false); };
    auto key = [&](ImGuiKey k, bool ctrl = false, bool shift = false) {
        if (ctrl) { io.AddKeyEvent(ImGuiMod_Ctrl, true); frame(1); }
        if (shift) { io.AddKeyEvent(ImGuiMod_Shift, true); frame(1); }
        io.AddKeyEvent(k, true); frame(2);
        io.AddKeyEvent(k, false); frame(2);
        if (shift) { io.AddKeyEvent(ImGuiMod_Shift, false); frame(1); }
        if (ctrl) { io.AddKeyEvent(ImGuiMod_Ctrl, false); frame(1); }
    };
    auto type = [&](const char* text) {
        for (const char* p = text; *p; ++p) { io.AddInputCharacter((unsigned)*p); frame(2); }
    };
    View& v = app.view();
    Document& d = v.document();

    std::puts("start");
    frame(3);
    shot("01_start.png");
    check(v.width() > 1000 && v.height() > 600, "view fills the window below menu and toolbar");
    check(!d.faces().size(), "document starts empty");
    check(v.toolId() == "select", "program starts in Select mode");

    // Look straight down so clicks land where we expect.
    key(ImGuiKey_1, true);
    const float cx = app.viewX() + v.width() / 2.f, cy = app.viewY() + app.view().height() / 2.f + 8.f;  // window coordinates (the view starts right of the tool panel)

    std::puts("draw a rectangle with the mouse");
    key(ImGuiKey_R);
    check(v.toolId() == "rectangle", "R selects Rectangle");
    click(cx - 150, cy - 100);
    mouse(cx + 150, cy + 80);
    shot("02_rect_preview.png");
    click(cx + 150, cy + 80);
    check(d.faces().size() == 1, "one face after two clicks");

    std::puts("push/pull the face");
    key(ImGuiKey_P);
    check(v.toolId() == "pushpull", "P selects Push/Pull");
    key(ImGuiKey_7, true);  // iso view
    frame(2);
    // find the face on screen: its center projects near the view center in iso; click there
    click(cx, cy);
    type("1");
    check(v.valueActive(), "value box is active while pulling");
    check(v.valueText() == "1", "digit typed goes into the value box");
    shot("03_pull_value.png");
    io.AddKeyEvent(ImGuiKey_Enter, true); frame(2); io.AddKeyEvent(ImGuiKey_Enter, false); frame(2);
    std::printf("  faces now: %zu\n", d.faces().size());
    check(d.faces().size() >= 6, "typed distance makes a box (6 faces)");
    shot("04_box.png");

    std::puts("a line is not confined to the surface it starts on");
    key(ImGuiKey_L);
    const size_t edgesBefore = d.edges().size();
    click(cx - 250, cy + 150);  // ground
    click(cx, cy - 20);         // on the top of the box
    key(ImGuiKey_Escape);
    check(d.edges().size() == edgesBefore + 1, "line drawn");
    {
        const Edge& e = d.edges().back();
        check(std::fabs(e.a.z() - e.b.z()) > 0.3f, "line leaves the ground plane (ends on the box top)");
    }
    shot("04b_free_line.png");
    key(ImGuiKey_Z, true);  // remove the test line again

    std::puts("Shift freezes the line direction");
    key(ImGuiKey_1, true);  // top view: screen directions map straight onto the ground
    key(ImGuiKey_L);
    const size_t edgesBefore2 = d.edges().size();
    click(cx - 400, cy + 200);
    mouse(cx - 250, cy + 200);  // direction: horizontal on screen
    key(ImGuiKey_LeftShift);    // freeze
    mouse(cx - 150, cy + 290);  // cursor wanders off diagonally
    shot("04c_frozen_line.png");
    click(cx - 150, cy + 290);
    key(ImGuiKey_Escape);
    check(d.edges().size() == edgesBefore2 + 1, "frozen line drawn");
    {
        const Edge& e = d.edges().back();
        const float dx = std::fabs(e.b.x() - e.a.x()), dy = std::fabs(e.b.y() - e.a.y());
        check(std::min(dx, dy) < 0.05f * std::max(dx, dy) && std::max(dx, dy) > 0.5f, "frozen line keeps its direction");
    }
    key(ImGuiKey_Z, true);
    key(ImGuiKey_L);
    click(cx - 400, cy + 200);
    mouse(cx - 250, cy + 200);
    key(ImGuiKey_LeftShift);
    key(ImGuiKey_LeftShift);    // release
    mouse(cx - 150, cy + 290);
    click(cx - 150, cy + 290);
    key(ImGuiKey_Escape);
    {
        const Edge& e = d.edges().back();
        const float dx = std::fabs(e.b.x() - e.a.x()), dy = std::fabs(e.b.y() - e.a.y());
        check(std::min(dx, dy) > 0.2f * std::max(dx, dy), "a second Shift tap releases the direction");
    }
    key(ImGuiKey_Z, true);

    std::puts("a locked line takes its length from another object");
    // top view: a reference line straight above the start, 300 px long; draw a horizontal line frozen and hover its end point
    const size_t e0 = d.edges().size();
    key(ImGuiKey_L);
    click(cx + 250, cy + 300);
    click(cx + 250, cy + 150);  // reference: vertical on screen, 150 px
    key(ImGuiKey_Escape);
    key(ImGuiKey_L);
    click(cx + 150, cy + 300);  // start of the line to be matched
    mouse(cx + 100, cy + 300);
    key(ImGuiKey_LeftShift);    // freeze (horizontal)
    mouse(cx + 250, cy + 150);  // hover the reference end point: length should reach x = cx + 250
    shot("04d_match_length.png");
    click(cx + 250, cy + 150);
    key(ImGuiKey_Escape);
    check(d.edges().size() == e0 + 2, "reference and matched line drawn");
    {
        const Edge& m = d.edges().back();
        const Edge& r = d.edges()[e0];
        const float x = std::fabs(m.b.x() - m.a.x()) > std::fabs(m.b.y() - m.a.y()) ? m.b.x() : m.b.y();
        const float rx = std::fabs(r.b.x() - r.a.x()) > std::fabs(r.b.y() - r.a.y()) ? r.b.x() : r.b.y();
        (void)x; (void)rx;
        // the matched line ends exactly level with the reference end point (its coordinate along the frozen direction)
        const Vec3 dir = (m.b - m.a).normalized();
        const float along = Vec3::dotProduct(r.b - m.a, dir), len = (m.b - m.a).length();
        check(std::fabs(along - len) < 0.02f, "line length matches the reference point");
    }
    key(ImGuiKey_Z, true);
    key(ImGuiKey_Z, true);

    std::puts("copy several times with 5x");
    {
        d.clearSelection();
        d.selectAll();
        const size_t f0 = d.faces().size();
        key(ImGuiKey_M);
        click(cx, cy);
        key(ImGuiKey_LeftShift);  // copy mode
        mouse(cx + 40, cy);
        click(cx + 40, cy);
        check(d.faces().size() == 2 * f0, "one copy made");
        check(!d.hasSelection(), "nothing stays selected after a copy");
        check(v.valueActive(), "value box asks for a number of copies");
        type("3x");
        key(ImGuiKey_Enter);
        check(d.faces().size() == 4 * f0, "3x gives 3 copies in total (original + 3)");
        check(!d.hasSelection(), "nothing stays selected after copying");
        key(ImGuiKey_Z, true);
        check(d.faces().size() == 2 * f0, "undo removes the repeated copies in one step");
        key(ImGuiKey_Z, true);
        check(d.faces().size() == f0, "undo removes the first copy");
        d.clearSelection();
        key(ImGuiKey_S);
    }
    key(ImGuiKey_7, true);  // back to the iso view

    std::puts("undo / redo / hide / unhide");
    const size_t boxFaces = d.faces().size();
    key(ImGuiKey_Z, true);
    check(d.faces().size() < boxFaces, "Ctrl+Z undoes the pull");
    key(ImGuiKey_Y, true);
    check(d.faces().size() == boxFaces, "Ctrl+Y redoes it");
    key(ImGuiKey_Space);
    check(v.toolId() == "select", "Space selects the Select tool");
    key(ImGuiKey_A, true);
    check(d.hasSelection(), "Ctrl+A selects everything");
    v.hideSelection();  // Edit > Hide (H is the Pan tool, as in SketchUp)
    check(d.hiddenCount() > 0 && !d.hasSelection(), "Hide hides the selection");
    shot("05_hidden.png");
    key(ImGuiKey_H, false, true);
    check(d.hiddenCount() == 0, "Shift+H unhides");
    key(ImGuiKey_H);
    check(v.toolId() == "pan", "H chooses the Pan tool");
    key(ImGuiKey_E);
    check(v.toolId() == "eraser", "E chooses the Eraser");
    key(ImGuiKey_Space);

    std::puts("orbit, pan, zoom");
    mouse(cx, cy);
    io.AddMouseButtonEvent(1, true); frame(2);
    mouse(cx + 80, cy - 40);
    io.AddMouseButtonEvent(1, false); frame(2);
    io.AddMouseWheelEvent(0, 3.f); frame(3);
    shot("06_orbit.png");

    std::puts("selection box");
    key(ImGuiKey_Space);
    v.zoomExtents(); frame(2);
    mouse(app.viewX() + 30, app.viewY() + 70);
    button(0, true);
    mouse(cx + 300, cy + 200);
    shot("07_selbox.png");
    button(0, false);
    check(d.hasSelection(), "dragging a window box selects");

    std::puts("dialogs");
    {
        const Color before = app.view().paintColor();
        app.showColorDialog();
        frame(3);
        check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "Select Color dialog opens");
        shot("08_color.png");
        key(ImGuiKey_Escape);
        frame(3);
        check(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "Select Color closes with Esc");
        check(app.view().paintColor() == before, "Cancel keeps the paint color");
    }
    app.settings().lastDir = out;
    key(ImGuiKey_Comma, true);
    shot("09_settings.png");
    key(ImGuiKey_Escape);
    frame(3);
    app.showManual(true);
    frame(3);
    shot("10_manual.png");
    app.showManual(false);
    frame(2);

    std::puts("menus");
    mouse(24, 8);  // "File"
    button(0, true); button(0, false);
    shot("11_file_menu.png");
    key(ImGuiKey_Escape);
    frame(3);

    std::puts("guides can be selected and deleted");
    key(ImGuiKey_Space);
    d.addGuide(Vec3(-5, 3, 0), Vec3(5, 3, 0), true);
    frame(2);
    bool picked = false;
    for (float y = 70; y < 760 && !picked; y += 5) {
        click(200, y);
        picked = d.selectedGuideCount() == 1;
    }
    check(picked, "clicking a guide line with Select selects it");
    shot("11b_guide_selected.png");
    key(ImGuiKey_Delete);
    check(d.guides().empty(), "Delete removes the selected guide");
    check(d.faces().size() == boxFaces, "the box is untouched");

    std::puts("files");
    const std::string msk = out + "/test.evc";
    check(app.saveTo(msk), "save .evc");
    app.view().replaceDocument(Document());
    check(d.faces().empty(), "document cleared");
    key(ImGuiKey_O, true);
    shot("08_open_dialog.png");
    type("test.evc");
    key(ImGuiKey_Enter);
    check(d.faces().size() == boxFaces, "Open dialog: typing a name and Enter loads the box back");
    check(app.title().find("test.evc") != std::string::npos, "window title shows the file name");
    key(ImGuiKey_S, true, true);  // Save As dialog, then replace question
    shot("08b_save_dialog.png");
    key(ImGuiKey_Escape);
    frame(2);
    check(app.exportPng(out + "/export.png"), "export PNG");
    check(app.printToPdf(out + "/print.pdf", false), "print to PDF");
    frame(2);
    std::puts("quit asks about unsaved changes");
    {
        key(ImGuiKey_Escape);
        frame(2);
        check(!app.isModified(), "a freshly saved/opened model is not modified");
        key(ImGuiKey_R);
        click(cx - 60, cy + 40);
        click(cx + 60, cy + 100);
        check(app.isModified(), "drawing makes the model modified");
        check(app.title().find('*') != std::string::npos, "title shows * when modified");
        app.tryQuit();
        frame(3);
        check(!app.wantsQuit(), "unsaved changes: quit waits for an answer");
        check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "Save changes? dialog is open");
        shot("11_save_changes.png");
        key(ImGuiKey_Escape);
        frame(3);
        check(!app.wantsQuit() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "Cancel keeps the program open");
        key(ImGuiKey_Z, true);
        check(!app.isModified(), "undo back to the saved state is not a change");
        key(ImGuiKey_Y, true);
        check(app.isModified(), "redo makes it modified again");
        app.tryQuit();
        frame(3);
        key(ImGuiKey_Enter);  // Save (the model has a file name)
        frame(2);
        check(app.wantsQuit() && !app.isModified(), "Save then quits, and the file is saved");
    }
    app.showCommandLog(true);
    frame(3);
    shot("13_command_log.png");
    check(app.commandLogText().find("tool rectangle") != std::string::npos, "command log records tool choices");
    check(app.commandLogText().find("down ") != std::string::npos, "command log records clicks");
    check(app.saveCommandLog(out + "/session.log"), "command log can be saved");
    app.showCommandLog(false);
    frame(2);
    shot("12_final.png");

    app.releaseGL();  // same order as the real program
    std::printf("%s (%d failures)\n", g_fail ? "FAILED" : "all passed", g_fail);
    ImGui_ImplOpenGL3_Shutdown();
    return g_fail ? 1 : 0;
}
