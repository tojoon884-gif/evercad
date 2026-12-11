#pragma once

#include <QSet>
#include <QString>
#include <QWidget>

class Document;
class QLineEdit;
class QTreeWidget;

// The Outliner (SketchUp: Outliner): every group of the model as a tree (nested groups under their parents), by
// name ("Group" when it has none). A click selects that group (opening its parent group if it is nested), a
// double-click opens it for editing. Locked groups say so; groups on hidden layers are gray; the open group is
// bold. A filter box narrows the list by name.
class OutlinerPanel : public QWidget {
    Q_OBJECT
public:
    explicit OutlinerPanel(QWidget* parent = nullptr);
    void sync(const Document& doc);  // cheap when nothing changed

signals:
    void groupClicked(int group);
    void groupDoubleClicked(int group);

private:
    QLineEdit* m_filter = nullptr;
    QTreeWidget* m_tree = nullptr;
    QString m_signature;
    QSet<int> m_collapsed;  // groups the user folded (kept across rebuilds)
    bool m_filling = false;
};
