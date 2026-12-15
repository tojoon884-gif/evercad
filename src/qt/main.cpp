// EverCad with Qt: window, menus and dialogs from Qt Widgets, the 3D view in a QOpenGLWidget. The modeling code
// (core/, tools/, io/, render/, app/View) is shared with the GLFW + Dear ImGui build (src/main.cpp).
#include "app/Settings.h"
#include "qt/MainWindow.h"

#include <QApplication>
#include <QScreen>
#include <QTimer>
#include <QSurfaceFormat>

int main(int argc, char** argv) {
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    Settings settings;
    settings.load();
    fmt.setSamples(settings.antialias);  // anti-aliased edges (File > Settings); the driver may give fewer
    QSurfaceFormat::setDefaultFormat(fmt);  // must happen before QApplication

    QApplication app(argc, argv);
    QApplication::setApplicationName("EverCad");
    MainWindow win;
    const QStringList args = QApplication::arguments();
    if (args.size() > 2 && args[1] == "--play") win.showMaximized();  // a demo fills the screen
    else win.show();
    // --play LOG plays a command log in the window once it is up (Help > Play Command Log).
    if (args.size() > 2 && args[1] == "--play") {
        const std::string log = args[2].toStdString();
        QTimer::singleShot(1500, &win, [&win, log] { win.playLog(log); });
    } else if (args.size() > 1) {
        win.loadFile(args[1].toStdString());
    }
    // Test hook: EVERCAD_SCREENSHOT=out.png saves a picture of the window shortly after start and quits.
    const QString shot = qEnvironmentVariable("EVERCAD_SCREENSHOT");
    if (!shot.isEmpty())
        QTimer::singleShot(1500, &win, [&win, shot] {
            win.screen()->grabWindow(win.winId()).save(shot);  // what is on screen (QWidget::grab misses QPainter text over GL)
            QApplication::exit(0);
        });
    return app.exec();
}
