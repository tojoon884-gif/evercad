#include "qt/MainWindow.h"
#include "qt/StairDialog.h"

#include "app/Manual.h"
#include "app/Replay.h"
#include "app/Platform.h"
#include "core/RefImage.h"
#include "core/Units.h"
#include "io/ImageIO.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"
#include "qt/GLView.h"
#include "qt/ColorPanel.h"
#include "qt/LayersPanel.h"
#include "qt/OutlinerPanel.h"
#include "qt/LibraryPanel.h"
#include "qt/Tray.h"
#include "qt/ToolIcons.h"

#include <cstring>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QUrl>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QDockWidget>
#include <QInputDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QTextDocument>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.toStdString(); }

std::string keyName(int code) {
    if (code == 0) return "";
    if (code == Key::Space) return "Space";
    return std::string(1, char(code));
}

// Menu text with a shortcut shown in the shortcut column but not bound as a QAction shortcut: one-key shortcuts are
// read by the 3D view itself, so they do not fire while a number is typed into the value box.
QString withKeyHint(const std::string& text, const std::string& key) { return key.empty() ? qs(text) : qs(text) + "\t" + qs(key); }

QString htmlEscape(const std::string& s) { return qs(s).toHtmlEscaped().replace("\n", "<br>"); }

}  // namespace

namespace {
// File types File > Import Image offers (and that a drop onto the window imports instead of opening).
const char* kImageFilter = "Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff);;All files (*)";
bool isImageFile(const std::string& path) {
    const std::string e = textutil::extension(path);
    for (const char* x : {"png", "jpg", "jpeg", "bmp", "gif", "webp", "tif", "tiff"})
        if (e == x) return true;
    return false;
}

// The core's picture decoder (core/RefImage.h), with QImage. Pictures wider or taller than 8192 pixels are scaled
// down to that (a graphics card takes no bigger texture; the file's own bytes are still saved as they were).
bool decodeImage(const std::vector<std::uint8_t>& bytes, int& width, int& height, std::vector<std::uint8_t>& rgba) {
    QImage img = QImage::fromData(bytes.data(), int(bytes.size()));
    if (img.isNull()) return false;
    constexpr int kMax = 8192;
    if (img.width() > kMax || img.height() > kMax) img = img.scaled(kMax, kMax, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(QImage::Format_RGBA8888);
    width = img.width();
    height = img.height();
    rgba.resize(size_t(width) * size_t(height) * 4);
    for (int y = 0; y < height; ++y)
        std::memcpy(&rgba[size_t(y) * size_t(width) * 4], img.constScanLine(y), size_t(width) * 4);
    return true;
}
}  // namespace

MainWindow::MainWindow() {
    refimage::setDecoder(decodeImage);
    registerBuiltinFormats(m_formats);
    m_settings.load();
    if (const UnitInfo* info = unitById(m_settings.units)) {
        setCurrentUnit(info->unit);
        m_view.commandLog().add(std::string("unit ") + info->id);  // typed lengths depend on it
    }
    m_view.onStatus = [this](const Str& s) { setStatus(s); };
    m_view.onValueBoxChanged = [this] { refresh(); };
    m_view.onConfirm = [this](const std::string& question) {
        return QMessageBox::question(this, "EverCad", qs(question), QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) ==
               QMessageBox::Yes;
    };

    m_gl = new GLView(m_view);
    connect(m_gl, &GLView::changed, this, &MainWindow::refresh);
    connect(m_gl, &GLView::glFailed, this, [this] {
        QMessageBox::critical(this, "EverCad", "Could not start the 3D view:\n" + qs(m_gl->glError()) +
                                                      "\n\nEverCad needs OpenGL 3.3; updating the graphics driver may help.");
    });

    QWidget* central = new QWidget;
    auto* row = new QHBoxLayout(central);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    setCentralWidget(central);

    buildMenus();
    buildToolPanel();  // adds the panel to the central row
    row->addWidget(m_gl, 1);
    buildStatusBar();

    // The Library lives in a window of its own (Library menu > Open Library, F9), not in the tray.
    m_libraryWindow = new QDialog(this, Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    m_libraryWindow->setWindowTitle("Library");
    m_library = new LibraryPanel([this](const Document& part) { return partThumbnail(part); }, m_libraryWindow);
    {
        auto* lay = new QVBoxLayout(m_libraryWindow);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->addWidget(m_library);
        m_libraryWindow->resize(860, 640);
    }
    connect(m_library, &LibraryPanel::partChosen, this, &MainWindow::placePart);
    connect(m_library, &LibraryPanel::addSelectionRequested, this, &MainWindow::addSelectionToLibrary);
    connect(m_gl, &GLView::glReady, this, [this] { QTimer::singleShot(0, this, [this] { m_library->refresh(); }); });

    m_colorPanel = new ColorPanel;
    {
        const Color c = m_view.paintColor();
        m_colorPanel->setColor(QColor(c.r, c.g, c.b));
    }

    buildLayerPanels();

    // SketchUp-style tray on the right: the panels one under the other, each folded or opened by its title bar.
    // A panel the saved settings do not know yet (added in a newer version) starts open.
    m_tray = new Tray(this);
    const QStringList open = qs(m_settings.trayOpen).split('|', Qt::SkipEmptyParts);
    const QStringList known = qs(m_settings.trayKnown).split('|', Qt::SkipEmptyParts);
    auto startOpen = [&](const QString& t) { return open.contains(t) || !known.contains(t); };
    m_tray->addSection("Entity Info", m_entityInfo, /*grows=*/false, startOpen("Entity Info"));
    m_tray->addSection("Layers", m_layers, /*grows=*/false, startOpen("Layers"));
    m_tray->addSection("Outliner", m_outliner, /*grows=*/false, startOpen("Outliner"));
    m_tray->addSection("Paint Color", m_colorPanel, /*grows=*/false, startOpen("Paint Color"));
    addDockWidget(Qt::RightDockWidgetArea, m_tray);
    m_tray->setVisible(m_settings.trayShown);
    connect(m_colorPanel, &ColorPanel::colorChosen, this, [this](const QColor& c) {
        m_view.setPaintColor(Color::rgb(std::uint8_t(c.red()), std::uint8_t(c.green()), std::uint8_t(c.blue())));
        say(QString("Paint color %1").arg(c.name().toUpper()).toStdString());
        refresh();
    });
    if (QMenu* viewMenu = menuBar()->findChild<QMenu*>("viewMenu")) {
        viewMenu->addSeparator();
        QAction* tray = m_tray->toggleViewAction();
        tray->setText("Default &Tray");
        tray->setShortcut(QKeySequence("F7"));
        viewMenu->addAction(tray);
        for (const auto& [title, key] : {std::pair<QString, const char*>{"Entity Info", "F5"}, {"Layers", "F6"}, {"Outliner", "F4"}, {"Paint Color", "F8"}}) {
            QAction* a = viewMenu->addAction(title == "Entity Info" || title == "Outliner" ? title : title + " Panel");
            a->setShortcut(QKeySequence(key));
            const QString t = title;
            connect(a, &QAction::triggered, this, [this, t] {  // open it (showing the tray), or fold it if it is open
                if (m_tray->isVisible() && m_tray->isOpen(t)) m_tray->setOpen(t, false);
                else m_tray->reveal(t);
            });
        }
    }

    if (m_view.tools().find("select")) m_view.setTool("select");
    else if (!m_view.tools().tools().empty()) m_view.setTool(m_view.tools().tools().front().id);

    setAcceptDrops(true);
    // 1280 x 800, but never more than the screen's free area (taskbar excluded), centered on it.
    if (const QScreen* scr = screen()) {
        const QRect avail = scr->availableGeometry();
        const QSize size(std::min(1280, avail.width() * 9 / 10), std::min(800, avail.height() * 9 / 10));
        resize(size);
        move(avail.center() - QPoint(size.width() / 2, size.height() / 2));
    } else {
        resize(1280, 800);
    }
    refresh();

    // Keeps the command log window current while it is open.
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        if (!m_logDialog || !m_logDialog->isVisible() || m_logRevision == m_view.commandLog().revision()) return;
        m_logRevision = m_view.commandLog().revision();
        m_logText->setPlainText(qs(m_view.commandLog().tail(3000)));
        m_logText->moveCursor(QTextCursor::End);
    });
    timer->start(300);
}

MainWindow::~MainWindow() { releaseGL(); }

void MainWindow::releaseGL() {
    if (!m_gl) return;
    if (m_thumbView) m_gl->withContext([this] { m_thumbView->releaseGL(); });
    m_thumbView.reset();
    m_gl->releaseGL();
}

// ------------------------------------------------------------------ layers

void MainWindow::buildLayerPanels() {
    m_layers = new LayersPanel;
    m_entityInfo = new EntityInfoPanel;
    m_outliner = new OutlinerPanel;
    connect(m_gl, &GLView::contextMenuWanted, this, &MainWindow::showContextMenu);
    // The panels' own signals come from inside their item views; the work (which rebuilds those views) runs after.
    auto later = [this](auto fn) { QTimer::singleShot(0, this, fn); };
    connect(m_layers, &LayersPanel::addRequested, this, [this, later] {
        later([this] {
            const int id = m_view.addLayer();
            refresh();
            m_layers->sync(m_view.document(), true);
            m_layers->editName(id);
        });
    });
    connect(m_layers, &LayersPanel::deleteRequested, this, [this, later](int id) {
        later([this, id] {
            const Layer* l = m_view.document().layer(id);
            if (!l) return;
            const int used = m_view.document().layerUseCount(id);
            if (used > 0 &&
                QMessageBox::question(this, "Delete Layer",
                                      QString("Delete layer \"%1\"?\n\nIts %2 group(s) move to Layer 0; nothing is deleted from the model.")
                                          .arg(qs(l->name))
                                          .arg(used)) != QMessageBox::Yes)
                return;
            m_view.deleteLayer(id);
            refresh();
        });
    });
    connect(m_layers, &LayersPanel::renameRequested, this, [this, later](int id, const QString& name) {
        later([this, id, name] {
            m_view.renameLayer(id, ss(name));
            refresh();
            m_layers->sync(m_view.document(), true);  // shows the old name again if the new one was refused
        });
    });
    connect(m_layers, &LayersPanel::visibilityRequested, this, [this, later](int id, bool visible) {
        later([this, id, visible] {
            m_view.setLayerVisible(id, visible);
            refresh();
        });
    });
    connect(m_entityInfo, &EntityInfoPanel::layerChosen, this, [this, later](int id) {
        later([this, id] {
            m_view.setSelectionLayer(id);
            refresh();
            m_gl->setFocus();
        });
    });
    connect(m_entityInfo, &EntityInfoPanel::nameChanged, this, [this, later](int group, const QString& name) {
        later([this, group, name] {
            m_view.setGroupName(group, ss(name));
            refresh();
        });
    });
    connect(m_outliner, &OutlinerPanel::groupClicked, this, [this, later](int group) {
        later([this, group] {
            m_view.selectGroupInOutliner(group);
            refresh();
        });
    });
    connect(m_outliner, &OutlinerPanel::groupDoubleClicked, this, [this, later](int group) {
        later([this, group] {
            m_view.editGroup(group);
            refresh();
            m_gl->setFocus();
        });
    });
    connect(m_entityInfo, &EntityInfoPanel::groupRequested, this, [this, later] {
        later([this] {
            m_view.groupSelection();
            refresh();
            m_gl->setFocus();
        });
    });
}

// ------------------------------------------------------------------ right-click menu

void MainWindow::showContextMenu(QPoint pos, QPoint global) {
    const IPoint pt(pos.x(), pos.y());
    Document& doc = m_view.document();
    // Like SketchUp, right-clicking a group that is not selected selects it first.
    const int under = m_view.groupAt(pt);
    if (under >= 0) {
        const std::vector<int> sel = doc.selectedGroups();
        if (std::find(sel.begin(), sel.end(), under) == sel.end()) m_view.selectGroupInOutliner(under);
        refresh();
    }
    const std::vector<int> groups = doc.selectedGroups();
    const bool any = doc.hasSelection();
    bool locked = false, unlocked = false;
    for (int g : groups) (doc.groupLockedFlag(g) ? locked : unlocked) = true;
    Vec3 center;
    const bool circle = m_view.centerAt(pt, center);

    QMenu menu(this);
    auto item = [&](const QString& text, bool enabled, std::function<void()> fn) {
        QAction* a = menu.addAction(text);
        a->setEnabled(enabled);
        connect(a, &QAction::triggered, this, [this, fn] {
            fn();
            refresh();
            m_gl->setFocus();
        });
    };
    if (under >= 0) item("Edit Group", !doc.isLocked(under), [this, pt] { m_view.editGroupAt(pt); });
    if (doc.context() >= 0) item("Close Group", true, [this] { m_view.closeGroup(); });
    if (any) item("Make Group", true, [this] { m_view.groupSelection(); });
    if (unlocked) item("Explode", true, [this] { m_view.ungroupSelection(); });
    if (unlocked) item("Lock", true, [this] { m_view.lockSelection(true); });
    if (locked) item("Unlock", true, [this] { m_view.lockSelection(false); });
    if (any) {
        QMenu* flip = menu.addMenu("Flip Along");  // SketchUp's mirror: in place, across the selection's middle
        const char* axes[] = {"Red Direction", "Green Direction", "Blue Direction"};
        for (int axis = 0; axis < 3; ++axis)
            connect(flip->addAction(axes[axis]), &QAction::triggered, this, [this, axis] {
                m_view.flipSelection(axis);
                refresh();
                m_gl->setFocus();
            });
    }
    if (!groups.empty()) {
        QAction* a = menu.addAction("See Through");  // half transparent; a check mark while every selected group is
        a->setCheckable(true);
        a->setChecked(doc.selectionAllSeeThrough());
        const bool on = !doc.selectionAllSeeThrough();
        connect(a, &QAction::triggered, this, [this, on] {
            m_view.seeThroughSelection(on);
            refresh();
            m_gl->setFocus();
        });
    }
    if (any) item("Hide", true, [this] { m_view.hideSelection(); });
    if (!menu.isEmpty()) menu.addSeparator();
    if (any) {
        item("Cut", !locked, [this] { m_view.cutSelection(); });
        item("Copy", true, [this] { m_view.copySelection(); });
    }
    if (m_view.hasClipboard()) {
        item("Paste", true, [this] { m_view.paste(); });
        item("Paste in Place", true, [this] { m_view.pasteInPlace(); });
    }
    if (circle) {
        menu.addSeparator();
        item("Find Center", true, [this, pt] { m_view.findCenter(pt); });
    }
    if (any) {
        menu.addSeparator();
        item("Entity Info", true, [this] { m_tray->reveal("Entity Info"); });
    }
    if (menu.isEmpty()) return;
    menu.exec(global);
}

// ------------------------------------------------------------------ library

QImage MainWindow::partThumbnail(const Document& part) {
    constexpr int px = 224;  // twice the icon size, for sharp icons on HiDPI screens
    std::vector<std::uint8_t> rgba;
    m_gl->withContext([&] {
        if (!m_thumbView) {
            m_thumbView = std::make_unique<View>();
            if (!m_thumbView->initGL()) return;
            m_thumbView->setGridVisible(false);
            m_thumbView->setAxesVisible(false);
            m_thumbView->setSize(px, px, 1.f);
        }
        m_thumbView->replaceDocument(part);
        m_thumbView->setStandardView(Camera::StdView::Iso);
        m_thumbView->zoomExtents();
        rgba = m_thumbView->renderToImage(px, px);
    });
    if (rgba.size() != size_t(px) * px * 4) return QImage();
    return QImage(rgba.data(), px, px, px * 4, QImage::Format_RGBA8888).copy();
}

void MainWindow::placePart(const QString& path) {
    Document part;
    std::string err;
    if (!EvcFormat().importFile(ss(path), part, err)) {
        message("Library", "Could not read the part:\n" + err);
        return;
    }
    m_view.startPlacing(std::move(part), textutil::pathFromUtf8(ss(path)).stem().u8string(), ss(path));
    refresh();
    activateWindow();  // the click came from the Library window: hand the keys (arrows, Esc) to the 3D view
    m_gl->setFocus();
}

void MainWindow::showLibrary(const QString& category) {
    if (!m_libraryWindow->isVisible()) {
        // First time: next to the right edge of the main window.
        static bool placed = false;
        if (!placed) {
            placed = true;
            const QRect g = geometry();
            m_libraryWindow->move(std::max(g.left(), g.right() - m_libraryWindow->width() - 40), g.top() + 90);
        }
        m_library->refresh();
    }
    if (!category.isEmpty()) m_library->setCategory(category);
    m_libraryWindow->show();
    m_libraryWindow->raise();
    m_libraryWindow->activateWindow();
}

void MainWindow::addSelectionToLibrary() {
    Vec3 lo, hi;
    if (!m_view.document().selectionBounds(lo, hi)) {
        message("Add to Library", "Select what should become a library part first (Select tool; a click selects a whole group).", false);
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle("Add Selection to Library");
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit;
    name->setPlaceholderText("e.g. Island 72 in");
    auto* cat = new QComboBox;
    cat->setEditable(true);
    for (const std::string& c : m_library->categories()) cat->addItem(qs(c));
    cat->setCurrentText("My parts");
    form->addRow("Name:", name);
    form->addRow("Category:", cat);
    auto* note = new QLabel("The part is saved in your own library folder. When placed, the corner at the left (lowest x), "
                            "back (highest y), bottom of the selection goes where you click.");
    note->setWordWrap(true);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;

    auto clean = [](QString s) {
        static const QString bad = "/\\:*?\"<>|";
        for (QChar& c : s)
            if (bad.contains(c) || c < QChar(32)) c = '_';
        return s.trimmed();
    };
    const QString n = clean(name->text()), c = clean(cat->currentText());
    if (n.isEmpty() || c.isEmpty()) {
        message("Add to Library", "Please give the part a name and a category.");
        return;
    }
    const fs::path dir = textutil::pathFromUtf8(LibraryPanel::userRoot()) / textutil::pathFromUtf8(ss(c));
    const fs::path file = dir / textutil::pathFromUtf8(ss(n) + ".evc");
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (fs::exists(file, ec) &&
        QMessageBox::question(this, "Add to Library", QString("A part called \"%1\" exists in %2. Replace it?").arg(n, c)) != QMessageBox::Yes)
        return;
    const Vec3 origin(lo.x(), hi.y(), std::min(0.f, lo.z()));
    std::string err;
    if (!EvcFormat().exportFile(file.u8string(), m_view.document().copySelection(Vec3(0, 0, 0) - origin), err)) {
        message("Add to Library", err);
        return;
    }
    m_library->refresh();
    say("Saved library part " + file.u8string());
}

// ------------------------------------------------------------------ layout

void MainWindow::buildMenus() {
    auto add = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto fn) {
        QAction* a = menu->addAction(text);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::triggered, this, [this, fn] {
            fn();
            refresh();
        });
        return a;
    };

    QMenu* file = menuBar()->addMenu("&File");
    add(file, "&New", QKeySequence::New, [this] { if (maybeSave()) newDocument(); });
    add(file, "&Open...", QKeySequence::Open, [this] { if (maybeSave()) openFile(); });
    add(file, "&Import Image...", {}, [this] { importImageDialog(); });
    add(file, "&Save", QKeySequence::Save, [this] { save(false); });
    add(file, "Save &As...", QKeySequence("Ctrl+Shift+S"), [this] { save(true); });
    add(file, "&Export...", QKeySequence("Ctrl+Shift+E"), [this] { exportModel(); });
    add(file, "Export &PNG...", {}, [this] { exportPng(); });
    file->addSeparator();
    add(file, "&Print...", QKeySequence::Print, [this] { printView(); });
    add(file, "Save as P&DF...", {}, [this] { saveAsPdf(); });
    file->addSeparator();
    add(file, "Se&ttings...", QKeySequence("Ctrl+,"), [this] { showSettings(); });
    file->addSeparator();
    add(file, "&Quit", QKeySequence("Ctrl+Q"), [this] { close(); });

    // Tools are listed in the menu they name; "Edit" gets them after Undo/Redo.
    std::vector<std::string> menuNames;
    for (const ToolInfo& t : m_view.tools().tools())
        if (!t.menu.empty() && t.menu != "Edit" && std::find(menuNames.begin(), menuNames.end(), t.menu) == menuNames.end())
            menuNames.push_back(t.menu);
    auto* toolGroup = new QActionGroup(this);
    auto toolItems = [&](QMenu* menu, const std::string& menuName) {
        for (const ToolInfo& t : m_view.tools().tools()) {
            if (t.menu != menuName) continue;
            QAction* a = menu->addAction(withKeyHint(t.name, keyName(t.shortcut)));
            a->setIcon(toolIcon(qs(t.id)));
            a->setCheckable(true);
            toolGroup->addAction(a);
            const std::string id = t.id;
            connect(a, &QAction::triggered, this, [this, id] {
                m_view.setTool(id);
                refresh();
                m_gl->setFocus();
            });
            m_toolActions[id] = a;
        }
    };

    QMenu* edit = menuBar()->addMenu("&Edit");
    m_undoAction = add(edit, "&Undo", QKeySequence::Undo, [this] { m_view.undo(); });
    m_redoAction = add(edit, "&Redo", QKeySequence("Ctrl+Y"), [this] { m_view.redo(); });
    edit->addSeparator();
    // Clipboard shortcuts only while the 3D view has the focus, so text boxes keep their own Ctrl+C / Ctrl+V.
    auto viewOnly = [this](QAction* a) {
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        m_gl->addAction(a);
        return a;
    };
    viewOnly(add(edit, "Cu&t", QKeySequence::Cut, [this] { m_view.cutSelection(); }));
    viewOnly(add(edit, "&Copy", QKeySequence::Copy, [this] { m_view.copySelection(); }));
    viewOnly(add(edit, "&Paste", QKeySequence::Paste, [this] { m_view.paste(); m_gl->setFocus(); }));
    viewOnly(add(edit, "Paste in Pla&ce", QKeySequence("Ctrl+Shift+V"), [this] { m_view.pasteInPlace(); }));
    auto* redo2 = new QAction(this);  // Ctrl+Shift+Z also redoes
    redo2->setShortcut(QKeySequence("Ctrl+Shift+Z"));
    connect(redo2, &QAction::triggered, this, [this] { m_view.redo(); refresh(); });
    addAction(redo2);
    edit->addSeparator();
    toolItems(edit, "Edit");
    edit->addSeparator();
    add(edit, "&Group", QKeySequence("Ctrl+G"), [this] { m_view.groupSelection(); });
    add(edit, "U&ngroup (Explode)", QKeySequence("Ctrl+Shift+G"), [this] { m_view.ungroupSelection(); });
    add(edit, "&Edit Group", {}, [this] {
        const std::vector<int> g = m_view.document().selectedGroups();
        if (g.size() == 1) m_view.editGroup(g[0]);
        else say("Edit Group: select one group (or double-click it)");
    });
    add(edit, "Close Grou&p\tEsc", {}, [this] { m_view.closeGroup(); });
    add(edit, "&Lock", {}, [this] { m_view.lockSelection(true); });
    add(edit, "Unloc&k", {}, [this] { m_view.lockSelection(false); });
    add(edit, "See &Through", {}, [this] { m_view.seeThroughSelection(!m_view.document().selectionAllSeeThrough()); });
    {
        QMenu* flip = edit->addMenu("&Flip Along");
        add(flip, "&Red Direction", {}, [this] { m_view.flipSelection(0); });
        add(flip, "&Green Direction", {}, [this] { m_view.flipSelection(1); });
        add(flip, "&Blue Direction", {}, [this] { m_view.flipSelection(2); });
    }
    add(edit, "&Delete\tDel", {}, [this] { m_view.deleteSelection(); });
    add(edit, "&Hide", {}, [this] { m_view.hideSelection(); });
    add(edit, "Unhide A&ll\tShift+H", {}, [this] { m_view.showAllHidden(); });
    add(edit, "Select &All", QKeySequence("Ctrl+A"), [this] { m_view.selectAll(); });
    add(edit, "Delete All G&uides", {}, [this] { m_view.deleteAllGuides(); });
    add(edit, "Select N&one", QKeySequence("Ctrl+Shift+A"), [this] { m_view.selectNone(); });

    for (const std::string& name : menuNames) {
        QMenu* menu = menuBar()->addMenu(qs(name));
        toolItems(menu, name);
        if (name == "Tools") {
            menu->addSeparator();
            add(menu, "Stair &Design...", {}, [this] { showStairDesign(); });
        }
    }

    QMenu* view = menuBar()->addMenu("&View");
    view->setObjectName("viewMenu");
    add(view, "&Zoom Extents\tShift+Z", QKeySequence("Ctrl+0"), [this] { m_view.zoomExtents(); });
    QMenu* stdMenu = view->addMenu("&Standard Views");
    struct Std { const char* name; const char* key; Camera::StdView v; };
    const Std views[] = {{"&Top", "Ctrl+1", Camera::StdView::Top},     {"&Bottom", "Ctrl+2", Camera::StdView::Bottom},
                         {"&Front", "Ctrl+3", Camera::StdView::Front}, {"B&ack", "Ctrl+4", Camera::StdView::Back},
                         {"&Left", "Ctrl+5", Camera::StdView::Left},   {"&Right", "Ctrl+6", Camera::StdView::Right},
                         {"&Iso", "Ctrl+7", Camera::StdView::Iso}};
    for (const Std& s : views) {
        const Camera::StdView v = s.v;
        add(stdMenu, s.name, QKeySequence(s.key), [this, v] { m_view.setStandardView(v); });
    }
    m_gridAction = add(view, "Show &Grid", QKeySequence("Ctrl+Shift+D"), [this] { m_view.setGridVisible(m_gridAction->isChecked()); });
    m_gridAction->setCheckable(true);
    m_gridAction->setChecked(m_view.gridVisible());
    m_parallelAction = add(view, "&Parallel Projection", QKeySequence("Ctrl+Shift+P"), [this] {
        m_view.setParallelProjection(m_parallelAction->isChecked());
        say(m_parallelAction->isChecked() ? "Parallel projection" : "Perspective projection");
    });
    m_parallelAction->setCheckable(true);
    view->addSeparator();

    // Surface transparency: a slider right in the menu.
    auto* sliderBox = new QWidget;
    auto* sl = new QVBoxLayout(sliderBox);
    sl->setContentsMargins(28, 4, 12, 4);
    auto* sliderLabel = new QLabel("Surface transparency: 0%");
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 90);
    slider->setMinimumWidth(200);
    sl->addWidget(sliderLabel);
    sl->addWidget(slider);
    auto* sliderAction = new QWidgetAction(this);
    sliderAction->setDefaultWidget(sliderBox);
    view->addAction(sliderAction);
    connect(slider, &QSlider::valueChanged, this, [this, sliderLabel](int v) {
        sliderLabel->setText(QString("Surface transparency: %1%").arg(v));
        setTransparency(v);
    });
    add(view, "&Opaque Surfaces", {}, [slider] { slider->setValue(0); });

    // Library: opens the Library window, on one category or on its search box.
    QMenu* lib = menuBar()->addMenu("&Library");
    add(lib, "&Open Library...", QKeySequence("F9"), [this] {
        if (m_libraryWindow->isVisible() && m_libraryWindow->isActiveWindow()) m_libraryWindow->hide();
        else showLibrary();
    });
    add(lib, "&Search Parts...", QKeySequence("Ctrl+L"), [this] {
        showLibrary();
        m_library->focusSearch();
    });
    QMenu* cats = lib->addMenu("&Categories");
    connect(cats, &QMenu::aboutToShow, this, [this, cats] {  // the folders can change, so list them each time
        cats->clear();
        const std::vector<std::string> names = m_library->categories();
        if (names.empty()) cats->addAction("(no library parts found)")->setEnabled(false);
        for (const std::string& n : names) {
            const QString name = qs(n);
            connect(cats->addAction(name), &QAction::triggered, this, [this, name] { showLibrary(name); });
        }
    });
    lib->addSeparator();
    add(lib, "&Add Selection to Library...", {}, [this] { addSelectionToLibrary(); });
    add(lib, "Open &My Library Folder", {}, [] {
        std::error_code ec;
        std::filesystem::create_directories(textutil::pathFromUtf8(LibraryPanel::userRoot()), ec);
        QDesktopServices::openUrl(QUrl::fromLocalFile(qs(LibraryPanel::userRoot())));
    });

    QMenu* help = menuBar()->addMenu("&Help");
    add(help, "User &Manual", QKeySequence("F1"), [this] { showManual(); });
    // Command Log and Play Command Log are tools for problem reports: shown only when turned on in File > Settings.
    m_logAction = add(help, "&Command Log", QKeySequence("F12"), [this] {
        if (m_logDialog && m_logDialog->isVisible()) m_logDialog->hide();
        else showCommandLog();
    });
    m_playLogAction = add(help, "&Play Command Log...", {}, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Play Command Log", QString::fromStdString(browseDir()),
                                                          "Command logs (*.log *.txt);;All files (*)");
        if (!path.isEmpty()) playLog(path.toStdString());
    });
    applyLogMenu();
    help->addSeparator();
    add(help, "&About EverCad", {}, [this] {
        QMessageBox::about(this, "About EverCad",
                           "<b>EverCad</b><br>A small SketchUp-style 3D modeler for Linux and Windows.<br>"
                           "C++17, OpenGL 3.3 and Qt " QT_VERSION_STR ".<br><br>Help &gt; User Manual (F1) explains every tool.");
    });
}

void MainWindow::buildToolPanel() {
    // SketchUp-style tool palette: icon buttons in two columns, grouped, each with a tooltip naming the tool and its
    // key. The icons are drawn in code (qt/ToolIcons.cpp).
    auto* panel = new QFrame;
    panel->setObjectName("toolPanel");
    panel->setFrameShape(QFrame::StyledPanel);
    auto* col = new QVBoxLayout(panel);
    col->setContentsMargins(4, 4, 4, 4);
    col->setSpacing(4);

    const int iconPx = 26, buttonPx = 36;
    auto makeButton = [&](const QString& iconId, const QString& text, const QString& tip) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);  // keys must keep going to the 3D view
        const QIcon icon = toolIcon(iconId);
        if (!icon.isNull()) {
            b->setIcon(icon);
            b->setIconSize(QSize(iconPx, iconPx));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setFixedSize(buttonPx, buttonPx);
        } else {  // a tool added later without an icon: its name, across both columns
            b->setToolButtonStyle(Qt::ToolButtonTextOnly);
            b->setFixedHeight(buttonPx);
        }
        b->setAutoRaise(true);
        return b;
    };
    // A tool button (checkable, shows the active tool); nullptr if the registry has no such tool.
    auto toolButton = [&](const std::string& id) -> QToolButton* {
        const ToolInfo* t = m_view.tools().find(id);
        if (!t) return nullptr;
        const std::string k = keyName(t->shortcut);
        auto* b = makeButton(qs(id), qs(t->name), k.empty() ? qs(t->name) : QString("%1 (%2)").arg(qs(t->name), qs(k)));
        b->setCheckable(true);
        connect(b, &QToolButton::clicked, this, [this, id] {
            m_view.setTool(id);
            refresh();
            m_gl->setFocus();
        });
        m_toolButtons[id] = b;
        return b;
    };
    // A one-shot command button (Group, Hide, ...).
    auto commandButton = [&](const QString& iconId, const QString& text, const QString& tip, std::function<void()> fn) {
        auto* b = makeButton(iconId, text, tip);
        connect(b, &QToolButton::clicked, this, [this, fn] {
            fn();
            refresh();
            m_gl->setFocus();
        });
        return b;
    };
    // A titled group of buttons, two per row.
    struct Grid {
        QGridLayout* g;
        int n = 0;
    };
    auto group = [&](const QString& title) {
        auto* box = new QGroupBox(title);
        auto* g = new QGridLayout(box);
        g->setContentsMargins(2, 2, 2, 2);
        g->setSpacing(1);
        col->addWidget(box);
        return Grid{g};
    };
    auto add = [](Grid& grid, QWidget* w) {
        if (!w) return;
        if (static_cast<QToolButton*>(w)->toolButtonStyle() == Qt::ToolButtonTextOnly) {  // no icon: a full row
            if (grid.n % 2) ++grid.n;
            grid.g->addWidget(w, grid.n / 2, 0, 1, 2);
            grid.n += 2;
            return;
        }
        grid.g->addWidget(w, grid.n / 2, grid.n % 2);
        ++grid.n;
    };
    std::vector<std::string> placed;
    auto tool = [&](Grid& grid, const std::string& id) {
        add(grid, toolButton(id));
        placed.push_back(id);
    };

    Grid principal = group("Principal");
    for (const char* id : {"select", "eraser", "paint"}) tool(principal, id);
    m_colorButton = new QToolButton;
    m_colorButton->setToolTip("Paint color (used by the Paint tool): opens the Paint Color panel (F8)");
    m_colorButton->setFocusPolicy(Qt::NoFocus);
    m_colorButton->setFixedSize(buttonPx - 8, buttonPx - 8);
    connect(m_colorButton, &QToolButton::clicked, this, [this] { chooseColor(); });
    principal.g->addWidget(m_colorButton, principal.n / 2, principal.n % 2, Qt::AlignCenter);
    ++principal.n;

    Grid draw = group("Draw");
    for (const char* id : {"line", "arc", "rectangle", "circle"}) tool(draw, id);

    Grid runs = group("Pipe && Duct");  // && shows one & in a group box title
    for (const char* id : {"pipe", "duct"}) tool(runs, id);

    Grid edit = group("Edit");
    for (const char* id : {"move", "pushpull", "rotate", "followme", "scale", "offset"}) tool(edit, id);

    Grid objects = group("Objects");
    add(objects, commandButton("group", "Group", "Make Group: the selection becomes one object (G, Ctrl+G)", [this] { m_view.groupSelection(); }));
    add(objects, commandButton("ungroup", "Ungroup", "Explode: ungroup one level (Ctrl+Shift+G)", [this] { m_view.ungroupSelection(); }));
    add(objects, commandButton("hide", "Hide", "Hide the selection", [this] { m_view.hideSelection(); }));
    add(objects, commandButton("unhide", "Unhide All", "Show everything hidden (Shift+H)", [this] { m_view.showAllHidden(); }));

    Grid camera = group("Camera");
    for (const char* id : {"orbit", "pan", "zoom"}) tool(camera, id);
    add(camera, commandButton("extents", "Zoom Extents", "Zoom Extents: fit the whole model in the view (Shift+Z)", [this] { m_view.zoomExtents(); }));

    // Every other tool (Tape Measure, and any added later) goes under "Construction".
    Grid other{nullptr};
    for (const ToolInfo& t : m_view.tools().tools()) {
        if (std::find(placed.begin(), placed.end(), t.id) != placed.end()) continue;
        if (!other.g) other = group("Construction");
        add(other, toolButton(t.id));
    }
    col->addStretch(1);

    panel->setFixedWidth(2 * buttonPx + 2 + 2 * 4 + 2 * 2 + 8);
    static_cast<QHBoxLayout*>(centralWidget()->layout())->addWidget(panel);
}

void MainWindow::buildStatusBar() {
    m_statusLabel = new QLabel;
    m_statusLabel->setMinimumWidth(50);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // long text is cut, not widening the window
    m_valueLabel = new QLabel("Value:");
    m_valueBox = new QLabel;
    m_valueBox->setTextFormat(Qt::RichText);  // always: escaped text alone would be shown as "&quot;" otherwise
    m_valueBox->setFrameShape(QFrame::StyledPanel);
    m_valueBox->setFrameShadow(QFrame::Sunken);
    m_valueBox->setAutoFillBackground(true);
    m_valueBox->setBackgroundRole(QPalette::Base);
    m_valueBox->setMinimumWidth(fontMetrics().horizontalAdvance("M") * 13);
    m_valueBox->setContentsMargins(4, 1, 4, 1);
    m_valueBox->setToolTip("Type a number while the tool asks for one; Enter applies it, Backspace edits, Esc cancels.");
    statusBar()->addWidget(m_statusLabel, 1);
    statusBar()->addPermanentWidget(m_valueLabel);
    statusBar()->addPermanentWidget(m_valueBox);
}

void MainWindow::refresh() {
    QString title = m_currentPath.empty() ? "EverCad" : "EverCad - " + qs(textutil::fileName(m_currentPath));
    // While a log plays the title stays the same, so a screen recorder can find the window by it.
    if (m_gl && m_gl->playback()) title = "EverCad - playing";
    setWindowTitle(title + "[*]");
    setWindowModified(m_gl && m_gl->playback() ? false : isModified());

    for (auto& [id, b] : m_toolButtons) b->setChecked(id == m_view.toolId());
    for (auto& [id, a] : m_toolActions) a->setChecked(id == m_view.toolId());
    if (m_undoAction) m_undoAction->setEnabled(m_view.history().canUndo());
    if (m_redoAction) m_redoAction->setEnabled(m_view.history().canRedo());

    const Color c = m_view.paintColor();
    if (m_colorButton)
        m_colorButton->setStyleSheet(QString("QToolButton { background: rgb(%1,%2,%3); border: 1px solid #777; border-radius: 3px; }")
                                         .arg(c.r).arg(c.g).arg(c.b));

    const bool active = m_view.valueActive();
    m_valueLabel->setText(qs(active ? m_view.valueLabel() : std::string("Value")) + ":");
    m_valueLabel->setEnabled(active);
    m_valueBox->setEnabled(active);
    if (m_view.valueText().empty()) {
        const char* placeholder = m_view.valueLabel() == "Size" ? "type a size, e.g. 20x20" : "type a number";
        m_valueBox->setText(active ? QString("<span style='color:gray'>%1</span>").arg(placeholder) : "");
    } else {
        m_valueBox->setText(qs(m_view.valueText()).toHtmlEscaped() + "|");
    }
    if (m_entityInfo) m_entityInfo->sync(m_view.document());
    if (m_outliner) m_outliner->sync(m_view.document());
    if (m_layers && m_layersState != m_view.history().stateId()) {  // every layer change is an undo step
        m_layersState = m_view.history().stateId();
        m_layers->sync(m_view.document());
    }
    m_gl->update();
}

void MainWindow::setStatus(const std::string& s) {
    m_status = s;
    if (!m_statusLabel) return;
    m_statusLabel->setText(qs(s));
    m_statusLabel->setToolTip(qs(s));
}

void MainWindow::say(const std::string& s) { setStatus(s); }

void MainWindow::message(const std::string& title, const std::string& text, bool error) {
    if (error) QMessageBox::warning(this, qs(title), qs(text));
    else QMessageBox::information(this, qs(title), qs(text));
}

// ------------------------------------------------------------------- files

std::string MainWindow::browseDir() const { return m_settings.lastDir.empty() ? platform::homeDir() : m_settings.lastDir; }

void MainWindow::rememberDir(const std::string& path) {
    m_settings.lastDir = textutil::pathFromUtf8(path).parent_path().u8string();
    m_settings.save();
}

bool MainWindow::maybeSave() {
    if (!isModified()) return true;
    const QString name = m_currentPath.empty() ? "this model" : qs(textutil::fileName(m_currentPath));
    QMessageBox box(QMessageBox::Warning, "EverCad", QString("Do you want to save the changes to %1?").arg(name),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setInformativeText("If you don't save, your changes are lost.");
    box.setDefaultButton(QMessageBox::Save);
    switch (box.exec()) {
    case QMessageBox::Save: return save(false);
    case QMessageBox::Discard: return true;
    default: return false;
    }
}

void MainWindow::newDocument() {
    m_view.replaceDocument(Document());
    m_view.commandLog().add("new");
    // What a log copied from this line needs to replay the same way: the unit typed lengths use, the view's size and
    // the camera (File > New keeps the camera where it was).
    m_view.commandLog().add(std::string("unit ") + currentUnitInfo().id);
    m_view.logViewState();
    m_currentPath.clear();
    markSaved();
}

void MainWindow::loadFile(const std::string& path) {
    const FileFormat* fmt = m_formats.forPath(path, /*forImport=*/true);
    if (!fmt) {
        message("Open", "Unsupported file type: ." + textutil::extension(path));
        return;
    }
    Document doc;
    std::string error;
    if (!fmt->importFile(path, doc, error)) {
        message("Could not open file", error);
        return;
    }
    m_view.replaceDocument(std::move(doc));
    m_view.commandLog().add("load " + path);
    m_view.zoomExtents();
    // Save writes back only to EverCad files; an imported OBJ asks for a new name first.
    m_currentPath = textutil::extension(path) == "evc" ? path : std::string();
    markSaved();
    say("Opened " + path);
    refresh();
    if (m_currentPath.empty()) setWindowTitle("EverCad - " + qs(textutil::fileName(path)) + "[*]");
}

void MainWindow::importImageDialog() {
    const QString path = QFileDialog::getOpenFileName(this, "Import Image", qs(browseDir()), kImageFilter);
    if (path.isEmpty()) return;
    rememberDir(ss(path));
    importImage(ss(path));
}

bool MainWindow::importImage(const std::string& path) {
    std::vector<std::uint8_t> bytes;
    if (!textutil::readBytes(path, bytes)) {
        message("Import Image", "Could not read " + path, true);
        return false;
    }
    auto img = refimage::fromBytes(std::move(bytes), textutil::fileName(path));
    if (!img) {
        message("Import Image", "Not a picture EverCad can read: " + path, true);
        return false;
    }
    m_view.importImage(std::move(img), path);
    refresh();
    return true;
}

void MainWindow::openFile() {
    const QString path = QFileDialog::getOpenFileName(this, "Open", qs(browseDir()), qs(m_formats.openFilter()));
    if (path.isEmpty()) return;
    rememberDir(ss(path));
    loadFile(ss(path));
}

bool MainWindow::save(bool askForName) {
    if (!askForName && !m_currentPath.empty()) return saveTo(m_currentPath);
    const std::string start = (textutil::pathFromUtf8(browseDir()) / "model.evc").u8string();
    QString path = QFileDialog::getSaveFileName(this, "Save", qs(start), "EverCad model (*.evc)");
    if (path.isEmpty()) return false;
    if (!path.endsWith(".evc", Qt::CaseInsensitive)) path += ".evc";
    rememberDir(ss(path));
    return saveTo(ss(path));
}

bool MainWindow::saveTo(const std::string& path) {
    const FileFormat* fmt = m_formats.forPath(path, /*forImport=*/false);
    if (!fmt || textutil::extension(path) != "evc") {
        message("Save", "Save writes EverCad (.evc) files. Use File > Export for other formats.");
        return false;
    }
    std::string error;
    if (!fmt->exportFile(path, m_view.document(), error)) {
        message("Save failed", error);
        return false;
    }
    m_currentPath = path;
    markSaved();
    say("Saved " + path);
    refresh();
    return true;
}

void MainWindow::exportModel() {
    const std::string start = (textutil::pathFromUtf8(browseDir()) / "model.obj").u8string();
    QString selected;
    QString path = QFileDialog::getSaveFileName(this, "Export", qs(start), qs(m_formats.saveFilter()), &selected);
    if (path.isEmpty()) return;
    if (textutil::extension(ss(path)).empty()) path += ".obj";
    rememberDir(ss(path));
    const FileFormat* fmt = m_formats.forPath(ss(path), /*forImport=*/false);
    std::string error;
    if (!fmt) message("Export", "Unsupported file type: ." + textutil::extension(ss(path)));
    else if (!fmt->exportFile(ss(path), m_view.document(), error)) message("Export failed", error);
    else say("Exported " + ss(path));
}

std::vector<std::uint8_t> MainWindow::renderImage(int w, int h) {
    std::vector<std::uint8_t> px;
    m_gl->withContext([&] { px = m_view.renderToImage(w, h); });
    return px;
}

void MainWindow::exportPng() {
    const std::string start = (textutil::pathFromUtf8(browseDir()) / "view.png").u8string();
    QString path = QFileDialog::getSaveFileName(this, "Export PNG", qs(start), "PNG image (*.png)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".png", Qt::CaseInsensitive)) path += ".png";
    rememberDir(ss(path));
    const qreal ratio = std::max<qreal>(1.0, devicePixelRatioF());
    int w = int(m_view.width() * ratio), h = int(m_view.height() * ratio);
    const float k = std::min(2.f, 4096.f / float(std::max(w, h)));  // up to twice the screen size
    w = std::max(16, int(w * k));
    h = std::max(16, int(h * k));
    const std::vector<std::uint8_t> px = renderImage(w, h);
    if (px.empty()) {
        message("Export PNG", "Could not render the image (no off-screen buffer available).");
        return;
    }
    std::string error;
    if (!imageio::writePng(ss(path), w, h, px, error)) message("Export PNG failed", error);
    else say("Saved " + ss(path));
}

// The view as an image, fitted onto the printer's page with a title line.
void MainWindow::paintPage(QPrinter* printer) {
    QPainter p(printer);
    const QRectF page = p.viewport();
    const QString title = m_currentPath.empty() ? "EverCad model" : qs(textutil::fileName(m_currentPath));
    QFont f = p.font();
    f.setPointSizeF(11);
    p.setFont(f);
    const qreal lineH = QFontMetricsF(f, printer).height();
    p.drawText(QRectF(page.left(), page.top(), page.width(), lineH), Qt::AlignLeft, title);
    p.drawText(QRectF(page.left(), page.top(), page.width(), lineH), Qt::AlignRight, QDate::currentDate().toString(Qt::ISODate));
    const QRectF area(page.left(), page.top() + lineH * 1.6, page.width(), page.height() - lineH * 1.6);

    const float aspect = float(m_view.width()) / float(std::max(1, m_view.height()));
    const int longSide = 2400;
    int w = aspect >= 1.f ? longSide : int(longSide * aspect);
    int h = aspect >= 1.f ? int(longSide / aspect) : longSide;
    w = std::max(16, w);
    h = std::max(16, h);
    const std::vector<std::uint8_t> px = renderImage(w, h);
    if (px.empty()) return;
    const QImage img(px.data(), w, h, w * 4, QImage::Format_RGBA8888);
    QSizeF size(w, h);
    size.scale(area.size(), Qt::KeepAspectRatio);
    const QRectF target(area.left() + (area.width() - size.width()) / 2, area.top(), size.width(), size.height());
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(target, img);
}

void MainWindow::printView() {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageOrientation(m_view.width() >= m_view.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
    QPrintPreviewDialog dlg(&printer, this);
    dlg.setWindowTitle("Print Preview");
    dlg.resize(1000, 750);
    connect(&dlg, &QPrintPreviewDialog::paintRequested, this, [this](QPrinter* pr) { paintPage(pr); });
    dlg.exec();
}

void MainWindow::saveAsPdf() {
    const std::string start = (textutil::pathFromUtf8(browseDir()) / "view.pdf").u8string();
    QString path = QFileDialog::getSaveFileName(this, "Save as PDF", qs(start), "PDF document (*.pdf)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".pdf", Qt::CaseInsensitive)) path += ".pdf";
    rememberDir(ss(path));
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setPageOrientation(m_view.width() >= m_view.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
    paintPage(&printer);
    say("Saved " + ss(path));
}

// ------------------------------------------------------------------ dialogs

// The color button opens the Paint Color panel beside the view (see ColorPanel), not a dialog over it.
void MainWindow::chooseColor() {
    m_tray->reveal("Paint Color");
}

void MainWindow::applyUnit(int unit) {
    const Unit u = Unit(unit);
    setCurrentUnit(u);
    m_view.commandLog().add(std::string("unit ") + unitInfo(u).id);
    m_settings.units = unitInfo(u).id;
    m_settings.save();
    m_view.unitsChanged();
    say(Str("Units: %1 (the model is stored in meters; only the display changes)").arg(unitInfo(u).name));
}

void MainWindow::showStairDesign() {
    switch (runStairDialog(this, m_view.stairSettings())) {
    case StairDialogResult::Place: m_view.placeStair(m_view.stairSettings().design); break;
    case StairDialogResult::Draw: m_view.setTool("stair"); break;
    case StairDialogResult::Cancel: break;
    }
    refresh();
    m_gl->setFocus();
}

void MainWindow::showSettings() {
    QDialog dlg(this);
    dlg.setWindowTitle("Settings");
    auto* form = new QFormLayout(&dlg);
    auto* units = new QComboBox;
    for (const UnitInfo& u : allUnits()) units->addItem(u.name, int(u.unit));
    units->setCurrentIndex(units->findData(int(currentUnit())));
    form->addRow("Length units:", units);
    auto* note = new QLabel("Changes how lengths are shown and how coarse snapping and the grid are.\n"
                            "Existing geometry is not changed or rescaled.");
    note->setWordWrap(true);
    form->addRow(note);
    auto* aa = new QComboBox;
    for (const auto& [label, n] : {std::pair<const char*, int>{"Off (fastest)", 0}, {"2x", 2}, {"4x (default)", 4}, {"8x (smoothest)", 8}})
        aa->addItem(label, n);
    aa->setCurrentIndex(std::max(0, aa->findData(m_settings.antialias)));
    form->addRow("Edge smoothing:", aa);
    auto* aaNote = new QLabel("Anti-aliasing of the 3D view. Lower it if drawing feels slow on a weak or old graphics card. "
                              "Takes effect the next time EverCad starts.");
    aaNote->setWordWrap(true);
    form->addRow(aaNote);
    auto* logTools = new QCheckBox("Command log tools");
    logTools->setChecked(m_settings.commandLogTools);
    form->addRow(logTools);
    auto* logNote = new QLabel("Adds Help > Command Log (F12) and Help > Play Command Log, for problem reports. "
                               "The session is recorded either way.");
    logNote->setWordWrap(true);
    form->addRow(logNote);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const int samples = aa->currentData().toInt();
    if (samples != m_settings.antialias) {
        m_settings.antialias = samples;
        m_settings.save();
        say("Edge smoothing changes when EverCad is started again");
    }
    if (logTools->isChecked() != m_settings.commandLogTools) {
        m_settings.commandLogTools = logTools->isChecked();
        m_settings.save();
        applyLogMenu();
    }
    applyUnit(units->currentData().toInt());
}

void MainWindow::applyLogMenu() {
    const bool on = m_settings.commandLogTools;
    if (m_logAction) m_logAction->setVisible(on);  // a hidden action's shortcut (F12) does not fire either
    if (m_playLogAction) m_playLogAction->setVisible(on);
    if (!on && m_logDialog) m_logDialog->hide();
}

void MainWindow::setTransparency(int percent) {
    m_transparency = percent;
    m_view.setSurfaceOpacity(1.f - float(percent) / 100.f);
    m_gl->update();
}

// The user manual (app/ManualData.cpp) as HTML in a text browser, plus the tool table from the registry.
void MainWindow::showManual() {
    if (!m_manual) {
        QString html = "<html><body style='font-size:10.5pt'>";
        bool inList = false;
        for (const ManualBlock& b : manualBlocks()) {
            if (b.kind != MB_LI && inList) {
                html += "</ul>";
                inList = false;
            }
            switch (b.kind) {
            case MB_H1: html += "<h1>" + htmlEscape(b.text) + "</h1>"; break;
            case MB_H2: html += "<h2>" + htmlEscape(b.text) + "</h2>"; break;
            case MB_P: html += "<p>" + htmlEscape(b.text) + "</p>"; break;
            case MB_LI:
                if (!inList) html += "<ul>";
                inList = true;
                html += "<li>" + htmlEscape(b.text) + "</li>";
                break;
            case MB_TABLE: {
                const QStringList rows = QString::fromUtf8(b.text).split('\n');
                html += "<table border='1' cellspacing='0' cellpadding='4' width='100%'>";
                for (int r = 0; r < rows.size(); ++r) {
                    html += "<tr>";
                    for (const QString& cell : rows[r].split('\t'))
                        html += (r == 0 ? "<th align='left' bgcolor='#e8ecf2'>" : "<td>") + cell.toHtmlEscaped() + (r == 0 ? "</th>" : "</td>");
                    html += "</tr>";
                }
                html += "</table><br>";
                break;
            }
            case MB_TOOLS: {
                Document doc;
                History history;
                ToolContext ctx{doc, history, [](const Str&) {}, Color::rgb(231, 76, 60), nullptr};
                html += "<table border='1' cellspacing='0' cellpadding='4' width='100%'><tr>"
                        "<th align='left' bgcolor='#e8ecf2'>Tool</th><th align='left' bgcolor='#e8ecf2'>Key</th>"
                        "<th align='left' bgcolor='#e8ecf2'>Where</th><th align='left' bgcolor='#e8ecf2'>How to use it</th></tr>";
                for (const ToolInfo& info : m_view.tools().tools())
                    html += "<tr><td>" + htmlEscape(info.name) + "</td><td>" + htmlEscape(keyName(info.shortcut)) + "</td><td>" +
                            htmlEscape(info.menu.empty() ? std::string("Toolbar") : info.menu + " menu") + "</td><td>" +
                            htmlEscape(info.create(ctx)->hint()) + "</td></tr>";
                html += "</table><br>";
                break;
            }
            }
        }
        if (inList) html += "</ul>";
        html += "</body></html>";

        m_manual = new QDialog(this);
        m_manual->setWindowTitle("EverCad manual");
        auto* lay = new QVBoxLayout(m_manual);

        // Search bar: every match is highlighted in yellow, the current one in orange; Enter / Shift+Enter (or the
        // arrow buttons, F3 / Shift+F3) step through them.
        auto* searchRow = new QHBoxLayout;
        auto* find = new QLineEdit;
        find->setObjectName("manualSearch");
        find->setPlaceholderText("Search the manual (Ctrl+F), e.g. rotate, library, push/pull");
        find->setClearButtonEnabled(true);
        auto* prev = new QToolButton;
        prev->setText(QString::fromUtf8("\xE2\x96\xB2"));  // up triangle
        prev->setToolTip("Previous match (Shift+Enter, Shift+F3)");
        auto* next = new QToolButton;
        next->setText(QString::fromUtf8("\xE2\x96\xBC"));  // down triangle
        next->setToolTip("Next match (Enter, F3)");
        auto* count = new QLabel;
        count->setMinimumWidth(fontMetrics().horizontalAdvance("999 of 999") + 8);
        searchRow->addWidget(new QLabel("Find:"));
        searchRow->addWidget(find, 1);
        searchRow->addWidget(prev);
        searchRow->addWidget(next);
        searchRow->addWidget(count);
        lay->addLayout(searchRow);

        auto* text = new QTextBrowser;
        text->setHtml(html);
        lay->addWidget(text);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(buttons, &QDialogButtonBox::rejected, m_manual, &QDialog::hide);
        lay->addWidget(buttons);
        m_manual->resize(900, 700);

        // Shared search state: the match positions and which one is current.
        struct Search {
            QList<QTextCursor> hits;
            int current = -1;
        };
        auto state = std::make_shared<Search>();
        auto paint = [text, count, find, state] {
            QList<QTextEdit::ExtraSelection> sel;
            for (int i = 0; i < state->hits.size(); ++i) {
                QTextEdit::ExtraSelection e;
                e.cursor = state->hits[i];
                e.format.setBackground(i == state->current ? QColor(255, 150, 40) : QColor(255, 236, 110));
                sel.push_back(e);
            }
            text->setExtraSelections(sel);
            if (find->text().trimmed().isEmpty()) count->clear();
            else if (state->hits.isEmpty()) count->setText("No match");
            else count->setText(QString("%1 of %2").arg(state->current + 1).arg(state->hits.size()));
            QPalette pal = find->palette();
            pal.setColor(QPalette::Base, !find->text().trimmed().isEmpty() && state->hits.isEmpty() ? QColor(255, 220, 220)
                                                                                                     : QApplication::palette().color(QPalette::Base));
            find->setPalette(pal);
        };
        auto show = [text, state, paint](int i) {
            if (state->hits.isEmpty()) {
                paint();
                return;
            }
            state->current = (i % state->hits.size() + state->hits.size()) % state->hits.size();
            QTextCursor c = state->hits[state->current];
            c.clearSelection();  // move the view without selecting the text
            text->setTextCursor(c);
            text->ensureCursorVisible();
            paint();
        };
        auto search = [text, find, state, show, paint] {
            state->hits.clear();
            state->current = -1;
            const QString needle = find->text().trimmed();
            if (!needle.isEmpty()) {
                QTextCursor c(text->document());
                while (true) {
                    c = text->document()->find(needle, c);  // case-insensitive by default
                    if (c.isNull()) break;
                    state->hits.push_back(c);
                }
            }
            if (state->hits.isEmpty()) paint();
            else show(0);
        };
        auto step = [state, show](int d) {
            if (!state->hits.isEmpty()) show(state->current + d);
        };
        connect(find, &QLineEdit::textChanged, m_manual, search);
        connect(find, &QLineEdit::returnPressed, m_manual, [step] {
            step(QApplication::keyboardModifiers() & Qt::ShiftModifier ? -1 : 1);
        });
        connect(next, &QToolButton::clicked, m_manual, [step] { step(1); });
        connect(prev, &QToolButton::clicked, m_manual, [step] { step(-1); });
        auto* focusFind = new QAction(m_manual);
        focusFind->setShortcut(QKeySequence::Find);
        connect(focusFind, &QAction::triggered, m_manual, [find] {
            find->setFocus();
            find->selectAll();
        });
        auto* nextAct = new QAction(m_manual);
        nextAct->setShortcut(QKeySequence("F3"));
        connect(nextAct, &QAction::triggered, m_manual, [step] { step(1); });
        auto* prevAct = new QAction(m_manual);
        prevAct->setShortcut(QKeySequence("Shift+F3"));
        connect(prevAct, &QAction::triggered, m_manual, [step] { step(-1); });
        m_manual->addActions({focusFind, nextAct, prevAct});
        // Enter in the search box must not trigger the dialog's default button (Close).
        for (QAbstractButton* b : buttons->buttons())
            if (auto* pb = qobject_cast<QPushButton*>(b)) pb->setAutoDefault(false), pb->setDefault(false);
    }
    m_manual->show();
    m_manual->raise();
    m_manual->activateWindow();
    if (auto* find = m_manual->findChild<QLineEdit*>("manualSearch")) find->setFocus();
}

// Everything done in this session as replayable commands (see app/CommandLog.h).
void MainWindow::showCommandLog() {
    if (!m_logDialog) {
        m_logDialog = new QDialog(this);
        m_logDialog->setWindowTitle("Command log");
        auto* lay = new QVBoxLayout(m_logDialog);
        auto* info = new QLabel("Every step you do is written here as a command. Copy or save it and send it along with a "
                                "problem report: it replays the same steps exactly.");
        info->setWordWrap(true);
        lay->addWidget(info);
        m_logText = new QPlainTextEdit;
        m_logText->setReadOnly(true);
        m_logText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        lay->addWidget(m_logText, 1);
        auto* row = new QHBoxLayout;
        auto* copy = new QPushButton("Copy all");
        auto* saveBtn = new QPushButton("Save...");
        auto* closeBtn = new QPushButton("Close");
        row->addWidget(copy);
        row->addWidget(saveBtn);
        row->addStretch(1);
        row->addWidget(closeBtn);
        lay->addLayout(row);
        connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(qs(m_view.commandLog().text())); });
        connect(saveBtn, &QPushButton::clicked, this, [this] {
            const std::string start = (textutil::pathFromUtf8(browseDir()) / "evercad_commands.log").u8string();
            const QString path = QFileDialog::getSaveFileName(m_logDialog, "Save command log", qs(start), "Log files (*.log *.txt)");
            if (path.isEmpty()) return;
            std::ofstream out(textutil::pathFromUtf8(ss(path)), std::ios::binary);
            out << m_view.commandLog().text();
            if (out) say("Saved command log " + ss(path));
            else message("Command log", "Could not write the file.");
        });
        connect(closeBtn, &QPushButton::clicked, m_logDialog, &QDialog::hide);
        m_logDialog->resize(560, 460);
        m_logDialog->move(geometry().right() - 600, geometry().top() + 80);
    }
    m_logRevision = ~0u;  // the timer fills it
    m_logDialog->show();
    m_logDialog->raise();
}

// ---------------------------------------------------------------- window events

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!maybeSave()) {
        e->ignore();
        return;
    }
    m_settings.trayOpen = m_tray->openSections().join('|').toStdString();
    m_settings.trayKnown = "Entity Info|Layers|Outliner|Paint Color";
    m_settings.trayShown = m_tray->isVisible();
    m_settings.save();
    if (m_view.commandLog().lines().size() >= 3) {  // keep the session's steps for a bug report
        std::ofstream out(textutil::pathFromUtf8(Settings::filePath()).parent_path() / "last_session.log", std::ios::binary);
        out << m_view.commandLog().text();
    }
    releaseGL();
    e->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e) {
    const QList<QUrl> urls = e->mimeData()->urls();
    if (urls.isEmpty() || !urls.first().isLocalFile()) return;
    if (isImageFile(ss(urls.first().toLocalFile()))) {  // a picture goes into the model, like File > Import Image
        importImage(ss(urls.first().toLocalFile()));
        return;
    }
    if (!maybeSave()) return;
    loadFile(ss(urls.first().toLocalFile()));
}

// ------------------------------------------------------------------ playing a command log

void MainWindow::playLog(const std::string& path) {
    std::ifstream in(textutil::pathFromUtf8(path), std::ios::binary);
    if (!in) {
        message("Play Command Log", "Could not open " + path);
        return;
    }
    m_playLines.clear();
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        m_playLines.push_back(line);
    }
    m_playAt = 0;
    m_pace = 250;
    m_movePace = 15;
    m_playDown = false;
    if (!m_playTimer) {
        m_playTimer = new QTimer(this);
        m_playTimer->setSingleShot(true);
        connect(m_playTimer, &QTimer::timeout, this, [this] { playStep(); });
        connect(m_gl, &GLView::stopPlaybackWanted, this, [this] { stopPlaying("Playback stopped"); });
    }
    m_gl->setPlayback(true);
    m_gl->setCaption(QString());
    refresh();
    say("Playing " + path + " in a " + std::to_string(m_view.width()) + " x " + std::to_string(m_view.height()) +
        " view (Esc stops)");
    m_playTimer->start(300);
}

void MainWindow::showLibraryForDemo(const std::string& what) {
    if (what == "hide") {
        m_libraryWindow->hide();
        activateWindow();
        m_gl->setFocus();
        return;
    }
    const size_t bar = what.find('|');
    const QString category = QString::fromStdString(what.substr(0, bar));
    const QString part = bar == std::string::npos ? QString() : QString::fromStdString(what.substr(bar + 1));
    showLibrary(category);
    // Over the right part of the 3D view, under the menu bar.
    const QPoint topRight = m_gl->mapToGlobal(QPoint(m_gl->width(), 0));
    m_libraryWindow->resize(720, 640);
    m_libraryWindow->move(topRight.x() - m_libraryWindow->frameGeometry().width() - 8, topRight.y() + 8);
    // After the list has laid its pictures out, or it cannot scroll to the part.
    if (!part.isEmpty()) QTimer::singleShot(150, this, [this, part] { m_library->highlightPart(part); });
}

void MainWindow::stopPlaying(const std::string& why) {
    if (m_playTimer) m_playTimer->stop();
    m_gl->setPlayback(false);
    m_playLines.clear();
    refresh();
    if (!why.empty()) say(why);
}

void MainWindow::playStep() {
    while (m_playAt < m_playLines.size()) {
        const std::string line = m_playLines[m_playAt++];
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd)) continue;
        if (cmd == "#") {  // a directive, or an ordinary comment
            std::string what;
            ls >> what;
            std::string rest;
            std::getline(ls, rest);
            while (!rest.empty() && rest.front() == ' ') rest.erase(rest.begin());
            if (what == "pace") m_pace = std::max(0, std::atoi(rest.c_str()));
            else if (what == "movepace") m_movePace = std::max(0, std::atoi(rest.c_str()));
            else if (what == "caption") m_gl->setCaption(QString::fromStdString(rest));
            else if (what == "library") showLibraryForDemo(rest);
            else if (what == "wait") {
                m_playTimer->start(std::max(0, std::atoi(rest.c_str())));
                return;
            }
            continue;
        }
        if (cmd == "size" || cmd[0] == '#') continue;
        const ReplayResult r = replayCommands(m_view, line);
        if (!r.ok) {
            stopPlaying("Playback stopped at line " + std::to_string(m_playAt) + ": " + r.error);
            return;
        }
        std::string base = cmd;
        int x = 0, y = 0;
        if (cmd == "pmove" || cmd == "pdown" || cmd == "pup" || cmd == "pdbl" || cmd == "ptpl") {  // a model point
            base = cmd.substr(1);
            float px = 0, py = 0, pz = 0;
            ls >> px >> py >> pz;
            const IPoint ip = projectToView(m_view, Vec3(px, py, pz));
            x = ip.x();
            y = ip.y();
        } else {
            ls >> x >> y;
        }
        const bool mouse = base == "move" || base == "down" || base == "up" || base == "dbl" || base == "tpl";
        if (mouse) {
            if (base == "down") m_playDown = true;
            if (base == "up") m_playDown = false;
            m_gl->setPlaybackPointer(QPoint(x, y), m_playDown);
        }
        m_gl->update();
        if (base != "move") refresh();
        m_playTimer->start(base == "move" ? m_movePace : m_pace);
        return;
    }
    stopPlaying("Playback finished");
}
