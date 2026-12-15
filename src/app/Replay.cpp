#include "app/Replay.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"

#include "core/Units.h"

#include <cmath>
#include <cstdlib>
#include <sstream>

namespace {
Camera::StdView stdView(int n) {
    static const Camera::StdView v[] = {Camera::StdView::Top,  Camera::StdView::Bottom, Camera::StdView::Front, Camera::StdView::Back,
                                        Camera::StdView::Left, Camera::StdView::Right,  Camera::StdView::Iso};
    return v[n < 0 ? 0 : (n > 6 ? 6 : n)];
}
}  // namespace

IPoint projectToView(const View& view, const Vec3& p) {
    float x = 0.f, y = 0.f;
    view.camera().project(p, view.width(), view.height(), x, y);
    return IPoint(int(std::lround(x)), int(std::lround(y)));
}

ReplayResult replayCommands(View& view, const std::string& text,
                            const std::function<bool(const std::string&, std::string&)>& load) {
    ReplayResult r;
    std::istringstream in(text);
    std::string line;
    int no = 0;
    auto fail = [&](const std::string& why) {
        r.ok = false;
        r.line = no;
        r.error = why + ": " + line;
        return r;
    };
    std::vector<std::string> lines;
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(std::move(l));
    }
    for (size_t li = 0; li < lines.size(); ++li) {
        line = lines[li];
        ++no;
        // A tool's question is answered on the line after the one that asks it: queue the answer first.
        if (li + 1 < lines.size() && lines[li + 1].compare(0, 7, "answer ") == 0)
            view.replayAnswer(lines[li + 1].size() > 7 && lines[li + 1][7] == '1');
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd) || cmd[0] == '#') continue;
        ++r.executed;
        int a = 0, b = 0, c = 0, d = 0;
        auto ints = [&](int n) {
            int* v[4] = {&a, &b, &c, &d};
            for (int i = 0; i < n; ++i)
                if (!(ls >> *v[i])) return false;
            return true;
        };
        if (cmd == "size") {
            float ratio = 1.f;
            if (!ints(2) || !(ls >> ratio)) return fail("size needs W H RATIO");
            view.setSize(a, b, ratio);
        } else if (cmd == "tool") {
            std::string id;
            ls >> id;
            if (id == "ruler") id = "tape";  // the Ruler became the Tape Measure
            if (!view.tools().find(id)) return fail("unknown tool");
            view.setTool(id);
        } else if (cmd == "tpl") {
            if (!ints(3)) return fail("needs X Y MODS");
            view.mouseTripleClick(IPoint(a, b), Modifiers{static_cast<unsigned>(c)});
        } else if (cmd == "editgroup") {
            if (!ints(2)) return fail("editgroup needs X Y");
            view.editGroupAt(IPoint(a, b));
        } else if (cmd == "edit" || cmd == "outline") {
            if (!ints(1)) return fail("needs a group id");
            if (cmd == "edit") view.editGroup(a);
            else view.selectGroupInOutliner(a);
        } else if (cmd == "groupname") {
            if (!ints(1)) return fail("groupname needs ID NAME");
            std::string name;
            std::getline(ls, name);
            if (!name.empty() && name.front() == ' ') name.erase(name.begin());
            view.setGroupName(a, name);
        } else if (cmd == "move" || cmd == "down" || cmd == "up" || cmd == "dbl") {
            if (!ints(3)) return fail("needs X Y MODS");
            const IPoint p(a, b);
            const Modifiers m{static_cast<unsigned>(c)};
            if (cmd == "move") view.mouseMove(p, m);
            else if (cmd == "down") view.mouseDown(p, m);
            else if (cmd == "up") view.mouseUp(p, m);
            else view.mouseDoubleClick(p, m);
        } else if (cmd == "pmove" || cmd == "pdown" || cmd == "pup" || cmd == "pdbl" || cmd == "ptpl") {
            // The same mouse commands at a MODEL point (meters): projected with the camera as it is when played, so a
            // scripted session (a demo, a test) does not depend on the window's size.
            float x = 0, y = 0, z = 0;
            if (!(ls >> x >> y >> z) || !ints(1)) return fail("needs X Y Z MODS");
            const IPoint p = projectToView(view, Vec3(x, y, z));
            const Modifiers m{static_cast<unsigned>(a)};
            if (cmd == "pmove") view.mouseMove(p, m);
            else if (cmd == "pdown") view.mouseDown(p, m);
            else if (cmd == "pup") view.mouseUp(p, m);
            else if (cmd == "pdbl") view.mouseDoubleClick(p, m);
            else view.mouseTripleClick(p, m);
        } else if (cmd == "key") {
            if (!ints(1)) return fail("key needs a code");
            view.keyPress(a);
        } else if (cmd == "char") {
            if (!ints(1)) return fail("char needs a code point");
            view.valueChar(unsigned(a));
        } else if (cmd == "backspace") {
            view.valueBackspace();
        } else if (cmd == "enter") {
            view.valueEnter();
        } else if (cmd == "cancel") {
            view.cancelCurrent();
        } else if (cmd == "cmd") {
            std::string n;
            ls >> n;
            if (n == "undo") view.undo();
            else if (n == "redo") view.redo();
            else if (n == "delete") view.deleteSelection();
            else if (n == "selectall") view.selectAll();
            else if (n == "selectnone") view.selectNone();
            else if (n == "group") view.groupSelection();
            else if (n == "ungroup") view.ungroupSelection();
            else if (n == "hide") view.hideSelection();
            else if (n == "unhide") view.showAllHidden();
            else if (n == "deleteguides") view.deleteAllGuides();
            else if (n == "zoomextents") view.zoomExtents();
            else if (n == "closegroup") view.closeGroup();
            else if (n == "lock") view.lockSelection(true);
            else if (n == "unlock") view.lockSelection(false);
            else if (n == "seethrough") view.seeThroughSelection(true);
            else if (n == "solid") view.seeThroughSelection(false);
            else if (n == "flipred") view.flipSelection(0);
            else if (n == "flipgreen") view.flipSelection(1);
            else if (n == "flipblue") view.flipSelection(2);
            else if (n == "copy") view.copySelection();
            else if (n == "cut") view.cutSelection();
            else if (n == "paste") view.paste();
            else if (n == "pasteinplace") view.pasteInPlace();
            else return fail("unknown command");
        } else if (cmd == "layer") {
            std::string what;
            ls >> what;
            auto restOfLine = [&] {
                std::string name;
                std::getline(ls, name);
                if (!name.empty() && name.front() == ' ') name.erase(name.begin());
                return name;
            };
            if (what == "add") view.addLayer(restOfLine());
            else if (what == "rename" && ints(1)) view.renameLayer(a, restOfLine());
            else if (what == "delete" && ints(1)) view.deleteLayer(a);
            else if (what == "show" && ints(2)) view.setLayerVisible(a, b != 0);
            else if (what == "assign" && ints(1)) view.setSelectionLayer(a);
            else return fail("bad layer command");
        } else if (cmd == "findcenter") {
            if (!ints(2)) return fail("findcenter needs X Y");
            view.findCenter(IPoint(a, b));
        } else if (cmd == "view") {
            if (!ints(1)) return fail("view needs a number 0-6");
            view.setStandardView(stdView(a));
        } else if (cmd == "ortho") {
            if (!ints(1)) return fail("ortho needs 0 or 1");
            view.setParallelProjection(a != 0);
        } else if (cmd == "orbit" || cmd == "pan") {
            if (!ints(4)) return fail("needs X Y DX DY");
            if (cmd == "orbit") view.orbit(IPoint(a, b), c, d);
            else view.pan(IPoint(a, b), c, d);
        } else if (cmd == "wheel") {
            float delta = 0.f;
            if (!ints(2) || !(ls >> delta)) return fail("wheel needs X Y DELTA");
            view.wheel(IPoint(a, b), delta);
        } else if (cmd == "color") {
            if (!ints(3)) return fail("color needs R G B");
            view.setPaintColor(Color::rgb(std::uint8_t(a), std::uint8_t(b), std::uint8_t(c)));
        } else if (cmd == "unit") {
            std::string id;
            ls >> id;
            const UnitInfo* u = unitById(id);
            if (!u) return fail("unknown unit");
            setCurrentUnit(u->unit);
            // The first command is the unit read from the settings at startup: the program does not re-frame the
            // camera for it (only a change in File > Settings does), so neither may the replay.
            if (r.executed > 1) view.unitsChanged();
        } else if (cmd == "stairplace") {
            int shape = 0, left = 1, first = 0;
            float rise = 0, width = 0, maxRiser = 0, tread = 0, gap = 0;
            if (!(ls >> shape >> left >> rise >> width >> maxRiser >> tread >> first >> gap) || shape < 0 || shape > 2)
                return fail("stairplace needs SHAPE LEFT RISE WIDTH MAXRISER TREAD FIRSTRISERS GAP");
            StairDesign d;
            d.shape = StairShape(shape);
            d.turnLeft = left != 0;
            d.rise = rise, d.width = width, d.maxRiser = maxRiser, d.tread = tread, d.firstFlightRisers = first, d.gap = gap;
            view.placeStair(d);
        } else if (cmd == "new") {
            view.replaceDocument(Document());
        } else if (cmd == "camera") {
            float v[8];
            int ortho = 0;
            if (!(ls >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> v[6] >> v[7] >> ortho))
                return fail("camera needs QW QX QY QZ TX TY TZ DIST ORTHO");
            view.setCameraState(Quat(v[0], v[1], v[2], v[3]), Vec3(v[4], v[5], v[6]), v[7], ortho != 0);
        } else if (cmd == "place") {
            std::string path;
            std::getline(ls, path);
            while (!path.empty() && path.front() == ' ') path.erase(path.begin());
            Document part;
            std::string err;
            if (!EvcFormat().importFile(path, part, err)) return fail("place: could not read the part (" + err + ")");
            view.startPlacing(std::move(part), textutil::pathFromUtf8(path).stem().u8string(), path);
        } else if (cmd == "answer") {
            // queued before the line that asked (see above)
        } else if (cmd == "image") {
            std::string path;
            std::getline(ls, path);
            while (!path.empty() && path.front() == ' ') path.erase(path.begin());
            std::vector<std::uint8_t> bytes;
            if (!textutil::readBytes(path, bytes)) return fail("image: could not read the picture");
            auto img = refimage::fromBytes(std::move(bytes), textutil::fileName(path));
            if (!img) return fail("image: not a picture this program can read");
            view.importImage(std::move(img), path);
        } else if (cmd == "load") {
            std::string path;
            std::getline(ls, path);
            while (!path.empty() && path.front() == ' ') path.erase(path.begin());
            std::string err;
            if (!load) return fail("load is not available here");
            if (!load(path, err)) return fail("load failed (" + err + ")");
        } else {
            return fail("unknown command");
        }
    }
    return r;
}
