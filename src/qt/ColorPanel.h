#pragma once

#include <QColor>
#include <QWidget>
#include <QList>

class QLabel;
class QLineEdit;
class QSpinBox;
class QGridLayout;
class QHBoxLayout;
class QPushButton;

namespace colorpanel {
class SvSquare;
class HueBar;
class Body;
}  // namespace colorpanel

// The paint color, chosen in a narrow panel beside the 3D view (instead of a dialog over it): a preview with its
// hex code, a saturation / brightness square with a hue bar, red / green / blue boxes, Pick Screen Color (click any
// point on the screen, the model included), basic colors and the colors used last.
//
// The paint color only changes when a choice is finished: when the mouse is released in the square or the bar, when
// a swatch is clicked, when a number or hex code is entered, or when the screen pick is clicked. Dragging moves the
// panel's own preview only; moving over the screen while picking changes nothing.
class ColorPanel : public QWidget {
    Q_OBJECT
public:
    explicit ColorPanel(QWidget* parent = nullptr);

    void setColor(const QColor& c);  // show a color (the current paint color) without emitting colorChosen
    QColor color() const { return m_color; }

signals:
    void colorChosen(const QColor& c);

private:
    // Update the preview and the fields. `hue` (0..1) when known (from the square or the bar), else from the color.
    void display(const QColor& c, double hue = -1.0);
    void commit();                                               // the current color becomes the paint color
    void startPicking();
    void finishPicking(bool take, const QPoint& globalPos);
    void addRecent(const QColor& c);

    QColor m_color;
    colorpanel::Body* m_body = nullptr;
    colorpanel::SvSquare* m_square = nullptr;
    colorpanel::HueBar* m_hue = nullptr;
    QLabel* m_preview = nullptr;
    QLineEdit* m_hex = nullptr;
    QSpinBox* m_r = nullptr;
    QSpinBox* m_g = nullptr;
    QSpinBox* m_b = nullptr;
    QPushButton* m_pick = nullptr;
    QLabel* m_pickHint = nullptr;
    QHBoxLayout* m_recentRow = nullptr;
    QList<QColor> m_recent;
    bool m_updating = false;
};
