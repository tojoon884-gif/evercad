// Writes the command log of the kitchen demo: a 14 x 12 ft room drawn with Rectangle and Push/Pull, then a kitchen
// put together from the built-in library: refrigerator, range and hood, dishwasher, base and wall cabinets along the
// back wall, countertops on them, and an island of two base cabinets back to back. Every placement is rehearsed and
// its position checked. Play the log with `evercad --play OUT.log` (Help > Play Command Log).
#include "app/Replay.h"
#include "io/EvcFormat.h"

#include "DemoScript.h"

using namespace demo;

namespace {

std::string g_lib = "D:/project/everCad/build-mingw/library";

// Paint: the color, then a click on each face (feet).
void paintFaces(Script& s, int r, int g, int b, const std::vector<Vec3>& at) {
    s.line("color " + std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b));
    s.tool("paint");
    for (const Vec3& p : at) s.click(ft(p.x(), p.y(), p.z()), 8);
}

constexpr float kIn = 1.f / 12.f;

// Shows the part in the Library window, then places it with its back-left-bottom corner on the model point at
// (feet), turned `turns` quarter turns to the left; checks where it went.
void placePart(Script& s, const std::string& category, const std::string& name, const Vec3& at, int turns = 0) {
    s.out.push_back("# library " + category + "|" + name);
    s.wait(1700);
    s.out.push_back("# library hide");
    const std::string path = g_lib + "/" + category + "/" + name + ".evc";
    const std::vector<int> before = s.doc().existingGroups();
    s.line("place " + path);
    for (int i = 0; i < turns; ++i) s.key(Key::Left);
    s.click(ft(at.x(), at.y(), at.z()), 14);
    s.wait(700);

    Document part;
    std::string err;
    Vec3 plo, phi;
    if (!EvcFormat().importFile(path, part, err) || !part.bounds(plo, phi)) {
        check(s, false, "read " + name);
        return;
    }
    // The part's corners turned like PlaceTool does ((x, y) -> (-y, x) per turn), then moved to the click point;
    // its own height is kept.
    Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
    for (float x : {plo.x(), phi.x()})
        for (float y : {plo.y(), phi.y()}) {
            float px = x, py = y;
            for (int i = 0; i < turns; ++i) {
                const float t = px;
                px = -py;
                py = t;
            }
            for (const Vec3& p : {Vec3(px, py, plo.z()), Vec3(px, py, phi.z())}) {
                const Vec3 q = p + ft(at.x(), at.y(), 0);
                for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]);
            }
        }
    int g = -1;
    for (int id : s.doc().existingGroups())
        if (std::find(before.begin(), before.end(), id) == before.end() && s.doc().groupParent(id) < 0) g = id;
    Vec3 a, b;
    bool ok = g >= 0 && s.doc().groupBounds(g, a, b);
    for (int k = 0; ok && k < 3; ++k) ok = std::fabs(a[k] - lo[k]) < 0.005f && std::fabs(b[k] - hi[k]) < 0.005f;
    char got[200];
    std::snprintf(got, sizeof got, " (want %.3f %.3f %.3f .. %.3f %.3f %.3f, got %.3f %.3f %.3f .. %.3f %.3f %.3f ft)",
                  lo.x() / kFt, lo.y() / kFt, lo.z() / kFt, hi.x() / kFt, hi.y() / kFt, hi.z() / kFt, a.x() / kFt,
                  a.y() / kFt, a.z() / kFt, b.x() / kFt, b.y() / kFt, b.z() / kFt);
    check(s, ok, "placed " + name + got);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: evercad_kitchen_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT [LIBRARY_DIR]]\n");
        return 2;
    }
    Script s(argc > 3 ? std::atoi(argv[2]) : 1503, argc > 3 ? std::atoi(argv[3]) : 1001);
    if (argc > 4) g_lib = argv[4];
    g_strictCorners = true;
    const std::string mid = std::to_string(s.v.width() / 2) + " " + std::to_string(s.v.height() / 2);

    s.wait(3000);  // time for a screen recorder to start
    s.line("unit ftin");
    s.cmd("selectall");
    s.cmd("delete");
    s.setPace(200, 11);
    s.line("view 6");
    s.caption("EverCad: a kitchen from the built-in library");
    s.wait(2500);

    // ---- the room
    s.caption("Rectangle: the floor, 14 ft x 12 ft (the size typed)");
    s.line("view 0");
    s.line("ortho 1");
    frame(s, -3, -14, 17, 3);
    s.tool("rectangle");
    footprint(s, box(0, -12, 14, 0, 0), 0);
    s.caption("Rectangle: the back wall and the left wall, 6\" thick");
    const Box back = box(-0.5f, 0, 14, 0.5f, 8), left = box(-0.5f, -12, 0, 0, 8);
    footprint(s, back, 0);
    footprint(s, left, 0);
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.caption("Push/Pull: the walls up 8 ft");
    raise(s, {back, left}, 0);
    s.cmd("zoomextents");
    s.caption("Paint: a wood floor and light walls");
    paintFaces(s, 196, 154, 108, {Vec3(7, -7, 0)});
    paintFaces(s, 236, 232, 222, {Vec3(7, 0, 5), Vec3(0, -6, 5)});
    s.tool("select");
    s.wait(600);
    zoomAt(s, Vec3(6, -3, 3), 2);

    // ---- the back wall, left to right: every column's wall cabinet (or hood) first, then what stands on the floor,
    // each at the back-right corner of the one before; countertops on the cabinet tops.
    const std::string apps = "Kitchen - appliances", base = "Kitchen - base cabinets", wall = "Kitchen - wall cabinets",
                      tops = "Kitchen - countertops";
    float x = 0;  // feet
    s.caption("Library > Kitchen: the refrigerator into the corner, a cabinet over it");
    placePart(s, wall, "Wall cabinet 36 in x 12 in x 24 in deep (over fridge)", Vec3(x, 0, 0));
    placePart(s, apps, "Refrigerator 36 in", Vec3(x, 0, 0));
    x += 36 * kIn;
    s.caption("Base cabinet 18\" and an 18\" wall cabinet, at the refrigerator's back corner");
    placePart(s, wall, "Wall cabinet 18 in x 30 in", Vec3(x, 0, 0));
    placePart(s, base, "Base cabinet 18 in", Vec3(x, 0, 0));
    placePart(s, tops, "Countertop 18 in", Vec3(x, 0, 34.5f * kIn));
    x += 18 * kIn;
    s.caption("Range 30\" and its hood");
    placePart(s, apps, "Range hood 30 in", Vec3(x, 0, 0));
    placePart(s, apps, "Range 30 in", Vec3(x, 0, 0));
    x += 30 * kIn;
    s.caption("Drawer base 24\", wall cabinet and countertop");
    placePart(s, wall, "Wall cabinet 24 in x 30 in", Vec3(x, 0, 0));
    placePart(s, base, "Drawer base 24 in", Vec3(x, 0, 0));
    placePart(s, tops, "Countertop 24 in", Vec3(x, 0, 34.5f * kIn));
    x += 24 * kIn;
    s.caption("Dishwasher 24\", with a wall cabinet and countertop");
    placePart(s, wall, "Wall cabinet 24 in x 30 in", Vec3(x, 0, 0));
    placePart(s, apps, "Dishwasher 24 in", Vec3(x, 0, 0));
    placePart(s, tops, "Countertop 24 in", Vec3(x, 0, 34.5f * kIn));
    x += 24 * kIn;
    s.caption("Sink base 36\" with the sink countertop, and a 36\" wall cabinet");
    placePart(s, wall, "Wall cabinet 36 in x 30 in", Vec3(x, 0, 0));
    placePart(s, tops, "Countertop 36 in with sink", Vec3(x, 0, 0));
    placePart(s, base, "Sink base 36 in", Vec3(x, 0, 0));
    x += 36 * kIn;
    check(s, std::fabs(x - 14) < 1e-3f, "the run fills the 14 ft wall");

    // ---- the island: two 36" base cabinets back to back, the second turned around with the arrow key
    s.caption("Island: a 36\" base cabinet, and one turned around (Left arrow twice) behind it");
    placePart(s, base, "Base cabinet 36 in", Vec3(5, -8, 0));
    placePart(s, base, "Base cabinet 36 in", Vec3(8, -8, 0), 2);
    s.caption("Countertops on the island");
    placePart(s, tops, "Countertop 36 in", Vec3(5, -8, 34.5f * kIn));
    placePart(s, tops, "Countertop 36 in", Vec3(8, -8, 34.5f * kIn), 2);
    s.tool("select");
    s.cmd("selectnone");

    // ---- look around
    s.caption("10 cabinets, 4 appliances and 6 countertops: every one a group, ready to Move or Rotate");
    s.cmd("zoomextents");
    s.setPace(45, 11);
    for (int i = 0; i < 60; ++i) s.line("orbit " + mid + " -3 0");
    s.wait(800);
    for (int i = 0; i < 80; ++i) s.line("orbit " + mid + " 5 0");
    s.wait(800);
    for (int i = 0; i < 40; ++i) s.line("orbit " + mid + " -5 0");
    s.setPace(200, 11);
    s.caption("Done: a kitchen in two minutes");
    s.wait(3500);
    s.caption("");
    s.wait(1000);

    {
        std::map<std::string, int> names;
        for (int g : s.doc().existingGroups()) ++names[s.doc().groupName(g)];
        for (const auto& [n, c] : names) std::printf("group %dx %s\n", c, n.c_str());
    }
    std::ofstream o(argv[1], std::ios::binary);
    o << "size " << s.v.width() << " " << s.v.height() << " 1\n";
    for (const std::string& l : s.out) o << l << "\n";
    std::printf("%zu lines, %d failures, %d pointer positions off screen, about %.0f s\n", s.out.size(), s.failures,
                s.offscreen, s.ms / 1000.0);
    return s.failures ? 1 : 0;
}
