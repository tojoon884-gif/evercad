#include "qt/LayersPanel.h"

#include "core/Document.h"

#include <QApplication>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

constexpr int kIdRole = Qt::UserRole;
constexpr int kVisibleRole = Qt::UserRole + 1;

// An eye drawn with QPainter (no icon files in this program): open, or closed with a stroke through it.
QIcon eyeIcon(bool open, bool dim = false) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink = dim ? QColor(150, 155, 165) : (open ? QColor(40, 50, 70) : QColor(140, 145, 155));
    p.setPen(QPen(ink, 2.4));
    p.setBrush(Qt::NoBrush);
    QPainterPath lid;
    lid.moveTo(3, 16);
    lid.quadTo(16, 3, 29, 16);
    lid.quadTo(16, 29, 3, 16);
    p.drawPath(lid);
    if (open) {
        p.setBrush(ink);
        p.drawEllipse(QPointF(16, 16), 4.5, 4.5);
    } else {
        p.setPen(QPen(ink, 2.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(6, 27), QPointF(26, 5));
    }
    return QIcon(pm);
}

QToolButton* smallButton(const QString& text, const QString& tip) {
    auto* b = new QToolButton;
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    QFont f = b->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.3);
    b->setFont(f);
    b->setFixedSize(28, 26);
    return b;
}

}  // namespace

// ------------------------------------------------------------------ Layers

LayersPanel::LayersPanel(QWidget* parent) : QWidget(parent) {
    auto* col = new QVBoxLayout(this);
    col->setContentsMargins(6, 4, 6, 6);
    col->setSpacing(4);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(2);
    m_add = smallButton("+", "Add a layer");
    m_remove = smallButton(QString::fromUtf8("−"), "Delete the selected layer (its groups go to Layer 0)");
    bar->addWidget(m_add);
    bar->addWidget(m_remove);
    bar->addStretch(1);
    col->addLayout(bar);

    m_list = new QTreeWidget;
    m_list->setColumnCount(3);
    m_list->setHeaderLabels({"", "Name", "Groups"});
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    m_list->setIconSize(QSize(18, 18));
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_list->header()->resizeSection(0, 30);
    m_list->headerItem()->setToolTip(0, "Visible");
    m_list->setFixedHeight(150);  // about six layers; more scroll (the Library below keeps its room)
    col->addWidget(m_list);

    auto* hint = new QLabel("Click the eye to show or hide a layer. Put groups on a layer in Entity Info.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #667;");
    col->addWidget(hint);

    connect(m_add, &QToolButton::clicked, this, &LayersPanel::addRequested);
    connect(m_remove, &QToolButton::clicked, this, [this] {
        const int id = currentId();
        if (id > 0) emit deleteRequested(id);
    });
    connect(m_list, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int column) {
        if (column != 0 || !item) return;
        const int id = item->data(0, kIdRole).toInt();
        if (id == 0) return;  // Layer 0 is always shown
        emit visibilityRequested(id, !item->data(0, kVisibleRole).toBool());
    });
    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (m_filling || column != 1 || !item) return;
        emit renameRequested(item->data(0, kIdRole).toInt(), item->text(1));
    });
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { updateButtons(); });
    updateButtons();
}

int LayersPanel::currentId() const {
    const QTreeWidgetItem* item = m_list->currentItem();
    return item ? item->data(0, kIdRole).toInt() : -1;
}

void LayersPanel::updateButtons() { m_remove->setEnabled(currentId() > 0); }

void LayersPanel::sync(const Document& doc, bool force) {
    // Never under the user's typing: a name editor has the focus inside the list.
    const QWidget* focus = QApplication::focusWidget();
    if (!force && focus && focus != m_list && m_list->isAncestorOf(focus)) return;
    QString sig;
    std::vector<int> counts;
    for (const Layer& l : doc.layers()) {
        counts.push_back(doc.layerUseCount(l.id));
        sig += QString("%1|%2|%3|%4\n").arg(l.id).arg(qs(l.name)).arg(l.visible).arg(counts.back());
    }
    if (!force && sig == m_signature) return;
    m_signature = sig;

    const int keep = currentId();
    m_filling = true;
    m_list->clear();
    QTreeWidgetItem* current = nullptr;
    for (size_t i = 0; i < doc.layers().size(); ++i) {
        const Layer& l = doc.layers()[i];
        auto* item = new QTreeWidgetItem;
        item->setData(0, kIdRole, l.id);
        item->setData(0, kVisibleRole, l.visible);
        item->setIcon(0, eyeIcon(l.visible, l.id == 0));
        item->setToolTip(0, l.id == 0 ? "Layer 0 is always visible" : (l.visible ? "Visible: click to hide" : "Hidden: click to show"));
        item->setText(1, qs(l.name));
        item->setText(2, QString::number(counts[i]));
        item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (l.id != 0) flags |= Qt::ItemIsEditable;
        item->setFlags(flags);
        if (l.id == 0) item->setToolTip(1, "Layer 0: loose lines and faces always live here. It cannot be renamed or deleted.");
        if (!l.visible) item->setForeground(1, QColor(140, 145, 155));
        m_list->addTopLevelItem(item);
        if (l.id == keep) current = item;
    }
    if (current) m_list->setCurrentItem(current);
    m_filling = false;
    updateButtons();
}

void LayersPanel::editName(int id) {
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        QTreeWidgetItem* item = m_list->topLevelItem(i);
        if (item->data(0, kIdRole).toInt() != id) continue;
        m_list->setCurrentItem(item);
        m_list->scrollToItem(item);
        m_list->setFocus();
        m_list->editItem(item, 1);
        return;
    }
}

// ------------------------------------------------------------------ Entity Info

EntityInfoPanel::EntityInfoPanel(QWidget* parent) : QWidget(parent) {
    auto* form = new QFormLayout(this);
    form->setContentsMargins(8, 6, 8, 8);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_what = new QLabel;
    m_what->setWordWrap(true);
    QFont f = m_what->font();
    f.setBold(true);
    m_what->setFont(f);
    form->addRow(m_what);
    m_name = new QLineEdit;
    m_name->setPlaceholderText("Name this group");
    m_name->setToolTip("The group's name, shown in the Outliner");
    m_nameLabel = new QLabel("Name:");
    form->addRow(m_nameLabel, m_name);
    m_layer = new QComboBox;
    m_layer->setToolTip("The layer of the selected groups");
    form->addRow("Layer:", m_layer);
    m_hint = new QLabel;
    m_hint->setWordWrap(true);
    m_hint->setStyleSheet("color: #667;");
    form->addRow(m_hint);
    m_group = new QPushButton("Make Group");
    m_group->setToolTip("Edit > Group (Ctrl+G)");
    form->addRow(m_group);

    connect(m_layer, &QComboBox::activated, this, [this](int index) {
        if (!m_filling && index >= 0) emit layerChosen(m_layer->itemData(index).toInt());
    });
    connect(m_group, &QPushButton::clicked, this, &EntityInfoPanel::groupRequested);
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        if (!m_filling && m_nameGroup >= 0 && m_name->isModified()) {
            m_name->setModified(false);
            emit nameChanged(m_nameGroup, m_name->text());
        }
    });
}

void EntityInfoPanel::sync(const Document& doc) {
    const Document::SelectionInfo info = doc.selectionInfo();
    const std::vector<int> groups = doc.selectedGroups();
    const int one = groups.size() == 1 && info.looseEdges + info.looseFaces == 0 ? groups[0] : -1;
    QString sig = QString("%1 %2 %3 %4 %5 %6|").arg(one).arg(one >= 0 ? qs(doc.groupName(one)) : QString()).arg(one >= 0 && doc.isLocked(one)) + QString("%1 %2 %3 %4 %5 %6|").arg(info.groups).arg(info.looseEdges).arg(info.looseFaces).arg(info.edges).arg(info.faces).arg(info.layer);
    for (const Layer& l : doc.layers()) sig += QString::number(l.id) + ":" + qs(l.name) + "\n";
    if (sig == m_signature) return;
    m_signature = sig;

    m_filling = true;
    m_layer->clear();
    for (const Layer& l : doc.layers()) m_layer->addItem(qs(l.name), l.id);

    const int loose = info.looseEdges + info.looseFaces;
    auto plural = [](int n, const char* one, const char* many) { return QString("%1 %2").arg(n).arg(n == 1 ? one : many); };
    QStringList parts;
    if (info.groups > 0) parts << (info.groups == 1 ? QString("Group") : plural(info.groups, "Group", "Groups"));
    if (info.looseFaces > 0) parts << plural(info.looseFaces, "Face", "Faces");
    if (info.looseEdges > 0) parts << plural(info.looseEdges, "Edge", "Edges");
    if (parts.isEmpty()) parts << "Nothing selected";
    if (one >= 0 && doc.isLocked(one)) parts << "locked";
    m_what->setText(parts.join(", "));
    // Name: for exactly one group (never overwritten while being typed in).
    m_nameLabel->setVisible(one >= 0);
    m_name->setVisible(one >= 0);
    if (one >= 0 && (one != m_nameGroup || !m_name->hasFocus())) {
        m_name->setText(qs(doc.groupName(one)));
        m_name->setModified(false);
    }
    m_nameGroup = one;

    if (info.groups > 0) {
        m_layer->setEnabled(true);
        m_layer->setPlaceholderText("(mixed)");
        m_layer->setCurrentIndex(info.layer >= 0 ? m_layer->findData(info.layer) : -1);
    } else {
        m_layer->setEnabled(false);
        m_layer->setPlaceholderText("");
        m_layer->setCurrentIndex(loose > 0 ? 0 : -1);  // loose geometry is on Layer 0
    }
    if (info.groups == 0 && loose == 0)
        m_hint->setText("Select a group to see or change its layer.");
    else if (info.groups == 0)
        m_hint->setText("Loose lines and faces stay on Layer 0. Make them a group to put them on a layer.");
    else if (loose > 0)
        m_hint->setText("The layer applies to the selected groups; the loose lines and faces stay on Layer 0.");
    else
        m_hint->clear();
    m_hint->setVisible(!m_hint->text().isEmpty());
    m_group->setVisible(loose > 0);
    m_filling = false;
}
