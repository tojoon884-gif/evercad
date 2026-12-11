#pragma once

#include "core/Color.h"
#include "core/Document.h"
#include "core/Geometry.h"
#include "core/History.h"
#include "render/Overlay.h"

#include "core/Str.h"
#include "core/Input.h"
#include <functional>

// Everything a tool needs to know about one mouse event.
struct PointerEvent {
    Ray ray;                              // world-space ray under the cursor
    IPoint pos;                           // widget pixels
    Modifiers modifiers;
    float pixelScale = 0.f;               // world units per pixel at distance 1 (for pick tolerances)
    bool leftDown = false;                // the left button is held (a drag)
};

// What the viewport hands every tool. Tools never see widgets, OpenGL or the camera.
struct ToolContext {
    Document& doc;
    History& history;
    std::function<void(const Str&)> status;  // show a message in the status bar
    Color paintColor = Color::rgb(231, 76, 60);  // the Paint tool's current color (set by the UI)

    // The exact-value box at the bottom of the window. A tool that wants typed numbers
    // calls valueBox("Angle") to enable it with that label, and valueBox("") to turn it
    // off again. Use Tool::setValueBox(), which also copes with a missing callback.
    std::function<void(const Str&)> valueBox;
};

// Base class for all tools. To add a tool: subclass this, then register it in
// tools/BuiltinTools.cpp. Rules of thumb:
//   * call m_ctx.history.record(m_ctx.doc) right BEFORE you mutate the document;
//   * keep transient state (rubber-banding) in the tool and draw it in paintOverlay();
//   * cancel() must leave the document exactly as it was before the gesture started.
class Tool {
public:
    explicit Tool(ToolContext& ctx) : m_ctx(ctx) {}
    virtual ~Tool() = default;

    virtual Str hint() const = 0;  // shown when the tool is selected

    // True for tools where dragging the mouse draws a selection box (the Viewport draws the box
    // and calls Document::selectInRect). A click without a drag still reaches mousePress.
    virtual bool wantsBoxSelect() const { return false; }
    virtual void mousePress(const PointerEvent&) {}
    // Second click of a double-click. Qt delivers it instead of a press, so by default
    // it is just another click; only tools that care (Select) override it.
    virtual void mouseDoubleClick(const PointerEvent& ev) { mousePress(ev); }
    // A third click right after a double-click (the toolkit detects it). By default just another click.
    virtual void mouseTripleClick(const PointerEvent& ev) { mousePress(ev); }
    virtual void mouseMove(const PointerEvent&) {}  // hover, or a drag while PointerEvent::leftDown
    // Left button released (not for tools with wantsBoxSelect(): their release decides box or click).
    virtual void mouseRelease(const PointerEvent&) {}
    virtual void keyPress(int /*Qt::Key*/) {}

    // Exact-value box (see ToolContext::valueBox). valueEdited: the text changed, for a live
    // preview. valueEntered: Enter was pressed; return true if the tool used the value.
    virtual void valueEdited(const Str& /*text*/) {}
    virtual bool valueEntered(const Str& /*text*/) { return false; }
    virtual void cancel() {}  // Esc, tool switch, undo, document replaced
    // True between the clicks of one gesture (a line being drawn, a move between its two clicks): the command log
    // then keeps every mouse move, because where the cursor went can change the result.
    virtual bool inProgress() const { return false; }
    virtual void paintOverlay(Overlay&) const {}

protected:
    void setValueBox(const Str& label) {
        if (m_ctx.valueBox) m_ctx.valueBox(label);
    }

    ToolContext& m_ctx;
};
