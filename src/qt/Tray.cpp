#include "qt/Tray.h"

#include <QMainWindow>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

Tray::Tray(QWidget* parent) : QDockWidget("Default Tray", parent) {
    setObjectName("defaultTray");
    setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    m_body = new QWidget;
    m_column = new QVBoxLayout(m_body);
    m_column->setContentsMargins(0, 0, 0, 0);
    m_column->setSpacing(1);
    m_column->addStretch(1);  // takes the height when no growing panel is open
    // In a scroll area, so the open panels never make the main window taller than the screen.
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setWidget(m_body);
    setWidget(m_scroll);
}

void Tray::addSection(const QString& title, QWidget* content, bool grows, bool open) {
    auto* header = new QToolButton;
    header->setText(title);
    header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header->setFocusPolicy(Qt::NoFocus);
    header->setAutoRaise(false);
    header->setToolTip("Click to fold or open this panel");
    header->setStyleSheet(
        "QToolButton { text-align: left; font-weight: bold; padding: 4px 6px; border: none;"
        " border-top: 1px solid #c8ccd2; background: #e4e7ec; }"
        "QToolButton:hover { background: #d6dbe3; }");
    // The tray keeps the width of its widest panel, folded or not, so folding never resizes the 3D view.
    m_body->setMinimumWidth(std::max(m_body->minimumWidth(), std::max(content->minimumSizeHint().width(), content->minimumWidth())));
    m_scroll->setMinimumWidth(m_body->minimumWidth() + m_scroll->verticalScrollBar()->sizeHint().width());
    const int at = m_column->count() - 1;  // before the final stretch
    m_column->insertWidget(at, header);
    m_column->insertWidget(at + 1, content);
    m_sections.push_back({title, header, content, grows});
    connect(header, &QToolButton::clicked, this, [this, title] { setOpen(title, !isOpen(title)); });
    apply(m_sections.back(), open);
    updateStretch();
}

void Tray::apply(Section& s, bool open) {
    s.content->setVisible(open);
    s.header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
}

void Tray::updateStretch() {
    bool anyGrowingOpen = false;
    for (const Section& s : m_sections) {
        const int i = m_column->indexOf(s.content);
        const bool growing = s.grows && s.content->isVisibleTo(this);
        m_column->setStretch(i, growing ? 1 : 0);
        anyGrowingOpen = anyGrowingOpen || growing;
    }
    m_column->setStretch(m_column->count() - 1, anyGrowingOpen ? 0 : 1);
}

void Tray::setOpen(const QString& title, bool open) {
    for (Section& s : m_sections)
        if (s.title == title && s.content->isVisibleTo(this) != open) {
            const int w = width();
            apply(s, open);
            updateStretch();
            // Keep the tray as wide as it was (the dock would otherwise follow the panels' size hints), so the
            // 3D view does not jump. Docked only; a floating tray keeps its own size anyway.
            if (auto* mw = qobject_cast<QMainWindow*>(parentWidget()); mw && !isFloating() && isVisible())
                QTimer::singleShot(0, this, [this, mw, w] { mw->resizeDocks({this}, {w}, Qt::Horizontal); });
            emit openChanged();
        }
}

bool Tray::isOpen(const QString& title) const {
    for (const Section& s : m_sections)
        if (s.title == title) return s.content->isVisibleTo(this);
    return false;
}

void Tray::reveal(const QString& title) {
    show();
    raise();
    setOpen(title, true);
}

QStringList Tray::openSections() const {
    QStringList out;
    for (const Section& s : m_sections)
        if (s.content->isVisibleTo(this)) out << s.title;
    return out;
}
