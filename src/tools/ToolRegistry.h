#pragma once

#include "tools/Tool.h"

#include "core/Str.h"
#include "core/Input.h"
#include <functional>
#include <memory>
#include <vector>

struct ToolInfo {
    Str id;            // stable identifier, e.g. "line"
    Str name;          // shown in the toolbar
    int shortcut = 0;      // Key:: code of the one-key shortcut, 0 = none
    std::function<std::unique_ptr<Tool>(ToolContext&)> create;
    Str menu;          // menu-bar menu to list it in, e.g. "Draw"; empty = toolbar button
};

// The window builds its menus and toolbar from this list, so a new tool appears
// in the UI as soon as it is registered. No other file needs to change.
class ToolRegistry {
public:
    void add(ToolInfo info) { m_tools.push_back(std::move(info)); }
    const std::vector<ToolInfo>& tools() const { return m_tools; }

    const ToolInfo* find(const Str& id) const {
        for (const ToolInfo& t : m_tools)
            if (t.id == id) return &t;
        return nullptr;
    }

private:
    std::vector<ToolInfo> m_tools;
};

void registerBuiltinTools(ToolRegistry& registry);  // tools/BuiltinTools.cpp
