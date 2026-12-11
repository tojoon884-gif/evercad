#pragma once

#include "app/Settings.h"
#include "app/View.h"
#include "io/FileFormat.h"

#include <QImage>
#include <QMainWindow>

#include <map>
#include <memory>
#include <string>

class GLView;
class LibraryPanel;
class ColorPanel;
class LayersPanel;
class EntityInfoPanel;
class OutlinerPanel;
class Tray;
class QAction;
class QActionGroup;
class QDialog;
class QLabel;
class QPlainTextEdit;
class QPrinter;
class QToolButton;

// The program's window in Qt: native menus, a left tool panel, a status bar with the exact-value box, Qt dialogs
// (file, color, print preview, messages) and the 3D view (GLView). The modeling itself is the toolkit-free View.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

    void loadFile(const std::string& path);  // File > Open without the dialog (command line, drag and drop)

protected:
    void closeEvent(QCloseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void buildMenus();
    void buildToolPanel();
    void buildStatusBar();
    void refresh();            // title, tool buttons, value box after anything changed
    void setStatus(const std::string& s);
    void say(const std::string& s);
    void message(const std::string& title, const std::string& text, bool error = true);

    bool isModified() const { return m_view.history().stateId() != m_savedState; }
    void markSaved() { m_savedState = m_view.history().stateId(); }
    bool maybeSave();          // "Save changes?" Returns false if the user cancelled.

    void newDocument();
    void openFile();
    bool save(bool askForName);
    bool saveTo(const std::string& path);
    void exportModel();
    void exportPng();
    void printView();
    void saveAsPdf();
    void chooseColor();
    void showSettings();
    void showManual();
    void showCommandLog();
    void applyUnit(int unit);
    void setTransparency(int percent);
    void placePart(const QString& path);
    void addSelectionToLibrary();
    QImage partThumbnail(const Document& part);
    void releaseGL();

    std::string browseDir() const;
    void rememberDir(const std::string& path);
    QString filterFor(bool forImport) const;
    std::vector<std::uint8_t> renderImage(int w, int h);  // RGBA, top row first; empty on failure
    void paintPage(QPrinter* printer);

    View m_view;
    FormatRegistry m_formats;
    Settings m_settings;
    GLView* m_gl = nullptr;
    LibraryPanel* m_library = nullptr;
    ColorPanel* m_colorPanel = nullptr;
    LayersPanel* m_layers = nullptr;
    EntityInfoPanel* m_entityInfo = nullptr;
    OutlinerPanel* m_outliner = nullptr;
    void showContextMenu(QPoint pos, QPoint global);  // right click in the 3D view
    unsigned long long m_layersState = ~0ull;  // history state the Layers panel last showed
    void buildLayerPanels();
    Tray* m_tray = nullptr;  // the right-hand Default Tray holding the Library and Paint Color panels
    std::unique_ptr<View> m_thumbView;  // renders library pictures (in the 3D view's GL context)

    std::string m_currentPath;
    unsigned long long m_savedState = 1;

    std::map<std::string, QToolButton*> m_toolButtons;
    std::map<std::string, QAction*> m_toolActions;
    QToolButton* m_colorButton = nullptr;
    QAction* m_gridAction = nullptr;
    QAction* m_parallelAction = nullptr;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_valueLabel = nullptr;
    QLabel* m_valueBox = nullptr;
    std::string m_status;
    int m_transparency = 0;

    QDialog* m_manual = nullptr;
    QDialog* m_logDialog = nullptr;
    QPlainTextEdit* m_logText = nullptr;
    unsigned m_logRevision = ~0u;
};
