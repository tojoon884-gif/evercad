#include "qt/OutlinerPanel.h"

#include "core/Document.h"

#include <QHeaderView>
#include <QLineEdit>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <map>
#include <unordered_set>

namespace {
constexpr int kIdRole = Qt::UserRole;
QString qs(const std::string& s) { return QString::fromStdString(s); }
}  // namespace

OutlinerPanel::OutlinerPanel(QWidget* parent) : QWidget(parent) {
    auto* col = new QVBoxLayout(this);
    col->setContentsMargins(6, 4, 6, 6);
    col->setSpacing(4);
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("Filter by name");
    m_filter->setClearButtonEnabled(true);
    col->addWidget(m_filter);
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setFixedHeight(170);
    m_tree->setToolTip("Click: select the group. Double-click: edit it.");
    col->addWidget(m_tree);

    connect(m_filter, &QLineEdit::textChanged, this, [this] { m_signature.clear(); });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        if (!m_filling && item) emit groupClicked(item->data(0, kIdRole).toInt());
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (!m_filling && item) emit groupDoubleClicked(item->data(0, kIdRole).toInt());
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        if (!m_filling) m_collapsed.insert(item->data(0, kIdRole).toInt());
    });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        if (!m_filling) m_collapsed.remove(item->data(0, kIdRole).toInt());
    });
}

void OutlinerPanel::sync(const Document& doc) {
    const std::vector<int> groups = doc.existingGroups();
    const std::vector<int> sel = doc.selectedGroups();
    const std::unordered_set<int> selected(sel.begin(), sel.end());
    // A group is shown gray when it (or a parent) is on a hidden layer.
    auto hiddenByLayer = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            const Layer* l = doc.layer(doc.groupLayer(g));
            if (l && !l->visible) return true;
            g = doc.groupParent(g);
        }
        return false;
    };
    const QString filter = m_filter->text().trimmed();
    QString sig = filter + "|" + QString::number(doc.context()) + "|";
    for (int g : groups)
        sig += QString("%1,%2,%3,%4,%5,%6;").arg(g).arg(doc.groupParent(g)).arg(qs(doc.groupName(g)))
                   .arg(doc.groupLockedFlag(g)).arg(hiddenByLayer(g)).arg(selected.count(g) > 0);
    if (sig == m_signature) return;
    m_signature = sig;

    m_filling = true;
    m_tree->clear();
    std::map<int, QTreeWidgetItem*> items;
    auto label = [&](int g) {
        QString t = qs(doc.groupName(g));
        if (t.isEmpty()) t = "Group";
        if (doc.groupLockedFlag(g)) t += "  (locked)";
        if (g == doc.context()) t += "  (open)";
        return t;
    };
    for (int g : groups) {  // ids grow with creation, but a parent may have a larger id than its child: two passes
        auto* item = new QTreeWidgetItem;
        item->setText(0, label(g));
        item->setData(0, kIdRole, g);
        if (hiddenByLayer(g)) item->setForeground(0, QColor(150, 155, 165));
        if (g == doc.context()) {
            QFont f = item->font(0);
            f.setBold(true);
            item->setFont(0, f);
        }
        items[g] = item;
    }
    for (int g : groups) {
        const int p = doc.groupParent(g);
        if (p >= 0 && items.count(p)) items[p]->addChild(items[g]);
        else m_tree->addTopLevelItem(items[g]);
    }
    // Filter: keep matching groups and their parents.
    if (!filter.isEmpty()) {
        std::function<bool(QTreeWidgetItem*)> keep = [&](QTreeWidgetItem* it) {
            bool any = it->text(0).contains(filter, Qt::CaseInsensitive);
            for (int i = 0; i < it->childCount(); ++i) any = keep(it->child(i)) || any;
            it->setHidden(!any);
            return any;
        };
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) keep(m_tree->topLevelItem(i));
    }
    for (auto& [g, item] : items) {
        item->setExpanded(!m_collapsed.contains(g) || !filter.isEmpty());
        item->setSelected(selected.count(g) > 0);
    }
    m_filling = false;
}
