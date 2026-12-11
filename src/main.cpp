// EverCad: window, OpenGL context and the main loop. Everything else is in app/ (App, View) and is
// independent of the windowing library.
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include "app/App.h"
#include "app/Platform.h"
#include "io/TextUtil.h"
#include "render/GL.h"

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

App* g_app = nullptr;

void onGlfwError(int code, const char* description) { std::fprintf(stderr, "GLFW error %d: %s\n", code, description); }

// Files dropped on the window: open the first one.
void onDrop(GLFWwindow*, int count, const char** paths) {
    if (g_app && count > 0) g_app->loadFile(paths[0]);  // GLFW hands out UTF-8
}

// Command line arguments as UTF-8 (on Windows main() would give the ANSI code page).
std::vector<std::string> utf8Args(int argc, char** argv) {
    std::vector<std::string> out;
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int n = 0;
    wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 0; w && i < n; ++i) out.push_back(std::filesystem::path(w[i]).u8string());
    if (w) LocalFree(w);
#else
    for (int i = 0; i < argc; ++i) out.push_back(argv[i]);
#endif
    return out;
}

// A system font with wide Unicode coverage, so file names with accents or CJK characters display.
// Falls back to ImGui's built-in font if none is found.
void loadFont(ImGuiIO& io, float size) {
    const char* candidates[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    };
    for (const char* path : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && io.Fonts->AddFontFromFileTTF(path, size)) return;
    }
    io.Fonts->AddFontDefault();
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args = utf8Args(argc, argv);

    glfwSetErrorCallback(onGlfwError);
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 4);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);  // Windows/Linux: grow the window with the display scale

    // 1280 x 800, but never more than 90% of the monitor's free area (the size is scaled by the display scale).
    int winW = 1280, winH = 800;
    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        int ax = 0, ay = 0, aw = 0, ah = 0;
        float sx = 1.f, sy = 1.f;
        glfwGetMonitorWorkarea(mon, &ax, &ay, &aw, &ah);
        glfwGetMonitorContentScale(mon, &sx, &sy);
        if (aw > 0 && ah > 0 && sx > 0.f && sy > 0.f) {
            winW = std::min(winW, int(aw * 0.9f / sx));
            winH = std::min(winH, int(ah * 0.9f / sy));
        }
    }
    GLFWwindow* window = glfwCreateWindow(winW, winH, "EverCad", nullptr, nullptr);
    if (!window) {
        std::fprintf(stderr, "EverCad needs OpenGL 3.3. Could not create a window with it; update the graphics driver.\n");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    const char* missing = nullptr;
    if (!gl::load([](const char* name) { return reinterpret_cast<void*>(glfwGetProcAddress(name)); }, &missing)) {
        std::fprintf(stderr, "OpenGL function missing: %s (OpenGL 3.3 is required)\n", missing ? missing : "?");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // window layout is fixed; no imgui.ini next to the program

    App::setupStyle();
    float xs = 1.f, ys = 1.f;
    glfwGetWindowContentScale(window, &xs, &ys);

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    App app;
    g_app = &app;
    const float uiScale = std::max(1.f, std::max(xs, ys)) * app.settings().uiScale;
    ImGui::GetStyle().ScaleAllSizes(uiScale);
    ImGui::GetStyle().FontScaleDpi = uiScale;
    loadFont(io, 15.f);

    if (!app.initGL()) {
        std::fprintf(stderr, "Could not start the renderer: %s\n", app.glError().c_str());
        return 1;
    }
    glfwSetDropCallback(window, onDrop);
    if (args.size() > 1) app.loadFile(args[1]);

    std::string shownTitle;
    while (!app.wantsQuit()) {
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) {  // the window's close button: ask about unsaved changes first
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            app.tryQuit();
            if (app.wantsQuit()) break;
        }
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(0.1);
            continue;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        int ww = 1, wh = 1, fw = 1, fh = 1;
        glfwGetWindowSize(window, &ww, &wh);
        glfwGetFramebufferSize(window, &fw, &fh);
        app.ui(ww > 0 ? float(fw) / float(ww) : 1.f, wh > 0 ? float(fh) / float(wh) : 1.f);
        ImGui::Render();

        if (app.title() != shownTitle) {
            shownTitle = app.title();
            glfwSetWindowTitle(window, shownTitle.c_str());
        }

        glViewport(0, 0, fw, fh);
        glClearColor(0.93f, 0.95f, 0.98f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        app.renderScene(fw, fh);
        glViewport(0, 0, fw, fh);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    app.settings().save();
    app.saveSessionLog();
    g_app = nullptr;
    app.releaseGL();  // the window's context is still current here; `app` itself is destroyed after glfwTerminate()
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
