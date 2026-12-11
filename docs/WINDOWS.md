# Building EverCad on Windows

**Status: tested on Windows 10** with Visual Studio Build Tools 2022 (MSVC 14.44) and Qt 6.8.3 (msvc2022_64): both `evercad.exe` (Qt) and `evercad_glfw.exe` build without changes, and `test_core`, `test_io`, `test_replay` pass. Steps that worked:

```
pip install aqtinstall
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --outputdir %USERPROFILE%\Qt --archives qtbase
cmake -S . -B build-qtwin -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=%USERPROFILE%/Qt/6.8.3/msvc2022_64
cmake --build build-qtwin --config Release
%USERPROFILE%\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe --release --no-translations build-qtwin\Release\evercad.exe
build-qtwin\Release\evercad.exe
```

Run `aqt` from a folder you can write to (it writes `aqtinstall.log` there). Only `qtbase` is needed (Widgets, OpenGLWidgets, PrintSupport); it is about 275 MB.

## Tools needed

- Windows 10 or 11.
- **Visual Studio 2019 or 2022** (Community is free; install the workload "Desktop development with C++", which includes CMake), *or* MSYS2/MinGW-w64 with `gcc`, `cmake` and `ninja`.
- **Qt 6** (6.2 or newer) for the program `evercad`: the Qt online installer (pick the MSVC 2019/2022 64-bit or MinGW kit) or MSYS2 `mingw-w64-ucrt-x86_64-qt6-base`. Tell CMake where it is with `-DCMAKE_PREFIX_PATH=C:\Qt\6.x.y\msvc2019_64`, and run `windeployqt build\Release\evercad.exe` to copy the Qt DLLs next to the program. (Without Qt: `-DEVERCAD_QT=OFF -DEVERCAD_BUILD_APP=ON` builds the GLFW version `evercad_glfw.exe`.)
- GLFW and Dear ImGui are in `third_party/`. OpenGL comes with the graphics driver (OpenGL 3.3 is needed; any driver from the last ten years has it; install the vendor driver if Windows only offers the basic one).

## Visual Studio, command line

Open "x64 Native Tools Command Prompt for VS", then:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
build\Release\evercad.exe
ctest --test-dir build -C Release
```

(Use `"Visual Studio 16 2019"` for VS 2019.) Or open the folder in Visual Studio (File > Open > Folder) and pick `evercad.exe` as the startup item; it reads `CMakeLists.txt` directly.

## MinGW-w64 (MSYS2 UCRT64 shell)

```
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}
cmake -S . -B build -G Ninja
cmake --build build
./build/evercad.exe
```

## Windows installer

`scripts\make_installer.ps1` makes `dist\EverCad-<version>-setup.exe` (version from `project(EverCad VERSION ...)` in
`CMakeLists.txt`). It needs the Qt build folder above (default `build-qtwin`; pass `-BuildDir` for another),
Visual Studio 2022 or its Build Tools, and [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```powershell
powershell -ExecutionPolicy Bypass -File scripts\make_installer.ps1
```

It builds `evercad.exe` and the part library in Release mode, gathers them in `<build>\installer-stage` with the
Qt DLLs and plugins (`windeployqt`), the Visual C++ runtime DLLs and the license texts (`installer\licenses`), and
compiles `installer\evercad.iss`. The installer:

- installs for the current user without an administrator prompt (its first page offers "all users" too);
- adds a Start menu shortcut, optionally a desktop shortcut, and optionally opens `.evc` files with EverCad
  (`.skp` and `.obj` are only added to "Open with", so SketchUp keeps its files);
- installs over an older version (same `AppId`; keep it unchanged), and uninstalls from Settings > Apps.

The program icon is `resources\evercad.ico`, drawn by `scripts\make_icon.py` (run it again after changing the
drawing); CMake builds it into both programs with the version details (`resources\evercad.rc.in`).

## What is different from Linux

- `evercad.exe` is a Windows-subsystem program (no console window). To see error messages, run the Linux-style debug route: temporarily remove `WIN32_EXECUTABLE` in `CMakeLists.txt`.
- Settings are stored in `%APPDATA%\EverCad\settings.ini`.
- File > Print writes a PDF to the temporary folder and opens it with the program Windows has registered for PDFs (Edge, Acrobat...). Print it from there.
- Drag a `.evc` or `.obj` file onto the window to open it; `evercad.exe model.evc` works too. Non-ASCII file names are handled as UTF-8 and converted for the Windows API with `std::filesystem::u8path`.
- The headless interface test (`gui_harness`) is Linux only (it needs Xvfb and Mesa); it is skipped by CMake on Windows. `test_core` and `test_io` run everywhere.
- The interface uses Segoe UI if it exists, for correct accents and CJK in file names.

## Where to look first if it does not build or run

1. `src/main.cpp`: `CommandLineToArgvW`/`LocalFree` use (needs `shell32`, linked by GLFW's CMake on Windows; add `target_link_libraries(evercad PRIVATE shell32)` if the linker complains).
2. `src/app/Platform.cpp`: `GetEnvironmentVariableW`, `ShellExecuteW` (also needs `shell32`).
3. `CMakeLists.txt`: the `/ENTRY:mainCRTStartup` link option (MSVC) / `-mwindows` (MinGW) that lets a plain `main()` run as a GUI program.
4. Black window or no 3D view: update the graphics driver; check `glGetString(GL_VERSION)` is at least 3.3 (a remote desktop session or a virtual machine without GPU acceleration often only offers OpenGL 1.1).
5. MSVC warnings about `std::filesystem::u8path` being deprecated apply only to C++20; this project builds as C++17.
