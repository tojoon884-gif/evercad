#include "qt/LibraryPanel.h"

#include "app/Platform.h"
#include "core/Document.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace {
QString qs(const std::string& s) { return QString::fromStdString(s); }
constexpr int kIcon = 112;
// Library parts: .evc, and .msk from the program's earlier name.
bool isModelExt(const std::string& e) { return e == "evc" || e == "msk"; }
}  // namespace

std::vector<std::string> LibraryPanel::builtinRoots() {
    const QString exe = QCoreApplication::applicationDirPath();
    std::vector<std::string> out;
    for (const QString& rel : {QString("library"), QString("../library"), QString("../share/evercad/library")}) {
        const QString p = QDir::cleanPath(exe + "/" + rel);
        if (QDir(p).exists() && std::find(out.begin(), out.end(), p.toStdString()) == out.end()) out.push_back(p.toStdString());
    }
    return out;
}

std::string LibraryPanel::userRoot() { return (textutil::pathFromUtf8(platform::configDir()) / "library").u8string(); }

LibraryPanel::LibraryPanel(std::function<QImage(const Document&)> thumbnail, QWidget* parent)
    : QWidget(parent), m_thumbnail(std::move(thumbnail)) {
    setObjectName("library");
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("Search all parts, e.g. sofa, heater, 24 in");
    m_filter->setClearButtonEnabled(true);
    m_category = new QListWidget;
    m_category->setFocusPolicy(Qt::NoFocus);
    m_category->setMinimumWidth(210);
    m_category->setMaximumWidth(280);
    m_heading = new QLabel;
    QFont hf = m_heading->font();
    hf.setBold(true);
    hf.setPointSizeF(hf.pointSizeF() * 1.15);
    m_heading->setFont(hf);
    m_list = new QListWidget;
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize(QSize(kIcon, kIcon));
    m_list->setGridSize(QSize(kIcon + 24, kIcon + 44));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setWordWrap(true);
    m_list->setUniformItemSizes(true);
    m_list->setFocusPolicy(Qt::NoFocus);  // keys stay with the 3D view
    // The list never has the focus, and the Windows 11 style marks a chosen part only faintly: give it a clear frame.
    m_list->setStyleSheet("QListWidget::item:selected { border: 2px solid palette(highlight); border-radius: 6px; "
                          "background: rgba(0, 120, 215, 40); color: palette(text); }");
    auto* hint = new QLabel("Click a part, then click in the model where its back-left corner goes. "
                            "Left/Right arrow turn it, Esc cancels.");
    hint->setWordWrap(true);
    auto* add = new QPushButton("Add selection...");
    add->setToolTip("Save the selected objects as a part of your own library");
    auto* folder = new QPushButton("Open my folder");
    folder->setToolTip("Your own library folder: delete or rename parts there, or copy in .evc files");
    auto* reload = new QPushButton("Refresh");
    reload->setToolTip("Read the library folders again (after copying parts into them)");
    for (QPushButton* b : {add, folder, reload}) b->setFocusPolicy(Qt::NoFocus);

    auto* right = new QVBoxLayout;
    right->addWidget(m_heading);
    right->addWidget(m_list, 1);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel("Categories"));
    left->addWidget(m_category, 1);
    auto* panes = new QHBoxLayout;
    panes->addLayout(left);
    panes->addLayout(right, 1);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(hint, 1);
    buttons->addWidget(add);
    buttons->addWidget(folder);
    buttons->addWidget(reload);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 6, 6, 6);
    outer->addWidget(m_filter);
    outer->addLayout(panes, 1);
    outer->addLayout(buttons);

    connect(m_category, &QListWidget::currentRowChanged, this, [this] {
        if (!m_filter->text().isEmpty()) {
            m_filter->blockSignals(true);  // choosing a category ends a search
            m_filter->clear();
            m_filter->blockSignals(false);
        }
        showCategory();
    });
    connect(m_filter, &QLineEdit::textChanged, this, [this] { showCategory(); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) { emit partChosen(it->data(Qt::UserRole).toString()); });
    connect(add, &QPushButton::clicked, this, [this] { emit addSelectionRequested(); });
    connect(reload, &QPushButton::clicked, this, [this] { refresh(); });
    connect(folder, &QPushButton::clicked, this, [] {
        std::error_code ec;
        fs::create_directories(textutil::pathFromUtf8(userRoot()), ec);
        QDesktopServices::openUrl(QUrl::fromLocalFile(qs(userRoot())));
    });
    refresh();
}

void LibraryPanel::setCategory(const QString& name) {
    const auto found = m_category->findItems(name, Qt::MatchExactly);
    if (!found.isEmpty()) m_category->setCurrentItem(found.front());
    if (!m_filter->text().isEmpty()) m_filter->clear();  // also re-shows the category
}

void LibraryPanel::highlightPart(const QString& name) {
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->text() == name) {
            m_list->setCurrentRow(i);
            m_list->item(i)->setSelected(true);
            m_list->scrollToItem(m_list->item(i), QAbstractItemView::PositionAtCenter);
            return;
        }
    m_list->clearSelection();
}

void LibraryPanel::focusSearch() {
    m_filter->setFocus();
    m_filter->selectAll();
}

std::vector<std::string> LibraryPanel::categories() const {
    std::vector<std::string> out;
    for (const auto& kv : m_parts) out.push_back(kv.first);
    return out;
}

void LibraryPanel::refresh() {
    m_parts.clear();
    std::vector<std::string> roots = builtinRoots();
    roots.push_back(userRoot());
    for (const std::string& root : roots) {
        std::error_code ec;
        for (fs::directory_iterator it(textutil::pathFromUtf8(root), ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_directory()) continue;
            const std::string cat = it->path().filename().u8string();
            std::error_code ec2;
            for (fs::directory_iterator f(it->path(), ec2), e2; !ec2 && f != e2; f.increment(ec2))
                if (f->is_regular_file() && isModelExt(textutil::extension(f->path().u8string()))) m_parts[cat].push_back(f->path().u8string());
        }
    }
    QCollator natural;
    natural.setNumericMode(true);  // "9 in" before "12 in"
    natural.setCaseSensitivity(Qt::CaseInsensitive);
    for (auto& [cat, paths] : m_parts)
        std::sort(paths.begin(), paths.end(), [&](const std::string& a, const std::string& b) {
            return natural.compare(qs(textutil::pathFromUtf8(a).stem().u8string()), qs(textutil::pathFromUtf8(b).stem().u8string())) < 0;
        });

    const QString current = m_category->currentItem() ? m_category->currentItem()->text() : QString();
    m_category->blockSignals(true);
    m_category->clear();
    for (const auto& kv : m_parts) {
        auto* it = new QListWidgetItem(qs(kv.first));
        it->setToolTip(QString("%1 parts").arg(kv.second.size()));
        m_category->addItem(it);
    }
    const auto keep = m_category->findItems(current, Qt::MatchExactly);
    if (!keep.isEmpty()) m_category->setCurrentItem(keep.front());
    else if (m_category->count() > 0) m_category->setCurrentRow(0);
    m_category->blockSignals(false);
    showCategory();
}

void LibraryPanel::showCategory() {
    m_list->clear();
    const QStringList words = m_filter->text().split(' ', Qt::SkipEmptyParts);
    const bool searching = !words.isEmpty();
    std::vector<std::pair<std::string, std::string>> shown;  // category, path
    if (searching) {  // every category: a part matches when its name or category contains every word
        for (const auto& [cat, paths] : m_parts)
            for (const std::string& path : paths) {
                const QString hay = qs(textutil::pathFromUtf8(path).stem().u8string()) + " " + qs(cat);
                bool match = true;
                for (const QString& w : words) match = match && hay.contains(w, Qt::CaseInsensitive);
                if (match) shown.emplace_back(cat, path);
            }
        m_heading->setText(shown.empty() ? QString("No part matches \"%1\"").arg(m_filter->text().trimmed())
                                         : QString("%1 part(s) matching \"%2\"").arg(shown.size()).arg(m_filter->text().trimmed()));
    } else {
        const QString cat = m_category->currentItem() ? m_category->currentItem()->text() : QString();
        const auto it = m_parts.find(cat.toStdString());
        if (it != m_parts.end())
            for (const std::string& path : it->second) shown.emplace_back(it->first, path);
        m_heading->setText(cat.isEmpty() ? QString("No library parts found") : QString("%1  (%2)").arg(cat).arg(shown.size()));
    }
    for (const auto& [cat, path] : shown) {
        const QString name = qs(textutil::pathFromUtf8(path).stem().u8string());
        auto th = m_thumbs.find(path);
        if (th == m_thumbs.end()) {
            QImage img;
            Document part;
            std::string err;
            if (m_thumbnail && EvcFormat().importFile(path, part, err)) img = m_thumbnail(part);
            if (!img.isNull()) th = m_thumbs.emplace(path, img).first;  // none yet before OpenGL is up: try again later
        }
        const QImage pic = th != m_thumbs.end() ? th->second : QImage();
        auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(pic)), name);
        item->setData(Qt::UserRole, qs(path));
        item->setToolTip(searching ? name + "\n" + qs(cat) : name);
        m_list->addItem(item);
    }
}
