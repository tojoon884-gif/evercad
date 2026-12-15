#include "tools/RunTools.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>

namespace {

constexpr float kMaxSize = 5.f;  // meters: anything bigger is a typing mistake

int layerNamed(Document& doc, const std::string& name) {
    for (const Layer& l : doc.layers())
        if (l.name == name) return l.id;
    return doc.addLayer(name);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

bool sizeOk(float v) { return v > 1e-4f && v <= kMaxSize; }

// A typed pipe or duct size: a bare number is inches (feet/inch models) or millimeters (metric).
bool parseSizeText(const std::string& text, float& meters) {
    double m = 0;
    if (!parseTradeSize(text, m)) return false;
    meters = float(m);
    return true;
}

// Removes the first of `words` found in `t` (whole word: not part of a longer one) and says whether one was.
bool takeWord(std::string& t, std::initializer_list<const char*> words) {
    for (const char* w : words) {
        const std::string word(w);
        for (size_t at = t.find(word); at != std::string::npos; at = t.find(word, at + 1)) {
            const bool startOk = at == 0 || !std::isalpha((unsigned char)t[at - 1]);
            const size_t end = at + word.size();
            const bool endOk = end >= t.size() || !std::isalpha((unsigned char)t[end]);
            if (startOk && endOk) {
                t.replace(at, word.size(), " ");
                return true;
            }
        }
    }
    return false;
}

}  // namespace

// ------------------------------------------------------------------ RunTool

RunTool::RunTool(ToolContext& ctx) : LineTool(ctx) { armSizeBox(); }

void RunTool::armSizeBox() {
    setValueBox("Size");  // also clears what was typed
    m_sizeBox = true;
}

void RunTool::mousePress(const PointerEvent& ev) {
    if (m_drawing && !m_path.empty()) {
        Vec3 end;
        SnapKind kind;
        // A click on the run's last point ends it (like a double-click on the end of a SketchUp line chain).
        if (computeEnd(ev, end, kind) && (applyTyped(end) - m_start).length() < 1e-3f) {
            finishRun("Run finished.");
            return;
        }
    }
    LineTool::mousePress(ev);
    if (m_drawing) m_sizeBox = false;
}

void RunTool::mouseMove(const PointerEvent& ev) {
    LineTool::mouseMove(ev);
    if (!m_drawing && m_hover.valid && !isFeature(m_hover.kind)) m_ctx.status(sizeHelp());
}

void RunTool::valueEdited(const Str& text) {
    if (m_drawing) {
        LineTool::valueEdited(text);
        return;
    }
    if (parseSize(text, false)) m_ctx.status(Str("Size %1: press Enter to use it.").arg(text.trimmed()));
}

bool RunTool::valueEntered(const Str& text) {
    if (m_drawing) {
        if (text.trimmed().empty()) {  // Enter on an empty box ends the run
            finishRun("Run finished.");
            return true;
        }
        return LineTool::valueEntered(text);
    }
    if (!parseSize(text, true)) {
        m_ctx.status(sizeHelp());
        return false;
    }
    armSizeBox();
    m_ctx.status(Str("Size set: %1. Click where the run starts (the size stays until you type another).").arg(runName()));
    return true;
}

bool RunTool::segmentAllowed(const Vec3& a, const Vec3& b) {
    if (m_path.size() >= 2) {
        const Vec3 prev = (m_path.back() - m_path[m_path.size() - 2]).normalized();
        if (Vec3::dotProduct(prev, (b - a).normalized()) < -0.999f) {
            m_ctx.status("A run cannot turn straight back on itself: go sideways first (two elbows).");
            return false;
        }
    }
    std::vector<Vec3> path = m_path;
    if (path.empty()) path.push_back(a);
    path.push_back(b);
    Document trial;
    if (!buildRun(trial, path, profile(), color())) {
        m_ctx.status("Too short for this size: the bends at both ends of that piece would overlap. Make it longer.");
        return false;
    }
    return true;
}

void RunTool::addSegment(const Vec3& a, const Vec3& b) {
    if (m_path.empty()) m_path.push_back(a);
    m_path.push_back(b);
    Document part;
    buildRun(part, m_path, profile(), color());  // segmentAllowed has checked that it builds
    Document& doc = m_ctx.doc;
    if (m_run >= 0) doc.eraseGroupTree(m_run);  // the run is rebuilt whole, so the new elbow fits
    m_run = doc.insertDocument(part, Vec3(0, 0, 0), 0);
    doc.setGroupName(m_run, runName());
    doc.setGroupLayer(m_run, layerNamed(doc, layerName()));
    m_ctx.status(Str("%1: %2 so far. Click the next point; Esc or Enter ends the run.")
                     .arg(runName(), lengthText([&] {
                         float len = 0.f;
                         for (size_t i = 1; i < m_path.size(); ++i) len += (m_path[i] - m_path[i - 1]).length();
                         return len;
                     }())));
}

void RunTool::finishRun(const Str& message) {
    const bool had = m_run >= 0;
    m_path.clear();
    m_run = -1;
    LineTool::cancel();
    armSizeBox();
    m_ctx.status(had ? message : sizeHelp());
}

void RunTool::cancel() {
    // Esc, a tool switch, undo: the run so far stays (each click was its own undo step); only the chain ends.
    // The size box is ready again at once, so a new size can be typed straight after Esc (a tool switch closes it:
    // View::setTool).
    const bool had = m_run >= 0;
    m_path.clear();
    m_run = -1;
    LineTool::cancel();
    armSizeBox();
    if (had) m_ctx.status(Str("Run finished. %1").arg(sizeHelp()));
}

void RunTool::paintOverlay(Overlay& out) const {
    LineTool::paintOverlay(out);
    if (!m_drawing || (m_end - m_start).length() < 1e-3f) return;
    // The section at both ends of the segment being placed: shows the size before it is built.
    const Vec4 c(0.25f, 0.45f, 0.85f, 1.f);
    for (const Vec3& at : {m_start, m_end}) {
        const std::vector<Vec3> ring = runSection(at, m_end - m_start, profile());
        for (size_t i = 0; i < ring.size(); ++i) out.addLine(ring[i], ring[(i + 1) % ring.size()], c);
    }
}

// ------------------------------------------------------------------ Pipe

const std::vector<PipeTool::Material>& PipeTool::materials() {
    static const std::vector<Material> list = {
        {"copper", Color::rgb(184, 115, 51)},
        {"pvc", Color::rgb(236, 236, 228)},   // drain, waste and vent
        {"cold", Color::rgb(52, 120, 210)},   // PEX, cold water
        {"hot", Color::rgb(205, 55, 45)},     // PEX, hot water
        {"gas", Color::rgb(232, 190, 40)},    // yellow gas line
    };
    return list;
}

Str PipeTool::hint() const {
    return "Pipe: type the outside diameter first if you want another size, optionally with a material (3/4\", 50mm pvc; "
           "copper, pvc, cold, hot, gas), then click the start and each next point like the Line tool. X/Y/Z or the "
           "arrow keys lock an axis, a typed length sets a segment. Bends get elbows. Esc, Enter or a click on the "
           "last point ends the run.";
}

RunProfile PipeTool::profile() const {
    RunProfile p;
    p.round = true;
    p.width = p.height = m_ctx.runs.pipeDiameter;
    p.sides = m_ctx.runs.pipeDiameter > 0.08f ? 24 : 16;
    p.bendRadius = 1.0f;
    return p;
}

Color PipeTool::color() const {
    const auto& m = materials();
    return m[size_t(std::clamp(m_ctx.runs.pipeMaterial, 0, int(m.size()) - 1))].color;
}

std::string PipeTool::runName() const {
    const auto& m = materials();
    return "Pipe " + formatSize(m_ctx.runs.pipeDiameter) + " " +
           m[size_t(std::clamp(m_ctx.runs.pipeMaterial, 0, int(m.size()) - 1))].name;
}

bool PipeTool::parseSize(const Str& text, bool apply) {
    std::string t = lower(text.trimmed());
    int material = -1;
    const auto& m = materials();
    for (size_t i = 0; i < m.size(); ++i) {
        const size_t at = t.find(m[i].name);
        if (at != std::string::npos) {
            material = int(i);
            t.erase(at, std::char_traits<char>::length(m[i].name));
            break;
        }
    }
    t = Str(t).trimmed();
    float d = 0.f;
    if (!t.empty() && (!parseSizeText(t, d) || !sizeOk(std::fabs(d)))) return false;
    if (t.empty() && material < 0) return false;
    if (apply) {
        if (!t.empty()) m_ctx.runs.pipeDiameter = std::fabs(d);
        if (material >= 0) m_ctx.runs.pipeMaterial = material;
    }
    return true;
}

Str PipeTool::sizeHelp() const {
    return Str("Pipe %1. Click the start point, or type another diameter first (3/4, 1 1/4 pvc, 50mm; a bare number "
               "is inches, or millimeters in a metric model; materials: copper, pvc, cold, hot, gas).")
        .arg(runName().substr(5));
}

// ------------------------------------------------------------------ Duct

Str DuctTool::hint() const {
    return "Duct: type the size first if you want another one: 10x8 or 20x10 for a rectangular duct, 8 for a round one, "
           "16x8 oval for a flat oval (a bare number is inches, or millimeters in a metric model; 300x200mm works too), "
           "then click the start and each next point like the Line tool. X/Y/Z or the arrow keys lock an axis, a typed length sets a segment. Bends get elbows. Esc, Enter "
           "or a click on the last point ends the run.";
}

RunProfile DuctTool::profile() const {
    RunProfile p;
    p.round = m_ctx.runs.ductRound;
    if (p.round) {
        p.width = p.height = m_ctx.runs.ductDiameter;
        p.sides = 24;
    } else {
        p.oval = m_ctx.runs.ductOval;
        p.width = m_ctx.runs.ductWidth;
        p.height = m_ctx.runs.ductHeight;
        p.sides = 24;
    }
    p.bendRadius = 1.0f;
    return p;
}

Color DuctTool::color() const { return Color::rgb(178, 184, 190); }  // galvanized steel

std::string DuctTool::runName() const {
    if (m_ctx.runs.ductRound) return "Round duct " + formatSize(m_ctx.runs.ductDiameter);
    return std::string(m_ctx.runs.ductOval ? "Oval duct " : "Duct ") + formatSize(m_ctx.runs.ductWidth) + " x " +
           formatSize(m_ctx.runs.ductHeight);
}

bool DuctTool::parseSize(const Str& text, bool apply) {
    // "10x8", "20 x 10", "16x8 oval", "8", "8 round", "300x200mm", "12in,8in". The shape word may come first or last.
    std::string t = lower(text.trimmed());
    for (const char* times : {"\xC3\x97", "*"})  // the multiplication sign, a star
        for (size_t at = t.find(times); at != std::string::npos; at = t.find(times))
            t.replace(at, std::char_traits<char>::length(times), "x");
    for (const char* dia : {"\xC3\xB8", "\xC3\x98", "\xE2\x8C\x80"})  // the diameter signs: o-slash, O-slash, U+2300
        for (size_t at = t.find(dia); at != std::string::npos; at = t.find(dia))
            t.replace(at, std::char_traits<char>::length(dia), " round ");
    const bool oval = takeWord(t, {"oval", "flat oval", "fo"});
    if (oval) takeWord(t, {"flat"});
    const bool round = takeWord(t, {"round", "dia", "diameter", "circular", "circle"});
    const bool rect = takeWord(t, {"rectangular", "rectangle", "rect", "square"});
    if (int(oval) + int(round) + int(rect) > 1) return false;
    StrList parts;
    for (const Str& part : Str(t).split(",;x"))
        if (!part.trimmed().empty()) parts.push_back(part.trimmed());
    if (parts.empty() || parts.size() > 2) return false;
    // "300x200mm": a unit written once, after the second number, counts for both.
    auto hasUnit = [](const std::string& s) {
        for (const unsigned char ch : s)
            if (std::isalpha(ch) || ch == '\'' || ch == '"') return true;
        return false;
    };
    if (parts.size() == 2 && !hasUnit(parts[0]) && hasUnit(parts[1])) {
        size_t k = 0;
        while (k < parts[1].size() && !(std::isalpha((unsigned char)parts[1][k]) || parts[1][k] == '\'' || parts[1][k] == '"'))
            ++k;
        parts[0] = Str(parts[0] + parts[1].substr(k));
    }
    float a = 0.f, b = 0.f;
    if (!parseSizeText(parts[0], a) || !sizeOk(std::fabs(a))) return false;
    if (parts.size() == 2 && (!parseSizeText(parts[1], b) || !sizeOk(std::fabs(b)))) return false;
    const bool isRound = parts.size() == 1 && !rect && !oval;
    if (round && parts.size() == 2) return false;  // a round duct has one size
    if (parts.size() == 1 && (rect || oval)) {     // "12 square": as wide as tall; "12 oval" is not a size
        if (oval) return false;
        b = a;
    }
    if (apply) {
        m_ctx.runs.ductRound = isRound;
        m_ctx.runs.ductOval = oval;
        if (isRound) {
            m_ctx.runs.ductDiameter = std::fabs(a);
        } else {
            m_ctx.runs.ductWidth = std::fabs(a);
            m_ctx.runs.ductHeight = std::fabs(b);
        }
    }
    return true;
}

Str DuctTool::sizeHelp() const {
    return Str("Duct size: %1. To change it, type a new size and press Enter before clicking: 20x20 or 16x10 "
               "(rectangular, width x height), 8 (round), 16x8 oval. A bare number is inches, or millimeters in a "
               "metric model. Then click the start point.").arg(runName());
}
