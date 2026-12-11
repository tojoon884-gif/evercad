#pragma once

#include <QDockWidget>
#include <QString>
#include <QStringList>

#include <vector>

class QScrollArea;
class QToolButton;
class QVBoxLayout;

// A SketchUp-style "Default Tray": one column on the right holding panels (Library, Paint Color, ...) one under the
// other. Each panel has a title bar with an arrow; a click on it folds the panel up to just its title, or opens it
// again. Any number can be open at the same time; open panels that can grow (the Library's part list) share the
// height, fixed-size ones (Paint Color) keep theirs.
class Tray : public QDockWidget {
    Q_OBJECT
public:
    explicit Tray(QWidget* parent = nullptr);

    // `grows`: the panel takes the free height when open (lists); otherwise it keeps its own size.
    void addSection(const QString& title, QWidget* content, bool grows, bool open = true);
    void setOpen(const QString& title, bool open);
    bool isOpen(const QString& title) const;
    // Opens the panel (and shows the tray if it was closed) and brings it into view.
    void reveal(const QString& title);
    QStringList openSections() const;

signals:
    void openChanged();  // a panel was folded or opened

private:
    struct Section {
        QString title;
        QToolButton* header;
        QWidget* content;
        bool grows;
    };
    void apply(Section& s, bool open);
    void updateStretch();

    QScrollArea* m_scroll = nullptr;  // the panels scroll when they need more height than the window has
    QWidget* m_body = nullptr;
    QVBoxLayout* m_column = nullptr;
    std::vector<Section> m_sections;
};
