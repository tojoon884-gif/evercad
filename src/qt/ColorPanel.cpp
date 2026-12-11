#include "qt/ColorPanel.h"

#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace colorpanel {

// Saturation (x) and value (y, bright at the top) for the current hue.
class SvSquare : public QWidget {
public:
    std::function<void(double s, double v)> changing;  // while dragging: preview only
    std::function<void()> released;                    // the drag ended: commit

    SvSquare() {
        setObjectName("svSquare");
        setMinimumSize(160, 120);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(130);
        setCursor(Qt::CrossCursor);
    }
    double hue() const { return m_hue; }
    double sat() const { return m_s; }
    double val() const { return m_v; }
    void set(double hue, double s, double v) {
        if (hue != m_hue) m_img = QImage();
        m_hue = hue;
        m_s = s;
        m_v = v;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (m_img.size() != size()) m_img = QImage();
        if (m_img.isNull()) {
            m_img = QImage(size(), QImage::Format_RGB32);
            for (int y = 0; y < height(); ++y)
                for (int x = 0; x < width(); ++x)
                    m_img.setPixel(x, y, QColor::fromHsvF(float(std::max(0.0, m_hue)), float(x) / float(std::max(1, width() - 1)),
                                                          1.f - float(y) / float(std::max(1, height() - 1)))
                                             .rgb());
        }
        QPainter p(this);
        p.drawImage(0, 0, m_img);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF c(m_s * (width() - 1), (1 - m_v) * (height() - 1));
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(c, 5, 5);
        p.setPen(QPen(Qt::black, 1));
        p.drawEllipse(c, 6.5, 6.5);
    }
    void mousePressEvent(QMouseEvent* e) override { drag(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::LeftButton) drag(e->position());
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        if (released) released();
    }

private:
    void drag(const QPointF& pos) {
        m_s = std::clamp(pos.x() / std::max(1, width() - 1), 0.0, 1.0);
        m_v = 1.0 - std::clamp(pos.y() / std::max(1, height() - 1), 0.0, 1.0);
        update();
        if (changing) changing(m_s, m_v);
    }
    double m_hue = 0, m_s = 0, m_v = 0;
    QImage m_img;
};

// Hue, left (red) to right.
class HueBar : public QWidget {
public:
    std::function<void(double hue)> changing;
    std::function<void()> released;

    HueBar() {
        setObjectName("hueBar");
        setFixedHeight(18);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
    }
    void set(double hue) {
        m_hue = hue;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        QLinearGradient g(0, 0, width(), 0);
        for (int i = 0; i <= 6; ++i) g.setColorAt(i / 6.0, QColor::fromHsvF(float(i % 6) / 6.f, 1.f, 1.f));
        p.fillRect(rect().adjusted(0, 3, 0, -3), g);
        const double x = std::max(0.0, m_hue) * (width() - 1);
        p.setPen(QPen(Qt::black, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(x - 3, 0.5, 6, height() - 1));
    }
    void mousePressEvent(QMouseEvent* e) override { drag(e->position().x()); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::LeftButton) drag(e->position().x());
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        if (released) released();
    }

private:
    void drag(double x) {
        m_hue = std::clamp(x / std::max(1, width() - 1), 0.0, 0.9999);
        update();
        if (changing) changing(m_hue);
    }
    double m_hue = 0;
};

// The panel's content. While picking a screen color it holds the mouse and keyboard grab.
class Body : public QWidget {
public:
    std::function<void(const QPoint&)> picked;  // left click while picking (global position)
    std::function<void()> cancelled;            // Esc or another button while picking
    bool picking = false;

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (!picking) return QWidget::mousePressEvent(e);
        if (e->button() == Qt::LeftButton && picked) picked(e->globalPosition().toPoint());
        else if (cancelled) cancelled();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (picking && e->key() == Qt::Key_Escape && cancelled) cancelled();
        else QWidget::keyPressEvent(e);
    }
};

}  // namespace colorpanel

using namespace colorpanel;

namespace {

QToolButton* swatch(const QColor& c, int size = 22) {
    auto* b = new QToolButton;
    b->setFixedSize(size, size);
    b->setFocusPolicy(Qt::NoFocus);
    b->setToolTip(c.name().toUpper());
    b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid #888; border-radius: 2px; }"
                             "QToolButton:hover { border: 2px solid #222; }")
                         .arg(c.name()));
    return b;
}

// Basic colors: neutrals, strong colors, and soft / material tones (wood, stone) that suit models.
const char* const kBasic[] = {
    "#ffffff", "#e6e6e6", "#bfbfbf", "#8c8c8c", "#595959", "#262626", "#000000", "#f5f0e6",
    "#e74c3c", "#e67e22", "#f1c40f", "#2ecc71", "#1abc9c", "#3498db", "#1a5fb4", "#9b59b6",
    "#c0392b", "#d35400", "#b7950b", "#27ae60", "#16a085", "#2874a6", "#1b2631", "#76448a",
    "#deb887", "#c19a6b", "#a0522d", "#8b5a2b", "#5d4037", "#b0a89a", "#8a8d91", "#6b8e23",
};

}  // namespace

ColorPanel::ColorPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("paintColor");
    m_body = new Body;
    auto* lay = new QVBoxLayout(m_body);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(6);

    auto* top = new QHBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(56, 40);
    m_preview->setFrameShape(QFrame::Box);
    m_hex = new QLineEdit;
    m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression("#?[0-9A-Fa-f]{0,6}"), m_hex));
    m_hex->setToolTip("Hex code, e.g. #1A5FB4; Enter applies it");
    top->addWidget(m_preview);
    top->addWidget(m_hex, 1);
    lay->addLayout(top);

    m_square = new SvSquare;
    m_hue = new HueBar;
    lay->addWidget(m_square);
    lay->addWidget(m_hue);

    auto* rgb = new QHBoxLayout;
    for (auto [label, box] : {std::pair<const char*, QSpinBox**>{"R", &m_r}, {"G", &m_g}, {"B", &m_b}}) {
        *box = new QSpinBox;
        (*box)->setRange(0, 255);
        (*box)->setKeyboardTracking(false);  // apply when Enter is pressed or the box is left, not per digit
        rgb->addWidget(new QLabel(label));
        rgb->addWidget(*box, 1);
    }
    lay->addLayout(rgb);

    m_pick = new QPushButton("Pick Screen Color");
    m_pick->setToolTip("Then click any point on the screen (the model too) to take its color. Esc cancels.");
    m_pick->setFocusPolicy(Qt::NoFocus);
    lay->addWidget(m_pick);
    m_pickHint = new QLabel("Click a point on the screen to take its color, Esc cancels.");
    m_pickHint->setWordWrap(true);
    m_pickHint->setStyleSheet("color: #1a5fb4; font-weight: bold;");
    m_pickHint->hide();
    lay->addWidget(m_pickHint);

    lay->addWidget(new QLabel("Basic colors"));
    auto* grid = new QGridLayout;
    grid->setSpacing(3);
    int i = 0;
    for (const char* name : kBasic) {
        const QColor c(name);
        QToolButton* b = swatch(c);
        connect(b, &QToolButton::clicked, this, [this, c] {
            display(c);
            commit();
        });
        grid->addWidget(b, i / 8, i % 8);
        ++i;
    }
    lay->addLayout(grid);
    lay->addWidget(new QLabel("Recent"));
    m_recentRow = new QHBoxLayout;
    m_recentRow->setSpacing(3);
    m_recentRow->addStretch(1);
    lay->addLayout(m_recentRow);
    lay->addStretch(1);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(m_body);

    // Dragging only previews; releasing applies.
    m_square->changing = [this](double s, double v) {
        const double h = m_square->hue();
        display(QColor::fromHsvF(float(h), float(s), float(v)), h);
    };
    m_square->released = [this] { commit(); };
    m_hue->changing = [this](double h) {
        display(QColor::fromHsvF(float(h), float(m_square->sat()), float(m_square->val())), h);
    };
    m_hue->released = [this] { commit(); };
    for (QSpinBox* box : {m_r, m_g, m_b})
        connect(box, &QSpinBox::valueChanged, this, [this] {
            if (m_updating) return;
            display(QColor(m_r->value(), m_g->value(), m_b->value()));
            commit();
        });
    connect(m_hex, &QLineEdit::editingFinished, this, [this] {
        if (!m_hex->isModified()) return;  // left without typing (or the panel is closing): nothing to apply
        m_hex->setModified(false);
        QString t = m_hex->text().trimmed();
        if (!t.startsWith('#')) t.prepend('#');
        const QColor c(t);
        if (t.size() == 7 && c.isValid()) {
            display(c);
            commit();
        } else {
            display(m_color);
        }
    });
    connect(m_pick, &QPushButton::clicked, this, [this] { startPicking(); });
    m_body->picked = [this](const QPoint& p) { finishPicking(true, p); };
    m_body->cancelled = [this] { finishPicking(false, QPoint()); };

    display(QColor(231, 76, 60));
}

void ColorPanel::setColor(const QColor& c) { display(c); }

void ColorPanel::display(const QColor& c, double hue) {
    // The hue of a gray is undefined: keep the one the square and the bar show.
    if (hue < 0) hue = c.hsvHueF() >= 0 ? c.hsvHueF() : m_square->hue();
    m_color = c;
    m_updating = true;
    m_preview->setStyleSheet(QString("background: %1; border: 1px solid #555;").arg(c.name()));
    m_hex->setText(c.name().toUpper());
    m_r->setValue(c.red());
    m_g->setValue(c.green());
    m_b->setValue(c.blue());
    m_square->set(hue, std::max(0.f, c.hsvSaturationF()), std::max(0.f, c.valueF()));
    m_hue->set(hue);
    m_updating = false;
}

void ColorPanel::commit() {
    addRecent(m_color);
    emit colorChosen(m_color);
}

void ColorPanel::addRecent(const QColor& c) {
    m_recent.removeAll(c);
    m_recent.prepend(c);
    while (m_recent.size() > 8) m_recent.removeLast();
    while (QLayoutItem* it = m_recentRow->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    for (const QColor& r : m_recent) {
        QToolButton* b = swatch(r);
        connect(b, &QToolButton::clicked, this, [this, r] {
            display(r);
            commit();
        });
        m_recentRow->addWidget(b);
    }
    m_recentRow->addStretch(1);
}

void ColorPanel::startPicking() {
    m_body->picking = true;
    m_pick->setEnabled(false);
    m_pickHint->show();
    m_body->grabMouse(Qt::CrossCursor);
    m_body->grabKeyboard();
}

void ColorPanel::finishPicking(bool take, const QPoint& globalPos) {
    m_body->releaseMouse();
    m_body->releaseKeyboard();
    m_body->picking = false;
    m_pick->setEnabled(true);
    m_pickHint->hide();
    if (!take) return;
    QScreen* screen = QGuiApplication::screenAt(globalPos);
    if (!screen) return;
    const QRect g = screen->geometry();
    const QImage px = screen->grabWindow(0, globalPos.x() - g.x(), globalPos.y() - g.y(), 1, 1).toImage();
    if (px.isNull()) return;
    display(px.pixelColor(0, 0));
    commit();
}
