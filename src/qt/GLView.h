#pragma once

#include <QOpenGLWidget>
#include <QPoint>

#include <functional>
#include <string>

class QPainter;
class View;

// The 3D view as a Qt widget. Qt gives it a multisampled (anti-aliased) OpenGL 3.3 surface; View draws the scene into
// it and the 2D labels, selection box and scale bar are painted on top with QPainter (system fonts, real text
// anti-aliasing). Mouse and key events are translated into View calls; the window owns the View.
class GLView : public QOpenGLWidget {
    Q_OBJECT
public:
    GLView(View& view, QWidget* parent = nullptr);
    ~GLView() override;

    const std::string& glError() const { return m_glError; }
    // Runs `fn` with this widget's GL context current (rendering images for export/print, freeing GL objects).
    void withContext(const std::function<void()>& fn);
    // Frees the View's OpenGL objects while the context still exists. Safe to call twice.
    void releaseGL();

    // Playing a command log (File > Play Command Log): the mouse and keyboard are ignored, a pointer is drawn where the
    // log's mouse is, and an optional caption is shown at the bottom of the view.
    void setPlayback(bool on);
    bool playback() const { return m_playback; }
    void setPlaybackPointer(QPoint p, bool pressed);
    void setCaption(const QString& text);

signals:
    void changed();      // something in the model / view may have changed: refresh title, menus, value box
    void glFailed();     // initializeGL could not start the renderer (see glError())
    void glReady();      // the renderer is up (withContext works from now on)
    // A right click (not an orbit drag) at `pos` (view pixels); `global` is where the menu goes.
    void contextMenuWanted(QPoint pos, QPoint global);
    void stopPlaybackWanted();  // Esc while a command log is playing

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void enterEvent(QEnterEvent* e) override;

private:
    void syncSize();
    void paintOverlay(QPainter& p);
    void touched();  // repaint + tell the window

    View& m_view;
    std::string m_glError;
    bool m_glReady = false;
    bool m_leftDown = false;
    bool m_navigating = false;
    QPoint m_lastNav;
    bool m_ctrlAlone = false;  // Ctrl is down and no other key came with it (a lone Ctrl tap goes to the tool)
    bool m_shiftAlone = false;  // Shift pressed with no other key or click yet: a tap (copy mode, ...) on release
    bool m_rightClick = false; // right button pressed and not dragged yet (a click opens the context menu)
    QPoint m_rightAt;
    qint64 m_lastDoubleMs = -1;  // when the last double-click came (a third click right after it is a triple click)
    QPoint m_lastDoubleAt;
    bool m_playback = false;
    QPoint m_pointer{-1, -1};
    bool m_pointerDown = false;
    QString m_caption;
    void paintPlayback(QPainter& p);
};
