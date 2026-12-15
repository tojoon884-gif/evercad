#pragma once

#include <string>
#include <vector>

// A plain-text record of everything done in the program that changes or could change the model: tool choices,
// mouse clicks (as pixel positions in the view), keys, typed values, menu commands and camera moves. One command
// per line. Because the model only depends on these inputs, feeding the lines back to a fresh View (see
// Replay.h and the evercad_replay program) reproduces the same result, which makes bug reports exact.
//
// Lines (all numbers are integers unless noted):
//   size W H RATIO        size of the 3D view in pixels, device pixels per pixel (float)
//   tool ID               tool chosen (line, rectangle, ...)
//   move|down|up|dbl X Y MODS   pointer events, position relative to the view; MODS: 1 Shift, 2 Ctrl, 4 Alt.
//                         While nothing is in progress only the last move before the next command is kept; during
//                         a gesture (between the clicks of a line, a move, a rectangle, ...) every move is kept.
//   key CODE              a key the tools see (see Key:: in core/Input.h; letters are upper-case ASCII)
//   char CODEPOINT        a character typed into the exact-value box
//   backspace | enter     value box editing / confirming
//   cancel                Esc
//   cmd NAME              menu commands: undo redo delete selectall selectnone group ungroup hide unhide
//                         deleteguides zoomextents
//   layer add NAME | layer rename ID NAME | layer delete ID | layer show ID 0|1 | layer assign ID
//                         Layers panel / Entity Info (NAME is the rest of the line, may be empty)
//   tpl X Y MODS          a triple click (third click right after a double-click)
//   editgroup X Y | edit ID | outline ID   open the group at a pixel / by id; Outliner selection
//   groupname ID NAME     Entity Info name of a group
//   cmd ... closegroup lock unlock copy cut paste pasteinplace
//   findcenter X Y        right-click > Find Center on the circle / arc edge at that pixel
//   view N                standard view (0 top, 1 bottom, 2 front, 3 back, 4 left, 5 right, 6 iso)
//   camera QW QX QY QZ TX TY TZ DIST ORTHO   the whole camera: turn (quaternion), target, distance, parallel 0|1.
//                         Written with "unit" and "size" right after "new", so a log copied from there replays alone
//   ortho 0|1             parallel projection off / on
//   orbit|pan X Y DX DY, wheel X Y DELTA   camera navigation
//   color R G B           paint color
//   unit ID               length unit (m, cm, mm, ft, ...)
//   new                   File > New
//   load PATH             a file was opened (send that file along with the log)
//   place PATH            the Place tool was started with the library part in PATH (an .evc file)
//   image PATH            File > Import Image with the picture in PATH (send that file along with the log)
//   answer 0|1            the answer to a tool's question (Tape Measure: "Resize the model?"), right after the line
//                         that asked it
class CommandLog {
public:
    void add(const std::string& line) {
        m_lines.push_back(line);
        ++m_revision;
    }
    // Idle pointer moves and color changes come in long runs; only the last one of a run matters.
    void addReplacing(const std::string& prefix, const std::string& line) {
        if (!m_lines.empty() && m_lines.back().compare(0, prefix.size(), prefix) == 0) m_lines.back() = line;
        else m_lines.push_back(line);
        ++m_revision;
    }
    void clear() {
        m_lines.clear();
        ++m_revision;
    }
    const std::vector<std::string>& lines() const { return m_lines; }
    unsigned revision() const { return m_revision; }

    // The whole log as a file's text, with a short header.
    std::string text() const {
        std::string out = "# EverCad command log v1\n# Replay: evercad_replay <this file> [--dump] [--save out.evc]\n";
        for (const std::string& l : m_lines) out += l + "\n";
        return out;
    }
    // The last `n` lines, for showing in a window.
    std::string tail(size_t n) const {
        std::string out;
        const size_t from = m_lines.size() > n ? m_lines.size() - n : 0;
        if (from > 0) out += "... (" + std::to_string(from) + " earlier lines; Copy or Save has everything)\n";
        for (size_t i = from; i < m_lines.size(); ++i) out += m_lines[i] + "\n";
        return out;
    }

private:
    std::vector<std::string> m_lines;
    unsigned m_revision = 0;
};
