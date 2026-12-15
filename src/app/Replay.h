#pragma once

#include "app/View.h"

#include <functional>
#include <string>

// Plays a command log (see CommandLog.h) back into a View, as if the same things had been done by hand.
struct ReplayResult {
    bool ok = true;
    int line = 0;           // 1-based line of the first problem
    std::string error;
    int executed = 0;       // commands run
};

// `load` opens a file for a "load PATH" line (returns false and sets the error text on failure); may be empty,
// then such lines are an error. Lines starting with # and blank lines are ignored. Stops at the first bad line.
// Where a model point appears in the view now (view pixels): what the pmove / pdown / pup / pdbl / ptpl commands use.
IPoint projectToView(const View& view, const Vec3& p);

ReplayResult replayCommands(View& view, const std::string& text,
                            const std::function<bool(const std::string& path, std::string& error)>& load = {});
