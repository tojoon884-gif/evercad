#pragma once

#include <QString>
#include <QWidget>

class Document;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

// The Layers panel (SketchUp: Layers / Tags): every layer of the model with an eye to show or hide it, its name
// (double-click to rename) and how many groups are on it. + adds a layer and starts renaming it, - deletes the
// selected one (its groups go back to Layer 0). Layer 0 is always first and can be neither renamed, hidden nor
// deleted. The panel only asks for changes through its signals; MainWindow does them through the View (undo, log).
class LayersPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayersPanel(QWidget* parent = nullptr);

    // Shows the document's layers. Cheap to call often: the list is rebuilt only when something in it changed,
    // and never while a name is being edited.
    void sync(const Document& doc, bool force = false);
    // Starts editing the name of layer `id` (after + Add).
    void editName(int id);

signals:
    void addRequested();
    void deleteRequested(int id);
    void renameRequested(int id, const QString& name);
    void visibilityRequested(int id, bool visible);

private:
    int currentId() const;
    void updateButtons();

    QTreeWidget* m_list = nullptr;
    QToolButton* m_add = nullptr;
    QToolButton* m_remove = nullptr;
    QString m_signature;  // what the list shows now
    bool m_filling = false;
};

// Entity Info: what is selected and, for groups, which layer they are on (a drop-down to change it). Loose lines and
// faces stay on Layer 0; for those the panel offers to make a group first.
class EntityInfoPanel : public QWidget {
    Q_OBJECT
public:
    explicit EntityInfoPanel(QWidget* parent = nullptr);
    void sync(const Document& doc);

signals:
    void layerChosen(int id);
    void groupRequested();
    void nameChanged(int group, const QString& name);

private:
    QLabel* m_what = nullptr;
    QLineEdit* m_name = nullptr;
    QLabel* m_nameLabel = nullptr;
    int m_nameGroup = -1;  // the group the name box is showing
    QComboBox* m_layer = nullptr;
    QLabel* m_hint = nullptr;
    QPushButton* m_group = nullptr;
    QString m_signature;
    bool m_filling = false;
};
