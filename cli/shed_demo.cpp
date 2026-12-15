// Writes the command log of the shed demo: the 12 x 6'5.5" framed shed of sketchup_files/model.evc built the way
// one would in EverCad: a skid drawn with Rectangle and Push/Pull and grouped, copied with Move + Shift and "4x";
// joists, floor, studs and top plates the same way; walls grouped and copied; a door opening made by editing inside
// the side wall's group and a door from the library; rafters stood up with Rotate, grouped into a truss and copied
// down the length. Every step is rehearsed and checked. Play it with `evercad --play OUT.log`.
#include "app/Replay.h"
#include "io/EvcFormat.h"

#include "DemoScript.h"

using namespace demo;

namespace {

std::string g_lib = "D:/project/everCad/build-mingw/library";
constexpr float kIn = 1.f / 12.f;
const int Red = Key::Right, Green = Key::Left, Blue = Key::Up;

// Rectangle from `start` (a point the click lands on exactly) toward `toward`, sized by typing.
void rect(Script& s, const Vec3& start, const Vec3& toward, const std::string& typed) {
    s.tool("rectangle");
    s.key(Key::Z);  // stay on the horizontal plane (moving over other faces would turn it)
    s.click(ft(start.x(), start.y(), start.z()), 10);
    s.moveTo(ft(toward.x(), toward.y(), toward.z()), 10);
    s.type(typed);
}

// Push/Pull the face under p by the typed length, toward p + dir.
void push(Script& s, const Vec3& p, const Vec3& dir, const std::string& typed) {
    s.tool("pushpull");
    s.click(ft(p.x(), p.y(), p.z()), 8);
    const Vec3 q = p + dir;
    s.moveTo(ft(q.x(), q.y(), q.z()), 5);
    s.type(typed);
}

// Triple-click selects the solid under p; it becomes a named group, left selected.
int groupAt(Script& s, const Vec3& p, const std::string& name) {
    s.tool("select");
    s.cmd("selectnone");
    s.moveTo(ft(p.x(), p.y(), p.z()), 8);
    s.point("ptpl", ft(p.x(), p.y(), p.z()));
    if (std::getenv("DEMO_STATUS")) {
        std::printf("GROUPAT %s: %d faces %d edges, groups:", name.c_str(), s.doc().selectedFaceCount(), s.doc().selectedEdgeCount());
        for (int g : s.doc().selectedGroups()) std::printf(" %d(%s)", g, s.doc().groupName(g).c_str());
        std::printf("\n");
    }
    s.cmd("group");
    const int g = groupOfSelection(s.doc());
    check(s, g >= 0, name + " group");
    if (g >= 0) s.line("groupname " + std::to_string(g) + " " + name);
    return g;
}

// Clicks an object with the Select tool (Shift adds).
void selectAt(Script& s, const Vec3& p, bool add = false) {
    s.tool("select");
    if (!add) s.cmd("selectnone");
    s.moveTo(ft(p.x(), p.y(), p.z()), 8);
    s.point("pdown", ft(p.x(), p.y(), p.z()));
    s.line(std::string("pup ") + num(ft(p.x(), p.y(), p.z()).x()) + " " + num(ft(p.x(), p.y(), p.z()).y()) + " " +
           num(ft(p.x(), p.y(), p.z()).z()) + (add ? " 1" : " 0"));
}

// Move (Shift: copy) the selection from the point `from` along an axis by the typed distance; then "Nx" makes N in
// all.
void moveCopy(Script& s, const Vec3& from, int axisKey, const Vec3& dir, const std::string& typed, int count = 0,
              bool copy = true) {
    s.tool("move");
    if (copy) s.key(Key::Shift);
    s.click(ft(from.x(), from.y(), from.z()), 10);
    const Vec3 q = from + dir;
    s.moveTo(ft(q.x(), q.y(), q.z()), 16);
    s.key(axisKey);
    s.type(typed);
    if (count > 1) {
        s.wait(400);
        s.type(std::to_string(count) + "x");
    }
}

void rotateSel(Script& s, int axisKey, const Vec3& pivot, const std::string& degrees) {
    s.tool("rotate");
    s.key(axisKey);
    s.click(ft(pivot.x(), pivot.y(), pivot.z()), 10);
    s.wait(300);
    s.type(degrees);
}

// Pans and zooms until the box lo..hi (feet) fills most of the view (frame() in DemoScript.h does a ground area).
void frameBox(Script& s, const Vec3& lo, const Vec3& hi) {
    const int W = s.v.width(), Hh = s.v.height();
    const std::string mid = std::to_string(W / 2) + " " + std::to_string(Hh / 2);
    for (int it = 0; it < 80; ++it) {
        float a = 1e9f, b = 1e9f, c = -1e9f, d = -1e9f;
        for (float x : {lo.x(), hi.x()})
            for (float y : {lo.y(), hi.y()})
                for (float z : {lo.z(), hi.z()}) {
                    const IPoint q = projectToView(s.v, ft(x, y, z));
                    a = std::min(a, float(q.x()));
                    b = std::min(b, float(q.y()));
                    c = std::max(c, float(q.x()));
                    d = std::max(d, float(q.y()));
                }
        const float dx = W / 2.f - (a + c) / 2, dy = Hh / 2.f - (b + d) / 2;
        const float fill = std::max((c - a) / W, (d - b) / Hh);
        if (fill > 0.92f) s.line("wheel " + mid + " -120");
        else if (std::fabs(dx) > 40 || std::fabs(dy) > 40)
            s.line("pan " + mid + " " + std::to_string(int(std::clamp(dx, -150.f, 150.f))) + " " +
                   std::to_string(int(std::clamp(dy, -150.f, 150.f))));
        else if (fill < 0.55f) s.line("wheel " + mid + " 120");
        else return;
    }
    std::printf("frameBox: did not settle\n");
}

int countNamed(const Document& d, const std::string& name) {
    int n = 0;
    for (int g : d.existingGroups()) n += d.groupName(g) == name;
    return n;
}

// Bounds of all groups of that name together (feet), true if any.
bool namedBounds(const Document& d, const std::string& name, Vec3& lo, Vec3& hi) {
    lo = Vec3(1e9f, 1e9f, 1e9f);
    hi = Vec3(-1e9f, -1e9f, -1e9f);
    bool any = false;
    for (int g : d.existingGroups()) {
        Vec3 a, b;
        if (d.groupName(g) != name || !d.groupBounds(g, a, b)) continue;
        any = true;
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], a[k] / kFt), hi[k] = std::max(hi[k], b[k] / kFt);
    }
    return any;
}

void expectNamed(Script& s, const std::string& name, int count, const Vec3& lo, const Vec3& hi) {
    Vec3 a, b;
    const int n = countNamed(s.doc(), name);
    bool ok = namedBounds(s.doc(), name, a, b) && n == count;
    for (int k = 0; ok && k < 3; ++k) ok = std::fabs(a[k] - lo[k]) < 0.01f && std::fabs(b[k] - hi[k]) < 0.01f;
    char got[220];
    std::snprintf(got, sizeof got, ": %d of them, %.3f %.3f %.3f .. %.3f %.3f %.3f ft", n, a.x(), a.y(), a.z(), b.x(),
                  b.y(), b.z());
    if (!ok || std::getenv("DEMO_STATUS")) std::printf("%s %s%s\n", ok ? "ok" : "WRONG", name.c_str(), got);
    if (!ok)
        for (int g : s.doc().existingGroups()) {
            Vec3 p, q;
            if (s.doc().groupName(g) != name || !s.doc().groupBounds(g, p, q)) continue;
            std::printf("   g%d (in %d): %.3f %.3f %.3f .. %.3f %.3f %.3f\n", g, s.doc().groupParent(g), p.x() / kFt,
                        p.y() / kFt, p.z() / kFt, q.x() / kFt, q.y() / kFt, q.z() / kFt);
        }
    check(s, ok, name + got);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: evercad_shed_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT [LIBRARY_DIR]]\n");
        return 2;
    }
    Script s(argc > 3 ? std::atoi(argv[2]) : 1503, argc > 3 ? std::atoi(argv[3]) : 1001);
    if (argc > 4) g_lib = argv[4];
    const std::string mid = std::to_string(s.v.width() / 2) + " " + std::to_string(s.v.height() / 2);

    // The shed (feet; x = along the 12 ft length, y = depth, z = up), as in model.evc: 4x6 skids every 2 ft, 2x4
    // joists at 16", a 3/4" floor, 8 ft 2x4 walls with a top plate, 30 degree rafters every 2 ft.
    const float D = 6 + 5.5f * kIn;      // depth 6'5.5"
    const float sk = 5.5f * kIn;         // skid 5.5" square
    const float jz = sk, jt = jz + 3.5f * kIn;  // joists: bottom, top
    const float fz = jt + 0.75f * kIn;   // floor top
    const float th = 1.5f * kIn, wd = 3.5f * kIn;  // a 2x4
    const float top = fz + 8 + th;       // top of the top plate

    s.wait(3000);  // time for a screen recorder to start
    s.line("unit ftin");
    s.cmd("selectall");
    s.cmd("delete");
    s.setPace(125, 7);
    s.line("view 6");
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 2));
    s.caption("EverCad: framing a 12 ft x 6'5\" shed");
    s.wait(2500);

    // ---- skids
    s.caption("Rectangle 12' x 5.5\", Push/Pull 5.5\": a skid");
    rect(s, Vec3(0, 0, 0), Vec3(14, 2, 0), "12',5.5\"");
    push(s, Vec3(6, sk / 2, 0), Vec3(0, 0, 1.5f), "5.5\"");
    s.caption("Triple-click selects it, Make Group keeps it apart");
    groupAt(s, Vec3(6, 0, sk / 2), "skid");
    s.caption("Move + Shift: a copy 2 ft along green, then 3x: three copies");
    moveCopy(s, Vec3(0, 0, sk), Green, Vec3(0, 3, 0), "2'", 3);
    expectNamed(s, "skid", 4, Vec3(0, 0, 0), Vec3(12, 6 + sk, sk));

    // ---- joists and floor
    s.caption("A 2x4 joist across the skids: Rectangle, Push/Pull 3.5\", group");
    rect(s, Vec3(0, 0, jz), Vec3(1, 8, jz), "1.5\",6'5.5\"");
    push(s, Vec3(th / 2, 1.2f, jz), Vec3(0, 0, 1.f), "3.5\"");
    groupAt(s, Vec3(th / 2, 0, (jz + jt) / 2), "joist");
    s.caption("Copies every 16\": 1'4\" along red, 8x, and one at the end");
    moveCopy(s, Vec3(0, 0, 0), Red, Vec3(3, 0, 0), "1'4\"", 8);
    selectAt(s, Vec3(th / 2, 0, (jz + jt) / 2));
    moveCopy(s, Vec3(0, 0, 0), Red, Vec3(4, 0, 0), "11'10.5\"");
    expectNamed(s, "joist", 10, Vec3(0, 0, jz), Vec3(12, D, jt));
    s.caption("The floor: 12' x 6'5.5\", 3/4\" thick");
    rect(s, Vec3(0, 0, jt), Vec3(14, 8, jt), "12',6'5.5\"");
    push(s, Vec3(6.6f, 3.3f, jt), Vec3(0, 0, 1.f), "0.75\"");
    groupAt(s, Vec3(6, 0, (jt + fz) / 2), "floor");
    s.line("color 205 170 120");
    s.tool("paint");
    s.cmd("selectnone");
    s.tool("select");

    // ---- front wall, copied to the back
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 10));
    s.caption("A stud 1.5\" x 3.5\", 8 ft high, copied every 16\"");
    rect(s, Vec3(0, 0, fz), Vec3(1, 1, fz), "1.5\",3.5\"");
    push(s, Vec3(th / 2, wd / 2, fz), Vec3(0, 0, 2.f), "8'");
    groupAt(s, Vec3(th / 2, 0, fz + 4), "stud");
    moveCopy(s, Vec3(0, 0, fz), Red, Vec3(3, 0, 0), "1'4\"", 8);
    selectAt(s, Vec3(th / 2, 0, fz + 4));
    moveCopy(s, Vec3(0, 0, fz), Red, Vec3(4, 0, 0), "11'10.5\"");
    s.caption("The top plate along the stud tops");
    rect(s, Vec3(0, 0, fz + 8), Vec3(14, 1, fz + 8), "12',3.5\"");
    push(s, Vec3(0.7f, wd / 2, fz + 8), Vec3(0, 0, 1.f), "1.5\"");
    groupAt(s, Vec3(6, 0, fz + 8 + th / 2), "top plate");
    s.caption("Box-select the studs and the plate: Make Group, the front wall");
    s.line("view 0");
    s.line("ortho 1");
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));
    s.tool("select");
    s.cmd("selectnone");
    s.moveTo(ft(-0.4f, wd + 0.06f), 1);
    s.point("pdown", ft(-0.4f, wd + 0.06f));
    s.moveTo(ft(12.4f, -0.4f), 16);
    s.point("pup", ft(12.4f, -0.4f));
    s.cmd("group");
    const int front = groupOfSelection(s.doc());
    check(s, front >= 0, "front wall group");
    if (front >= 0) s.line("groupname " + std::to_string(front) + " front wall");
    s.line("ortho 0");
    s.line("view 6");
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));

    // ---- side walls, from behind (the front wall would hide the floor next to it)
    s.caption("Orbit around: the side wall goes in from behind");
    s.setPace(45, 9);
    for (int i = 0; i < 20; ++i) s.line("orbit " + mid + " 16 0");
    s.setPace(125, 7);
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));
    s.caption("Side wall studs, turned the other way: 3.5\" x 1.5\", 8 ft, every 16\"");
    rect(s, Vec3(0, wd, fz), Vec3(1, 1.5f, fz), "3.5\",1.5\"");
    push(s, Vec3(wd / 2, wd + th / 2, fz), Vec3(0, 0, 2.f), "8'");
    groupAt(s, Vec3(0, wd + th / 2, fz + 4), "side stud");
    moveCopy(s, Vec3(0, wd, fz), Green, Vec3(0, 3, 0), "1'4\"", 4);
    selectAt(s, Vec3(0, wd + 64 * kIn + th / 2, fz + 4));  // the last copy: one more 5" on
    moveCopy(s, Vec3(0, wd + 64 * kIn, fz), Green, Vec3(0, 1.5f, 0), "5\"");
    expectNamed(s, "side stud", 6, Vec3(0, wd, fz), Vec3(wd, D - wd, fz + 8));
    s.caption("Its top plate, 5'10.5\" long");
    rect(s, Vec3(0, wd, fz + 8), Vec3(1, 7, fz + 8), "3.5\",5'10.5\"");
    push(s, Vec3(wd / 2, 1.0f, fz + 8), Vec3(0, 0, 1.f), "1.5\"");
    groupAt(s, Vec3(0, 3, fz + 8 + th / 2), "side plate");
    s.caption("Box-select, Make Group: the side wall");
    s.line("view 0");
    s.line("ortho 1");
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 0));
    s.tool("select");
    s.cmd("selectnone");
    s.moveTo(ft(-0.3f, D - wd + 0.03f), 1);
    s.point("pdown", ft(-0.3f, D - wd + 0.03f));
    s.moveTo(ft(wd + 0.03f, wd - 0.03f), 16);
    s.point("pup", ft(wd + 0.03f, wd - 0.03f));
    s.cmd("group");
    const int side = groupOfSelection(s.doc());
    check(s, side >= 0, "side wall group");
    if (side >= 0) s.line("groupname " + std::to_string(side) + " side wall");
    s.line("ortho 0");
    s.line("view 6");
    s.setPace(45, 9);
    for (int i = 0; i < 20; ++i) s.line("orbit " + mid + " 16 0");
    s.setPace(125, 7);
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));
    s.caption("Copy it 11'8.5\" along red: the right side wall");
    moveCopy(s, Vec3(0, wd, fz), Red, Vec3(4, 0, 0), "11'8.5\"");
    expectNamed(s, "side wall", 2, Vec3(0, wd, fz), Vec3(12, D - wd, top));

    // ---- the back wall: a copy of the front wall
    s.setPace(45, 9);
    for (int i = 0; i < 20; ++i) s.line("orbit " + mid + " -16 0");
    for (int i = 0; i < 20; ++i) s.line("orbit " + mid + " -16 0");
    s.setPace(125, 7);
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));
    s.caption("Move + Shift: the front wall copied 6'2\" along green, the back wall");
    selectAt(s, Vec3(6, 0, fz + 8 + th / 2));
    moveCopy(s, Vec3(0, 0, fz), Green, Vec3(0, 3, 0), "6'2\"");
    expectNamed(s, "front wall", 2, Vec3(0, 0, fz), Vec3(12, D, top));
    s.tool("select");
    s.cmd("selectnone");

    // ---- door: edit inside the left wall's group, then a door from the library
    s.caption("Edit inside a group: double-click the left wall, delete two studs for a door");
    s.line("view 4");
    frameBox(s, Vec3(0, -0.5f, 0), Vec3(0, 7, 10));
    const float s1 = wd + 16 * kIn, s2 = wd + 32 * kIn;  // the 2nd and 3rd side studs
    s.tool("select");
    s.moveTo(ft(0, s1 + th / 2, fz + 5), 8);
    s.point("pdbl", ft(0, s1 + th / 2, fz + 5));
    s.wait(500);
    selectAt(s, Vec3(0, s1 + th / 2, fz + 5));
    selectAt(s, Vec3(0, s2 + th / 2, fz + 5), true);
    s.wait(400);
    s.cmd("delete");
    s.wait(400);
    s.cmd("closegroup");
    expectNamed(s, "side stud", 10, Vec3(0, wd, fz), Vec3(12, D - wd, fz + 8));
    s.caption("Library > Doors - interior: a 28\" door into the opening");
    s.out.push_back("# library Doors - interior|Door shaker 2-panel 28 in x 80 in");
    s.wait(1800);
    s.out.push_back("# library hide");
    const std::vector<int> before = s.doc().existingGroups();
    s.line("place " + g_lib + "/Doors - interior/Door shaker 2-panel 28 in x 80 in.evc");
    s.key(Key::Left);
    s.click(ft(0, wd + th, fz), 14);
    {
        int g = -1;
        for (int id : s.doc().existingGroups())
            if (std::find(before.begin(), before.end(), id) == before.end() && s.doc().groupParent(id) < 0) g = id;
        Vec3 a, b;
        const bool ok = g >= 0 && s.doc().groupBounds(g, a, b) && std::fabs(a.z() / kFt - fz) < 0.01f &&
                        std::fabs(a.y() / kFt - (wd + th)) < 0.01f;
        if (g >= 0 && (std::getenv("DEMO_STATUS") || !ok))
            std::printf("door: %.3f %.3f %.3f .. %.3f %.3f %.3f\n", a.x() / kFt, a.y() / kFt, a.z() / kFt, b.x() / kFt,
                        b.y() / kFt, b.z() / kFt);
        check(s, ok, "door placed");
    }
    s.wait(800);

    // ---- roof
    s.line("view 6");
    frameBox(s, Vec3(-1, -1, 0), Vec3(13, 7.5f, 12));
    // Just inside the left wall, on the front and back plates; L = the rafter, H = its depth.
    const float L = 3 + 4.75f * kIn, H = wd, c30 = 0.8660254f, s30 = 0.5f, rx = wd;
    s.caption("A rafter: Rectangle 1.5\" x 3'4.75\" from the plate's inside corner, Push/Pull 3.5\"");
    rect(s, Vec3(rx, wd, top), Vec3(rx + 1, 5, top), "1.5\",3'4.75\"");
    push(s, Vec3(rx + th / 2, 1.8f, top), Vec3(0, 0, 1.f), "3.5\"");
    groupAt(s, Vec3(rx + th / 2, wd, top + H / 2), "rafter");
    s.caption("Rotate: 30 degrees about red (X), at the plate's edge");
    rotateSel(s, Key::X, Vec3(rx + th, wd, top), "30");
    s.caption("The other rafter from the back plate, turned -30 degrees");
    rect(s, Vec3(rx, D - wd, top), Vec3(rx + 1, D - 5, top), "1.5\",3'4.75\"");
    push(s, Vec3(rx + th / 2, D - 1.8f, top), Vec3(0, 0, 1.f), "3.5\"");
    groupAt(s, Vec3(rx + th, D - wd - 1.2f, top + H / 2), "rafter");
    rotateSel(s, Key::X, Vec3(rx + th, D - wd, top), "-30");
    const Vec3 rlo(rx, wd - H * s30, top), rhi(rx + th, D - wd + H * s30, top + L * s30 + H * c30);
    expectNamed(s, "rafter", 2, rlo, rhi);
    s.caption("Both rafters: Make Group, a truss; copies every 1'10.5\" along red, 6x");
    {
        const float t = 1.5f;  // along the rafter, at half its depth, on its right face
        const float ry = wd + t * c30 - H / 2 * s30, rz = top + t * s30 + H / 2 * c30;
        selectAt(s, Vec3(rx + th, ry, rz));
        selectAt(s, Vec3(rx + th, D - ry, rz), true);
    }
    s.cmd("group");
    {
        const int g = groupOfSelection(s.doc());
        check(s, g >= 0, "truss group");
        if (g >= 0) s.line("groupname " + std::to_string(g) + " truss");
    }
    moveCopy(s, Vec3(0, 0, 0), Red, Vec3(3, 0, 0), "1'10.5\"", 6);
    expectNamed(s, "truss", 7, rlo, Vec3(rx + th + 6 * (1 + 10.5f * kIn), rhi.y(), rhi.z()));
    s.tool("select");
    s.cmd("selectnone");

    // ---- look around
    s.caption("Done: skids, joists, floor, four walls, a door and seven trusses, every part a group");
    s.cmd("zoomextents");
    s.setPace(45, 9);
    for (int i = 0; i < 70; ++i) s.line("orbit " + mid + " -5 0");
    s.wait(600);
    for (int i = 0; i < 70; ++i) s.line("orbit " + mid + " 5 0");
    s.setPace(125, 7);
    s.wait(2500);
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
    (void)Blue;
    return s.failures ? 1 : 0;
}
