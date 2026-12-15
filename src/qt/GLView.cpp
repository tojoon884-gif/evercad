#include "qt/GLView.h"

#include "app/View.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QApplication>
#include <QDateTime>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <cmath>

namespace {

QOpenGLContext* g_ctx = nullptr;  // the context whose functions View::loadGL is loading

void* getProc(const char* name) {
    return g_ctx ? reinterpret_cast<void*>(g_ctx->getProcAddress(name)) : nullptr;
}

Modifiers mods(Qt::KeyboardModifiers m) {
    Modifiers out;
    out.set(Mod::Shift, m & Qt::ShiftModifier);
    out.set(Mod::Control, m & Qt::ControlModifier);
    out.set(Mod::Alt, m & Qt::AltModifier);
    return out;
}

IPoint ipoint(const QPointF& p) { return IPoint(int(std::lround(p.x())), int(std::lround(p.y()))); }

// Key codes the tools read themselves (axis locks, arrows).
int toolKey(int qtKey) {
    switch (qtKey) {
    case Qt::Key_X: return Key::X;
    case Qt::Key_Y: return Key::Y;
    case Qt::Key_Z: return Key::Z;
    case Qt::Key_Left: return Key::Left;
    case Qt::Key_Right: return Key::Right;
    case Qt::Key_Up: return Key::Up;
    case Qt::Key_Down: return Key::Down;
    default: return Key::None;
    }
}

}  // namespace

GLView::GLView(View& view, QWidget* parent) : QOpenGLWidget(parent), m_view(view) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);  // hover highlights and snapping without a button held
    setMinimumSize(200, 150);
}

GLView::~GLView() { releaseGL(); }

void GLView::withContext(const std::function<void()>& fn) {
    if (!m_glReady) return;
    makeCurrent();
    fn();
    doneCurrent();
}

void GLView::releaseGL() {
    if (!m_glReady || !context()) return;
    makeCurrent();
    m_view.releaseGL();
    doneCurrent();
    m_glReady = false;
}

void GLView::initializeGL() {
    g_ctx = context();
    const char* missing = nullptr;
    const bool loaded = View::loadGL(getProc, &missing);
    g_ctx = nullptr;
    if (!loaded) {
        m_glError = std::string("OpenGL function missing: ") + (missing ? missing : "?") + " (OpenGL 3.3 is required)";
        emit glFailed();
        return;
    }
    if (!m_view.initGL()) {
        m_glError = m_view.renderError();
        emit glFailed();
        return;
    }
    m_glReady = true;
    // The context goes away before this widget when the window is closed: free our GL objects while it still exists.
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] { releaseGL(); });
    syncSize();
    emit glReady();
}

void GLView::syncSize() { m_view.setSize(width(), height(), float(devicePixelRatioF())); }

void GLView::resizeGL(int, int) { syncSize(); }

void GLView::paintGL() {
    if (!m_glReady) return;
    syncSize();
    const qreal dpr = devicePixelRatioF();
    QPainter p(this);
    // Our own OpenGL drawing inside QPainter's native-painting block, so Qt restores the GL state it needs for the
    // 2D overlay afterwards.
    p.beginNativePainting();
    m_view.paint(int(std::lround(width() * dpr)), int(std::lround(height() * dpr)));
    p.endNativePainting();
    paintOverlay(p);
}

// Labels, selection box and scale bar, painted over the scene with QPainter.
void GLView::paintOverlay(QPainter& p) {
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    // Dimension text: along the dimension line, just above it, on a white patch that hides the line behind it.
    {
        QFont df = font();
        df.setPointSizeF(df.pointSizeF() * 1.05);
        const QFontMetricsF dm(df);
        p.setFont(df);
        for (const View::DimensionLabel& d : m_view.dimensionLabels()) {
            const QString text = QString::fromStdString(d.text);
            const qreal w = dm.horizontalAdvance(text) + 8, h = dm.height() + 2;
            p.save();
            p.translate(d.x, d.y);
            p.rotate(d.angle);
            const QRectF box(-w / 2, -h - 1, w, h);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 210));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(d.selected ? QColor(30, 90, 220) : QColor(25, 25, 30));
            p.drawText(box, Qt::AlignCenter, text);
            p.restore();
        }
    }

    // Tool labels (angle, length): white rounded box up and to the right of the point.
    QFont lf = font();
    lf.setBold(true);
    lf.setPointSizeF(lf.pointSizeF() * 1.1);
    const QFontMetricsF lm(lf);
    p.setFont(lf);
    for (const View::ScreenLabel& label : m_view.screenLabels()) {
        const QString text = QString::fromStdString(label.text);
        QRectF box(0, 0, lm.horizontalAdvance(text) + 14, lm.height() + 6);
        box.moveBottomLeft(QPointF(label.x + 16, label.y - 8));
        p.setPen(QPen(QColor(150, 165, 190, 200), 1));
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawRoundedRect(box, 4, 4);
        p.setPen(QColor(20, 40, 90));
        p.drawText(box, Qt::AlignCenter, text);
    }

    // Selection box: blue solid = window (completely inside), green dashed = crossing (touched).
    IPoint a, b;
    bool crossing = false;
    if (m_view.selectionBox(a, b, crossing)) {
        const QRectF r(QPointF(std::min(a.x(), b.x()), std::min(a.y(), b.y())), QPointF(std::max(a.x(), b.x()), std::max(a.y(), b.y())));
        const QColor line = crossing ? QColor(30, 150, 70) : QColor(30, 90, 220);
        QColor fill = line;
        fill.setAlpha(40);
        QPen pen(line, 1.5);
        if (crossing) pen.setDashPattern({4, 3});
        p.setPen(pen);
        p.setBrush(fill);
        p.drawRect(r);
    }

    // Scale bar in the bottom-left corner.
    View::ScaleBar sb;
    if (m_view.scaleBar(sb)) {
        QFont sf = font();
        p.setFont(sf);
        const QFontMetricsF sm(sf);
        const QString top = QString::fromStdString(sb.top), bottom = QString::fromStdString(sb.bottom);
        const qreal textW = std::max(sm.horizontalAdvance(top), sm.horizontalAdvance(bottom));
        const qreal lh = sm.height();
        const QRectF panel(10, height() - 10 - (2 * lh + 24), std::max<qreal>(sb.barPx, textW) + 20, 2 * lh + 24);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 210));
        p.drawRoundedRect(panel, 5, 5);
        const QColor ink(40, 50, 70);
        const qreal x0 = panel.left() + 10, x1 = x0 + sb.barPx, y = panel.top() + 6 + lh + 6;
        p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(x0, y), QPointF(x1, y));
        p.drawLine(QPointF(x0, y - 5), QPointF(x0, y + 5));
        p.drawLine(QPointF(x1, y - 5), QPointF(x1, y + 5));
        p.drawText(QPointF(x0, panel.top() + 4 + sm.ascent()), top);
        p.drawText(QPointF(x0, y + 8 + sm.ascent()), bottom);
    }
    if (m_playback || !m_caption.isEmpty()) paintPlayback(p);
}

// ------------------------------------------------------------------ playback

void GLView::setPlayback(bool on) {
    m_playback = on;
    if (!on) m_pointer = QPoint(-1, -1);
    update();
}

void GLView::setPlaybackPointer(QPoint pos, bool pressed) {
    m_pointer = pos;
    m_pointerDown = pressed;
    update();
}

void GLView::setCaption(const QString& text) {
    m_caption = text;
    update();
}

// The played log's pointer (an arrow; a ring while the button is down) and the caption banner.
void GLView::paintPlayback(QPainter& p) {
    if (m_playback && m_pointer.x() >= 0) {
        const QPointF o(m_pointer);
        if (m_pointerDown) {
            p.setPen(QPen(QColor(230, 120, 20), 2.5));
            p.setBrush(QColor(255, 170, 60, 70));
            p.drawEllipse(o, 14, 14);
        }
        QPainterPath arrow;
        arrow.moveTo(o);
        arrow.lineTo(o + QPointF(0, 21));
        arrow.lineTo(o + QPointF(5, 16));
        arrow.lineTo(o + QPointF(9, 25));
        arrow.lineTo(o + QPointF(12.5, 23.5));
        arrow.lineTo(o + QPointF(8.5, 14.5));
        arrow.lineTo(o + QPointF(15, 14.5));
        arrow.closeSubpath();
        p.setPen(QPen(Qt::black, 1.4));
        p.setBrush(Qt::white);
        p.drawPath(arrow);
    }
    if (!m_caption.isEmpty()) {
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 1.9);
        f.setBold(true);
        p.setFont(f);
        const QFontMetricsF fm(f);
        const qreal w = std::min(qreal(width()) - 40, fm.horizontalAdvance(m_caption) + 48);
        const QRectF box((width() - w) / 2, height() - fm.height() * 2.4 - 70, w, fm.height() * 2.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 30, 50, 200));
        p.drawRoundedRect(box, 10, 10);
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, m_caption);
    }
}

void GLView::touched() {
    update();
    emit changed();
}

// ------------------------------------------------------------------ mouse

void GLView::keyReleaseEvent(QKeyEvent* e) {
    if (m_playback) return;  // a command log is playing
    if (e->key() == Qt::Key_Control && !e->isAutoRepeat() && m_ctrlAlone) {
        m_ctrlAlone = false;
        m_view.keyPress(Key::Control);
        touched();
        return;
    }
    if (e->key() == Qt::Key_Shift && !e->isAutoRepeat() && m_shiftAlone) {
        m_shiftAlone = false;
        m_view.keyPress(Key::Shift);
        touched();
        return;
    }
    QOpenGLWidget::keyReleaseEvent(e);
}

void GLView::mousePressEvent(QMouseEvent* e) {
    if (m_playback) return;  // a command log is playing
    syncSize();
    m_ctrlAlone = false;
    m_shiftAlone = false;  // Shift+click adds to a selection: not a tap
    m_rightClick = e->button() == Qt::RightButton;
    m_rightAt = e->position().toPoint();
    const IPoint pt = ipoint(e->position());
    if (e->button() == Qt::LeftButton) {
        m_leftDown = true;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_lastDoubleMs >= 0 && now - m_lastDoubleMs <= QApplication::doubleClickInterval() &&
            (e->position().toPoint() - m_lastDoubleAt).manhattanLength() <= 6) {
            m_lastDoubleMs = -1;
            m_view.mouseTripleClick(pt, mods(e->modifiers()));
            touched();
            return;
        }
        m_lastDoubleMs = -1;
        m_view.mouseDown(pt, mods(e->modifiers()));
    } else if (e->button() == Qt::MiddleButton || e->button() == Qt::RightButton) {
        m_navigating = true;
        m_lastNav = e->position().toPoint();
    }
    touched();
}

void GLView::mouseReleaseEvent(QMouseEvent* e) {
    if (m_playback) return;  // a command log is playing
    const IPoint pt = ipoint(e->position());
    if (e->button() == Qt::LeftButton && m_leftDown) {
        m_leftDown = false;
        m_view.mouseUp(pt, mods(e->modifiers()));
    }
    if (!(e->buttons() & (Qt::MiddleButton | Qt::RightButton))) m_navigating = false;
    if (e->button() == Qt::RightButton && m_rightClick) {  // a right click, not an orbit: the context menu
        m_rightClick = false;
        emit contextMenuWanted(e->position().toPoint(), e->globalPosition().toPoint());
    }
    touched();
}

// Qt replaces the second press of a double-click with this event (a release still follows).
void GLView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (m_playback) return;  // a command log is playing
    if (e->button() == Qt::LeftButton) {
        m_leftDown = true;
        m_lastDoubleMs = QDateTime::currentMSecsSinceEpoch();
        m_lastDoubleAt = e->position().toPoint();
        m_view.mouseDoubleClick(ipoint(e->position()), mods(e->modifiers()));
    } else if (e->button() == Qt::MiddleButton || e->button() == Qt::RightButton) {
        m_navigating = true;
        m_lastNav = e->position().toPoint();
    }
    touched();
}

void GLView::mouseMoveEvent(QMouseEvent* e) {
    if (m_playback) return;  // a command log is playing
    const IPoint pt = ipoint(e->position());
    if (m_navigating && (e->buttons() & (Qt::MiddleButton | Qt::RightButton))) {
        const QPoint now = e->position().toPoint(), d = now - m_lastNav;
        if ((now - m_rightAt).manhattanLength() > 3) m_rightClick = false;  // dragged: it was an orbit
        m_lastNav = now;
        if (d.isNull()) return;
        if (e->modifiers() & Qt::ShiftModifier) m_view.pan(pt, d.x(), d.y());
        else m_view.orbit(pt, d.x(), d.y());
    } else {
        m_view.mouseMove(pt, mods(e->modifiers()));
    }
    update();  // hover only: no need to refresh the window's title and menus
}

void GLView::wheelEvent(QWheelEvent* e) {
    if (m_playback) return;
    const int dy = e->angleDelta().y();
    if (dy != 0) m_view.wheel(ipoint(e->position()), float(dy));
    update();
    e->accept();
}

void GLView::enterEvent(QEnterEvent* e) {
    setFocus();  // keys (tool shortcuts, typed values) go to the view as soon as the mouse is over it
    QOpenGLWidget::enterEvent(e);
}

// ------------------------------------------------------------------- keys
// Shortcuts with Ctrl are QActions in the menus. Everything else is handled here, in the same order as before:
// typed numbers go to the value box first, then Esc, then one-key tool shortcuts and the keys tools read.

void GLView::keyPressEvent(QKeyEvent* e) {
    if (m_playback) {  // a command log is playing: only Esc (stop) counts
        if (e->key() == Qt::Key_Escape) emit stopPlaybackWanted();
        return;
    }
    const Qt::KeyboardModifiers m = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    const int k = e->key();
    if (k == Qt::Key_Control) {  // only a Ctrl tap on its own (not Ctrl+Z ...) reaches the tool, on release
        if (!e->isAutoRepeat()) m_ctrlAlone = true;
        return;
    }
    m_ctrlAlone = false;
    // Shift counts only when tapped on its own, on release: Shift held to type " or a capital letter into the value
    // box (5'6") must not turn copy mode or a direction lock on and off.
    if (k == Qt::Key_Shift) {
        if (!e->isAutoRepeat()) m_shiftAlone = true;
        return;
    }
    m_shiftAlone = false;
    if (m & (Qt::ControlModifier | Qt::AltModifier)) {
        QOpenGLWidget::keyPressEvent(e);
        return;
    }

    if (k == Qt::Key_Escape) {
        if (!e->isAutoRepeat()) m_view.cancelCurrent();
        touched();
        return;
    }

    // Value box: digits (and unit letters once a number is started), Backspace, Enter.
    if (m_view.valueActive()) {
        if (k == Qt::Key_Backspace) {
            m_view.valueBackspace();
            touched();
            return;
        }
        if (k == Qt::Key_Return || k == Qt::Key_Enter) {
            if (!e->isAutoRepeat()) m_view.valueEnter();
            touched();
            return;
        }
        const QString t = e->text();
        if (t.size() == 1 && m_view.valueChar(t.at(0).unicode())) {
            touched();
            return;
        }
    }

    if (e->isAutoRepeat()) return;  // a held key must not toggle things (axis lock, copy mode) again

    if (k == Qt::Key_G && m == Qt::NoModifier) {  // Make Group (SketchUp users often bind G to it)
        m_view.groupSelection();
    } else if (k == Qt::Key_Delete) {
        m_view.deleteSelection();
    } else if (k == Qt::Key_H && m == Qt::ShiftModifier) {  // H alone is the Pan tool, as in SketchUp
        m_view.showAllHidden();
    } else if (k == Qt::Key_Z && m == Qt::ShiftModifier) {  // Zoom Extents, as in SketchUp
        m_view.zoomExtents();
    } else {
        bool used = false;
        // While a gesture is going on, X / Y / Z lock an axis instead of switching tools (Z is also the Zoom tool).
        const bool axisKey = toolKey(k) && m_view.toolBusy();
        if (m == Qt::NoModifier && !axisKey) {
            const int code = (k >= Qt::Key_A && k <= Qt::Key_Z) || k == Qt::Key_Space || (k >= Qt::Key_0 && k <= Qt::Key_9) ? k : 0;
            if (code)
                for (const ToolInfo& t : m_view.tools().tools())
                    if (t.shortcut == code) {
                        m_view.setTool(t.id);
                        used = true;
                    }
        }
        if (const int tk = toolKey(k)) {
            m_view.keyPress(tk);
            used = true;
        }
        if (!used) {
            QOpenGLWidget::keyPressEvent(e);
            return;
        }
    }
    touched();
}
