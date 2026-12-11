# Third-party software in this tree

| Component | Where | License | What you must do when you ship |
|---|---|---|---|
| Dear ImGui (commit in `third_party/imgui/VERSION.txt`) | `third_party/imgui/` | MIT (`third_party/imgui/LICENSE.txt`) | Keep the copyright and license text with the program (an "About" / licenses file is enough). |
| GLFW (commit in `third_party/glfw/VERSION.txt`) | `third_party/glfw/` | zlib/libpng (`third_party/glfw/LICENSE.md`) | Do not misrepresent the origin; a notice in the documentation is appreciated, not required. |
| Qt 6 (Widgets, OpenGLWidgets, PrintSupport) | system libraries, linked dynamically (`evercad` only) | LGPL v3 | Keep linking Qt dynamically (or provide what LGPL requires to relink), ship Qt's license texts and say the program uses Qt. |
| OpenSKP (SketchUp reader), ported to C++ | `src/io/SkpLegacy.cpp`, `src/io/SkpVff.cpp` | MIT (`third_party/licenses/OpenSKP-LICENSE.txt`) | Keep its copyright and license text with the program. |
| OpenGL loader | `src/render/GL.h/.cpp` | Written for this project (no third-party code) | none |
| ZIP / deflate reader, convex splitting | `src/io/Inflate.cpp`, `src/core/ConvexSplit.cpp` | Written for this project (the deflate decoder follows the public RFC 1951 algorithm) | none |
| PNG / PDF writers, math, file formats | `src/io`, `src/core` | Written for this project | none |

GLFW's bundled helper code under `third_party/glfw/deps/` (stb, glad, linmath, etc.) is only used by GLFW's own examples, which this build does not compile.

No GPL code is used. Qt (LGPL) is used by the main program through the system's shared libraries; the GLFW + Dear ImGui build (`evercad_glfw`) and the tests need no Qt. The system pieces the program talks to at run time (OpenGL driver, X11 on Linux, Win32) are part of the operating system. IngeTrazo (GPL-3.0) was only consulted for how it uses OpenSKP; none of its code is in this tree.

Fonts: the program loads a font that is already installed (DejaVu Sans on Linux, Segoe UI on Windows) and does not ship one. Without it, Dear ImGui's built-in font is used.

This file is information, not legal advice; check the license texts yourself before you sell the program.
