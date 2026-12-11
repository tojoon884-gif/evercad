#pragma once

#include <QIcon>
#include <QString>

// Toolbar and menu icons, drawn in code with QPainter (no image files, no third-party artwork). The style follows
// what SketchUp users expect to recognise - a pencil for Line, a box with an arrow for Push/Pull, a bucket for
// Paint - but every picture here is original.
//
// `id` is a tool id from the tool registry ("line", "pushpull", ...) or a command: "group", "ungroup", "hide",
// "unhide", "extents". An unknown id gives a null icon.
QIcon toolIcon(const QString& id);
