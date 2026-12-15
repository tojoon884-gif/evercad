// evercad_house_demo: writes a command log that draws a two-story house with its duct plan in EverCad, for
// Help > Play Command Log (or evercad --play house.log). The log is rehearsed here in a View without a window, so
// every step is checked before it is played.
//
//   evercad_house_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT]
//
// The house (feet; x = east, y = north, ground floor 40' x 33', 9' walls): ground floor with three bedrooms, two
// bathrooms, a hall with the stairs and a garage holding the furnace; second floor with the kitchen and living room,
// dining room, office, bathroom, laundry and a balcony. Ducts: a 16" x 10" supply trunk in the ground-floor ceiling
// with 8" branches, a 12" return, a 14" x 8" riser and trunk on the second floor with 7" branches.
#include "app/Replay.h"
#include "DemoScript.h"

using namespace demo;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: evercad_house_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT]\n");
        return 2;
    }
    // Rehearsed at the size of the 3D view it will play in (the player reports it in the status bar).
    Script s(argc > 3 ? std::atoi(argv[2]) : 1500, argc > 3 ? std::atoi(argv[3]) : 960);
    const int Up = Key::Up, Red = Key::Right, Green = Key::Left;

    s.wait(4000);  // time for a screen recorder to start
    s.line("unit ftin");
    s.cmd("selectall");
    s.cmd("delete");
    s.setPace(220, 12);
    s.caption("EverCad: a two-story house and its duct plan");
    s.line("view 6");
    s.wait(2500);

    // ================================================================ ground floor
    s.caption("Ground floor: the outside walls, 1 ft thick and 11'6\" high");
    s.line("view 0");
    s.line("ortho 1");
    frame(s, -2, -2, 42, 35);
    s.tool("rectangle");
    // Rooms are 9 ft high; the outside walls go on up to the next floor, leaving a 2'6" space between the ceilings
    // and the floor above for the ducts.
    const float H = 9, HO = 11.5f, Z2 = 12;  // room height, outside wall height, second floor level
    std::vector<Box> ground = {
        box(0, 0, 40, 1, HO),       box(0, 32, 40, 33, HO, 3), box(0, 1, 1, 32, HO),     box(39, 1, 40, 32, HO, 1),
    };
    for (const Box& b : ground) footprint(s, b, 0);
    s.cmd("zoomextents");
    s.wait(600);

    s.caption("Inside walls, with the door openings left out");
    s.setPace(150, 8);
    const std::vector<Box> inside = {
        // west rooms: bedroom, bathroom, bedroom
        box(1, 12, 13, 12.5f, H), box(1, 21, 13, 21.5f, H),
        box(13, 1, 13.5f, 9, H), box(13, 12, 13.5f, 17, H), box(13, 20, 13.5f, 22, H), box(13, 25, 13.5f, 32, H),
        // north bathroom
        box(13.5f, 26, 23, 26.5f, H, 1), box(23, 26.5f, 23.5f, 28, H, 3), box(23, 31, 23.5f, 32, H),
        // garage and north-east bedroom
        box(26, 1, 26.5f, 17, H), box(26, 20, 26.5f, 22, H), box(26, 25, 26.5f, 32, H), box(26.5f, 21.5f, 39, 22, H, 3),
    };
    for (const Box& b : inside) footprint(s, b, 0, 6);
    ground.insert(ground.end(), inside.begin(), inside.end());

    s.caption("Stairs up to the second floor");
    std::vector<Box> stairs;
    for (int i = 0; i < 12; ++i) stairs.push_back(box(20, 3.f + float(i), 24, 4.f + float(i), float(i + 1)));
    for (const Box& b : stairs) footprint(s, b, 0, 4);
    s.wait(400);

    s.caption("Push/Pull: rooms 9 ft high, outside walls 11'6\", each step 1 ft higher");
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.setPace(130, 7);
    std::vector<Box> all = ground;
    all.insert(all.end(), stairs.begin(), stairs.end());
    raise(s, all, 0);
    s.wait(500);

    s.caption("Front door, garage door and windows, cut through the walls");
    s.setPace(140, 8);
    const std::vector<Opening> groundOpenings = {
        {0, 0, 19, 22, 0, 7},     // front door
        {0, 0, 29, 38, 0, 8},     // garage door
        {0, 0, 4, 9, 3, 7},       // south-west bedroom
        {1, 40, 26, 31, 3, 7},    // north-east bedroom, east
        {1, 40, 8, 13, 4, 7},     // garage, east
        {2, 33, 4, 9, 3, 7},      // north-west bedroom
        {2, 33, 16, 19, 5, 7},    // north bathroom
        {2, 33, 30, 35, 3, 7},    // north-east bedroom, north
        {3, 0, 4, 8, 3, 7},       // south-west bedroom, west
        {3, 0, 14, 17, 5, 7},     // west bathroom
        {3, 0, 25, 29, 3, 7},     // north-west bedroom, west
    };
    phase(s, "raised");
    cutAll(s, groundOpenings, 0, 2, 1);
    phase(s, "south cut");
    cutAll(s, groundOpenings, 1, 5, 1);
    phase(s, "east cut");
    cutAll(s, groundOpenings, 2, 3, 1);
    phase(s, "north cut");
    cutAll(s, groundOpenings, 3, 4, 1);
    phase(s, "west cut");
    s.view(6);
    s.cmd("zoomextents");
    s.wait(800);

    s.caption("The ground floor becomes one group");
    s.cmd("selectall");
    s.cmd("group");
    const int groundGroup = groupOfSelection(s.doc());
    check(s, groundGroup >= 0, "ground floor group");
    s.line("groupname " + std::to_string(groundGroup) + " Ground floor");
    s.cmd("selectnone");
    s.wait(600);

    // ================================================================ furnace and ground-floor ducts
    s.caption("A furnace in the garage, by the hall wall");
    s.tool("rectangle");
    const Box furnace = box(28, 17, 32, 21, 5);
    footprint(s, furnace, 0, 8);
    s.tool("pushpull");
    pull(s, furnace, 0, 8);
    s.tool("select");
    s.moveTo(ft(30, 19, 5), 8);
    s.point("ptpl", ft(30, 19, 5));
    s.cmd("group");
    const int furnaceGroup = groupOfSelection(s.doc());
    check(s, furnaceGroup >= 0, "furnace group");
    s.line("groupname " + std::to_string(furnaceGroup) + " Furnace");
    s.line("color 70 74 82");
    s.tool("paint");
    s.click(ft(30, 19, 5), 6);
    s.tool("select");
    s.cmd("selectnone");
    s.wait(500);

    // The ducts run in the space between the floors: a trunk from the furnace, with branches that rise out of its top,
    // run over the room walls and drop into each room. A riser takes a second trunk up to the space between the second
    // floor ceiling and the roof.
    const float zc1 = 9.6f, top1 = zc1 + 5.f / 12.f, br1 = 10.9f, drop1 = 8.9f;   // ground floor ceiling space
    const float zc2 = 21.6f, top2 = zc2 + 4.f / 12.f, br2 = 22.6f, drop2 = 20.9f;  // second floor ceiling space
    zoomAt(s, Vec3(22, 15, 8), 3);
    s.caption("Supply trunk, 16\" x 10\": up from the furnace into the space between the floors");
    s.setPace(170, 10);
    s.tool("duct");
    s.type("16in,10in");
    // (Every start point is a whole-foot point: a click on a surface snaps to whole feet.)
    run(s, Vec3(29, 19, 5), {{Up, Vec3(29, 19, zc1)}, {Red, Vec3(16, 19, zc1)}, {Green, Vec3(16, 5, zc1)}});

    s.caption("8\" branches: up out of the trunk, over the walls, down into each room");
    s.type("8in");
    auto branch = [&](float x, float y, float level, float down, std::vector<Seg> path) {
        std::vector<Seg> segs = {{Up, Vec3(x, y, level)}};
        segs.insert(segs.end(), path.begin(), path.end());
        const Vec3 end = segs.back().to;
        segs.push_back({Up, Vec3(end.x(), end.y(), down)});
        run(s, Vec3(x, y, level == br1 ? top1 : top2), segs);
    };
    branch(16, 9, br1, drop1, {{Red, Vec3(7, 9, br1)}});                                // south-west bedroom
    branch(16, 15, br1, drop1, {{Red, Vec3(8, 15, br1)}});                              // west bathroom
    branch(19, 19, br1, drop1, {{Green, Vec3(19, 27, br1)}, {Red, Vec3(7, 27, br1)}});  // north-west bedroom
    branch(22, 19, br1, drop1, {{Green, Vec3(22, 29, br1)}});                           // north bathroom
    branch(25, 19, br1, drop1, {{Green, Vec3(25, 26, br1)}, {Red, Vec3(33, 26, br1)}});  // north-east bedroom

    s.caption("12\" return: from a grille in the hall ceiling back to the furnace");
    s.type("12in");
    run(s, Vec3(31, 19, 5), {{Up, Vec3(31, 19, zc1)}, {Green, Vec3(31, 9, zc1)}, {Red, Vec3(18, 9, zc1)},
                                   {Up, Vec3(18, 9, drop1)}});

    s.caption("Riser, 14\" x 8\": from the trunk up to the space above the second floor");
    s.type("14in,8in");
    run(s, Vec3(16, 6, top1), {{Up, Vec3(16, 6, zc2)}, {Green, Vec3(16, 24, zc2)}, {Red, Vec3(31, 24, zc2)}});

    // Look down on the upper ducts: after the zoom the camera is near their height and their tops look thin.
    {
        const std::string mid = std::to_string(s.v.width() / 2) + " " + std::to_string(s.v.height() / 2);
        for (int i = 0; i < 10; ++i) s.line("orbit " + mid + " 0 8");
        s.cmd("zoomextents");
    }
    zoomAt(s, Vec3(22, 15, 21), 3);
    if (std::getenv("DEMO_STATUS")) {
        const Vec3 e = s.v.camera().eye();
        std::printf("eye %.1f %.1f %.1f ft\n", e.x() / kFt, e.y() / kFt, e.z() / kFt);
    }
    s.caption("7\" branches: living room, kitchen, bathroom, office, dining room");
    s.type("7in");
    branch(16, 12, br2, drop2, {{Red, Vec3(8, 12, br2)}});                              // living room
    branch(16, 19, br2, drop2, {{Red, Vec3(9, 19, br2)}});                              // kitchen
    branch(16, 10, br2, drop2, {{Red, Vec3(30, 10, br2)}, {Green, Vec3(30, 4, br2)}});  // bathroom
    branch(24, 24, br2, drop2, {{Green, Vec3(24, 12, br2)}, {Red, Vec3(33, 12, br2)}});          // office
    branch(28, 24, br2, drop2, {{Green, Vec3(28, 28, br2)}, {Red, Vec3(33, 28, br2)}});          // dining room
    s.tool("select");
    s.wait(1000);

    // ================================================================ second floor, built beside the house
    // On open ground, so every click lands on the ground: the walls east of the house, the floor slab south of it and
    // the roof south-east of it. Each becomes a group and is then moved into place.
    const float DX = 52, DY = -50;
    s.caption("Second floor walls: built beside the house first");
    s.setPace(150, 8);
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, DX - 8, -8, DX + 41, 34);
    s.tool("rectangle");
    auto X = [&](Box b) {
        b.x0 += DX;
        b.x1 += DX;
        b.sx += DX;
        return b;
    };
    std::vector<Box> upper = {
        X(box(0, 0, 40, 1, 11)), X(box(0, 32, 40, 33, 11, 3)), X(box(0, 1, 1, 32, 11)), X(box(39, 1, 40, 32, 11, 1)),
        X(box(26, 8, 39, 8.5f, H)), X(box(26.5f, 16, 30, 16.5f, H, 3)), X(box(33, 16, 39, 16.5f, H)),
        X(box(26, 1, 26.5f, 2, H)), X(box(26, 5, 26.5f, 8, H)), X(box(26, 8.5f, 26.5f, 16, H)), X(box(26, 27, 26.5f, 32, H)),
        X(box(34, 1, 34.5f, 4, H)), X(box(34, 7, 34.5f, 8, H)),
    };
    for (const Box& b : upper) footprint(s, b, 0, 6);
    s.caption("Kitchen island and counter, balcony railing");
    std::vector<Box> fittings = {
        X(box(4, 21, 13, 24, 3)), X(box(2, 30, 18, 32, 3)),
        X(box(0, -7, 26.5f, -6.5f, 3.5f)), X(box(0, -6.5f, 0.5f, 0, 3.5f, 3)), X(box(26, -6.5f, 26.5f, 0, 3.5f, 3)),
    };
    for (const Box& b : fittings) footprint(s, b, 0, 6);
    s.cmd("zoomextents");
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.setPace(130, 7);
    std::vector<Box> upAll = upper;
    upAll.insert(upAll.end(), fittings.begin(), fittings.end());
    raise(s, upAll, 0);

    s.caption("Windows, and the doors out to the balcony");
    s.setPace(140, 8);
    const std::vector<Opening> upperOpenings = {
        {0, 0, DX + 10, DX + 14, 0, 7},   // balcony doors
        {0, 0, DX + 3, DX + 7, 3, 7},     // living room
        {0, 0, DX + 18, DX + 22, 3, 7},   // living room
        {0, 0, DX + 29, DX + 32, 4, 7},   // bathroom
        {1, DX + 40, 20, 30, 3, 7},       // dining room
        {1, DX + 40, 10, 14, 3, 7},       // office
        {1, DX + 40, 3, 6, 4, 7},         // laundry
        {2, 33, DX + 7, DX + 13, 4, 7},   // kitchen
        {2, 33, DX + 30, DX + 36, 3, 7},  // dining room
        {3, DX, 6, 12, 3, 7},             // living room, west
    };
    cutAll(s, upperOpenings, 0, 2, 1);
    cutAll(s, upperOpenings, 1, 5, 1);
    cutAll(s, upperOpenings, 2, 3, 1);
    cutAll(s, upperOpenings, 3, 4, 1);
    s.view(6);
    s.cmd("zoomextents");
    selectBox(s, DX - 3, -10, DX + 43, 36);
    s.cmd("group");
    const int upperGroup = groupOfSelection(s.doc());
    check(s, upperGroup >= 0, "second floor group");
    s.line("groupname " + std::to_string(upperGroup) + " Second floor");
    s.cmd("selectnone");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");
    s.wait(500);

    s.caption("The second floor slab and the balcony, 6\" thick");
    s.line("view 0");
    s.line("ortho 1");
    s.tool("rectangle");
    s.cmd("zoomextents");
    frame(s, -2, DY - 9, 42, DY + 35);
    const Box slab = box(0, DY, 40, DY + 33, 0.5f), balcony = box(0, DY - 7, 26.5f, DY, 0.5f, 3);
    footprint(s, slab, 0);
    footprint(s, balcony, 0);
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.tool("pushpull");
    pull(s, slab, 0);
    pull(s, balcony, 0);
    selectBox(s, -3, DY - 10, 43, DY + 36);
    s.cmd("group");
    const int slabGroup = groupOfSelection(s.doc());
    check(s, slabGroup >= 0, "slab group");
    s.line("groupname " + std::to_string(slabGroup) + " Second floor slab");
    s.cmd("selectnone");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");

    s.caption("A flat roof with a 1 ft overhang");
    s.line("view 0");
    s.line("ortho 1");
    s.tool("rectangle");
    s.cmd("zoomextents");
    frame(s, DX - 3, DY - 3, DX + 43, DY + 36);
    const Box roof = box(DX - 1, DY - 1, DX + 41, DY + 34, 1);
    footprint(s, roof, 0);
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.tool("pushpull");
    pull(s, roof, 0);
    selectBox(s, DX - 3, DY - 4, DX + 44, DY + 37);
    s.cmd("group");
    const int roofGroup = groupOfSelection(s.doc());
    check(s, roofGroup >= 0, "roof group");
    s.line("groupname " + std::to_string(roofGroup) + " Roof");
    s.cmd("selectnone");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");
    s.wait(600);

    // ================================================================ moving the pieces into place
    s.caption("Move: the slab onto the ground floor walls");
    s.setPace(200, 12);
    // Move: pick a corner of the piece, lock an axis with an arrow key, type the distance.
    auto moveBy = [&](const Vec3& from, int axisKey, const Vec3& delta) {
        s.tool("move");
        s.click(ft(from.x(), from.y(), from.z()), 10);
        const Vec3 to = from + delta;
        s.moveTo(ft(from.x() + delta.x() * 0.4f, from.y() + delta.y() * 0.4f, from.z() + delta.z() * 0.4f), 20);
        s.key(axisKey);
        s.type(feet(delta.length()));
        (void)to;
    };
    // Up first: a corner still at ground level after a sideways move would sit on a corner of the ground floor.
    moveBy(Vec3(40, DY, 0), Up, Vec3(0, 0, Z2 - 0.5f));
    moveBy(Vec3(40, DY, Z2 - 0.5f), Green, Vec3(0, -DY, 0));
    s.caption("Move: the second floor walls on top of the slab");
    moveBy(Vec3(DX + 40, 0, 0), Up, Vec3(0, 0, Z2));
    moveBy(Vec3(DX + 40, 0, Z2), Red, Vec3(-DX, 0, 0));
    s.caption("Move: the roof on top");
    moveBy(Vec3(DX + 41, DY - 1, 0), Up, Vec3(0, 0, Z2 + 11));
    moveBy(Vec3(DX + 41, DY - 1, Z2 + 11), Red, Vec3(-DX, 0, 0));
    moveBy(Vec3(41, DY - 1, Z2 + 11), Green, Vec3(0, -DY, 0));
    s.tool("select");
    s.cmd("selectnone");
    s.cmd("zoomextents");
    {
        Vec3 lo, hi;
        s.doc().groupBounds(slabGroup, lo, hi);
        check(s, near(lo.x() / kFt, 0) && near(lo.y() / kFt, -7) && near(lo.z() / kFt, 11.5f), "slab in place");
        s.doc().groupBounds(upperGroup, lo, hi);
        if (std::getenv("DEMO_STATUS")) std::printf("upper %g %g %g .. %g %g %g\n", lo.x() / kFt, lo.y() / kFt, lo.z() / kFt, hi.x() / kFt, hi.y() / kFt, hi.z() / kFt);
        check(s, near(lo.x() / kFt, 0) && near(lo.z() / kFt, 12) && near(hi.z() / kFt, 23), "second floor in place");
        s.doc().groupBounds(roofGroup, lo, hi);
        check(s, near(lo.x() / kFt, -1) && near(lo.y() / kFt, -1) && near(lo.z() / kFt, 23), "roof in place");
    }
    s.wait(1500);

    s.caption("See Through: the ducts inside the house");
    for (int g : {roofGroup, upperGroup, slabGroup, groundGroup}) {
        s.line("outline " + std::to_string(g));
        s.cmd("seethrough");
        s.wait(900);
    }
    s.cmd("selectnone");
    s.wait(1500);

    s.caption("Orbit around the finished plan");
    const std::string mid = std::to_string(s.v.width() / 2) + " " + std::to_string(s.v.height() / 2);
    for (int i = 0; i < 90; ++i) s.line("orbit " + mid + " 8 0");
    s.wait(1000);
    s.caption("Done: ground floor, second floor, roof and the whole duct plan");
    s.wait(4000);
    s.caption("");
    s.wait(1500);

    {
        std::map<std::string, int> names;
        for (const auto& [g, n] : s.doc().groupNames()) ++names[n];
        for (const auto& [n, c] : names) std::printf("group %dx %s\n", c, n.c_str());
        if (std::getenv("DEMO_STATUS"))
            for (const auto& [g, n] : s.doc().groupNames()) {
                Vec3 lo, hi;
                s.doc().groupBounds(g, lo, hi);
                std::printf("  %s: %.1f %.1f %.1f .. %.1f %.1f %.1f\n", n.c_str(), lo.x() / kFt, lo.y() / kFt, lo.z() / kFt,
                            hi.x() / kFt, hi.y() / kFt, hi.z() / kFt);
            }
    }
    std::ofstream o(argv[1], std::ios::binary);
    // The view size it was rehearsed at: evercad_replay uses it (pixel steps depend on it); the player skips it.
    o << "size " << s.v.width() << " " << s.v.height() << " 1\n";
    for (const std::string& l : s.out) o << l << "\n";
    std::printf("%zu lines, %d failures, %d pointer positions off screen, about %.0f s\n", s.out.size(), s.failures,
                s.offscreen, s.ms / 1000.0);
    return s.failures ? 1 : 0;
}
