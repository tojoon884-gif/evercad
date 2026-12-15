#pragma once

#include <QWidget>
#include <QImage>

#include <functional>
#include <map>
#include <string>
#include <vector>

class Document;
class QLabel;
class QLineEdit;
class QListWidget;

// The part library: .evc files in folders, one folder per category. Two places are read and merged by category:
// the library that comes with the program (built by cli/make_library.cpp: kitchen cabinets, countertops,
// appliances) and the user's own (<settings folder>/library), where "Add selection" saves.
// Clicking a part emits partChosen; the window then starts the Place tool with it.
// Laid out for its own window (Library menu > Open Library, F9): categories on the left, the parts of the chosen
// category as pictures on the right, and a search box that looks through every category at once.
class LibraryPanel : public QWidget {
    Q_OBJECT
public:
    // `thumbnail` renders a part to a picture (needs the window's OpenGL context; called lazily).
    LibraryPanel(std::function<QImage(const Document&)> thumbnail, QWidget* parent = nullptr);

    static std::vector<std::string> builtinRoots();  // the program's library folders that exist
    static std::string userRoot();                    // the user's library folder (may not exist yet)
    void refresh();                                   // re-read the folders
    std::vector<std::string> categories() const;
    void setCategory(const QString& name);            // show that category (clears the search)
    void highlightPart(const QString& name);          // select the shown part of that name (a played demo)
    void focusSearch();

signals:
    void partChosen(const QString& path);
    void addSelectionRequested();

private:
    void showCategory();

    std::function<QImage(const Document&)> m_thumbnail;
    QListWidget* m_category = nullptr;
    QLabel* m_heading = nullptr;
    QLineEdit* m_filter = nullptr;
    QListWidget* m_list = nullptr;
    std::map<std::string, std::vector<std::string>> m_parts;  // category -> .evc paths (UTF-8), sorted by name
    std::map<std::string, QImage> m_thumbs;                   // path -> picture
};
