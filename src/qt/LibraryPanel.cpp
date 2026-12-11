#include "qt/LibraryPanel.h"

#include "app/Platform.h"
#include "core/Document.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"

#include <QCollator>
#include <QComboBox>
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
    auto* body = new QWidget;
    auto* lay = new QVBoxLayout(body);
    lay->setContentsMargins(4, 4, 4, 4);
    m_category = new QComboBox;
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("Filter, e.g. 24 in");
    m_filter->setClearButtonEnabled(true);
    m_list = new QListWidget;
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize(QSize(kIcon, kIcon));
    m_list->setGridSize(QSize(kIcon + 24, kIcon + 44));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setWordWrap(true);
    m_list->setUniformItemSizes(true);
    m_list->setFocusPolicy(Qt::NoFocus);  // keys stay with the 3D view
    auto* hint = new QLabel("Click a part, then click in the model where its back-left corner goes. "
                            "Left/Right arrow turn it, Esc cancels.");
    hint->setWordWrap(true);
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton("Add selection...");
    add->setToolTip("Save the selected objects as a part of your own library");
    auto* folder = new QPushButton("Open folder");
    folder->setToolTip("Your own library folder: delete or rename parts there, or copy in .evc files");
    for (QPushButton* b : {add, folder}) b->setFocusPolicy(Qt::NoFocus);
    buttons->addWidget(add);
    buttons->addWidget(folder);
    lay->addWidget(m_category);
    lay->addWidget(m_filter);
    lay->addWidget(m_list, 1);
    lay->addWidget(hint);
    lay->addLayout(buttons);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(body);
    setMinimumWidth(2 * (kIcon + 24) + 30);

    connect(m_category, &QComboBox::currentIndexChanged, this, [this] { showCategory(); });
    connect(m_filter, &QLineEdit::textChanged, this, [this] { showCategory(); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) { emit partChosen(it->data(Qt::UserRole).toString()); });
    connect(add, &QPushButton::clicked, this, [this] { emit addSelectionRequested(); });
    connect(folder, &QPushButton::clicked, this, [] {
        std::error_code ec;
        fs::create_directories(textutil::pathFromUtf8(userRoot()), ec);
        QDesktopServices::openUrl(QUrl::fromLocalFile(qs(userRoot())));
    });
    refresh();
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

    const QString current = m_category->currentText();
    m_category->blockSignals(true);
    m_category->clear();
    for (const auto& kv : m_parts) m_category->addItem(qs(kv.first));
    const int keep = m_category->findText(current);
    m_category->setCurrentIndex(keep >= 0 ? keep : 0);
    m_category->blockSignals(false);
    showCategory();
}

void LibraryPanel::showCategory() {
    m_list->clear();
    const auto it = m_parts.find(m_category->currentText().toStdString());
    if (it == m_parts.end()) return;
    const QStringList words = m_filter->text().split(' ', Qt::SkipEmptyParts);
    for (const std::string& path : it->second) {
        const QString name = qs(textutil::pathFromUtf8(path).stem().u8string());
        bool match = true;
        for (const QString& w : words) match = match && name.contains(w, Qt::CaseInsensitive);
        if (!match) continue;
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
        item->setToolTip(name);
        m_list->addItem(item);
    }
}
