// evercad_replay: plays a command log written by the program (Help > Command Log, or last_session.log in the
// settings folder) into the same View code, without a window, and reports what ends up in the model.
//
//   evercad_replay LOG [--dump] [--save out.evc]
//
// Exit code 0 if every line ran, 1 otherwise. "load PATH" lines read the file at PATH (put the .evc next to the log
// and edit the path if it was on another computer).
#include "app/Replay.h"
#include "io/FileFormat.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

static std::string num(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.4f", double(v));
    return b;
}
static std::string pt(const Vec3& p) { return "(" + num(p.x()) + ", " + num(p.y()) + ", " + num(p.z()) + ")"; }

int main(int argc, char** argv) {
    std::string logPath, savePath;
    bool dump = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--dump") dump = true;
        else if (a == "--save" && i + 1 < argc) savePath = argv[++i];
        else logPath = a;
    }
    if (logPath.empty()) {
        std::fprintf(stderr, "usage: evercad_replay LOG [--dump] [--save out.evc]\n");
        return 2;
    }
    std::ifstream in(logPath, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", logPath.c_str());
        return 2;
    }
    std::stringstream ss;
    ss << in.rdbuf();

    FormatRegistry formats;
    registerBuiltinFormats(formats);
    View view;
    const ReplayResult r = replayCommands(view, ss.str(), [&](const std::string& path, std::string& err) {
        const FileFormat* f = formats.forPath(path, true);
        if (!f) {
            err = "unsupported file type";
            return false;
        }
        Document doc;
        if (!f->importFile(path, doc, err)) return false;
        view.replaceDocument(std::move(doc));
        view.zoomExtents();
        return true;
    });

    const Document& d = view.document();
    std::printf("commands run: %d\n", r.executed);
    if (!r.ok) std::printf("STOPPED at line %d: %s\n", r.line, r.error.c_str());
    std::printf("tool: %s\nedges: %zu  faces: %zu  guides: %zu  guide points: %zu  selected edges: %d  selected faces: %d\n",
                view.toolId().c_str(), d.edges().size(), d.faces().size(), d.guides().size(), d.guidePoints().size(),
                d.selectedEdgeCount(), d.selectedFaceCount());
    Vec3 lo, hi;
    if (d.bounds(lo, hi)) std::printf("bounds: %s .. %s\n", pt(lo).c_str(), pt(hi).c_str());
    if (dump) {
        for (size_t i = 0; i < d.edges().size(); ++i)
            std::printf("edge %zu: %s -> %s%s\n", i, pt(d.edges()[i].a).c_str(), pt(d.edges()[i].b).c_str(), d.edges()[i].selected ? " [selected]" : "");
        for (size_t i = 0; i < d.faces().size(); ++i) {
            std::printf("face %zu:", i);
            for (const Vec3& v : d.faces()[i].verts) std::printf(" %s", pt(v).c_str());
            std::printf("%s\n", d.faces()[i].selected ? " [selected]" : "");
        }
    }
    if (!savePath.empty()) {
        const FileFormat* f = formats.forPath(savePath, false);
        std::string err;
        if (!f || !f->exportFile(savePath, d, err)) {
            std::fprintf(stderr, "could not save %s: %s\n", savePath.c_str(), err.c_str());
            return 1;
        }
        std::printf("saved %s\n", savePath.c_str());
    }
    return r.ok ? 0 : 1;
}
