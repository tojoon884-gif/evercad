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
    // Help > Play Command Log: plays a command log (Help > Command Log, or one made by a script) in the window at a
    // watchable pace, with a drawn pointer. Besides the commands it reads these comment lines:
    //   # pace MS       pause after each command (default 250)      # movepace MS   after each mouse move (default 15)
    //   # wait MS       a pause                                       # caption TEXT  a banner at the bottom (no text: off)
    // "size" lines are skipped: the log plays at the window's own size.
    void playLog(const std::string& path);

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
    void importImageDialog();               // File > Import Image...
    bool importImage(const std::string& path);
    bool save(bool askForName);
    bool saveTo(const std::string& path);
    void exportModel();
    void exportPng();
    void printView();
    void saveAsPdf();
    void chooseColor();
    void showSettings();
    void showStairDesign();  // Tools > Stair Design... (qt/StairDialog)
    void showManual();
    void showCommandLog();
    void applyUnit(int unit);
    void setTransparency(int percent);
    void placePart(const QString& path);
    void addSelectionToLibrary();
    void showLibrary(const QString& category = QString());  // the Library window (Library menu, F9)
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
    QDialog* m_libraryWindow = nullptr;  // holds m_library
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
    QAction* m_logAction = nullptr;      // Help > Command Log and Play Command Log: shown only when
    QAction* m_playLogAction = nullptr;  // Settings::commandLogTools is on
    void applyLogMenu();
    QLabel* m_statusLabel = nullptr;
    QLabel* m_valueLabel = nullptr;
    QLabel* m_valueBox = nullptr;
    std::string m_status;
    int m_transparency = 0;

    QDialog* m_manual = nullptr;
    QDialog* m_logDialog = nullptr;
    QPlainTextEdit* m_logText = nullptr;
    unsigned m_logRevision = ~0u;

    void playStep();
    // A played log's "# library CATEGORY|PART" (open the Library at that category, the part selected, at the right
    // edge of the 3D view) or "# library hide".
    void showLibraryForDemo(const std::string& what);
    void stopPlaying(const std::string& why);
    class QTimer* m_playTimer = nullptr;
    std::vector<std::string> m_playLines;
    size_t m_playAt = 0;
    int m_pace = 250, m_movePace = 15;
    bool m_playDown = false;
};
