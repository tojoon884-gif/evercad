#include "qt/StairDialog.h"

#include "core/Units.h"
#include "tools/StairTool.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

// The stair seen from above: landings, the flights with a line at every riser, an UP arrow, and the placement point.
class PlanView : public QWidget {
public:
    PlanView() { setMinimumSize(300, 300); }
    void setInfo(const StairDesignInfo& info) {
        m_info = info;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(250, 250, 252));
        p.setPen(QColor(210, 214, 222));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        if (!m_info.ok()) {
            p.setPen(QColor(170, 40, 40));
            p.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, "No stair: see the message below.");
            return;
        }
        const float w0 = m_info.hi.x() - m_info.lo.x(), h0 = m_info.hi.y() - m_info.lo.y();
        const float margin = 28.f;
        const float scale = std::min((width() - 2 * margin) / std::max(w0, 1e-3f), (height() - 2 * margin) / std::max(h0, 1e-3f));
        const float ox = (width() - w0 * scale) / 2, oy = (height() - h0 * scale) / 2;
        auto map = [&](const Vec3& v) {  // model x right, model y up the screen
            return QPointF(ox + (v.x() - m_info.lo.x()) * scale, oy + (m_info.hi.y() - v.y()) * scale);
        };
        const StairPlan& plan = m_info.plan;
        const float w = m_info.spec.width;
        for (const StairLanding& l : plan.landings) {
            QPolygonF poly;
            for (const Vec3& c : l.outline) poly << map(c);
            p.setPen(QPen(QColor(90, 80, 60), 1.5));
            p.setBrush(QColor(232, 218, 190));
            p.drawPolygon(poly);
            p.setPen(QColor(110, 95, 70));
            p.drawText(poly.boundingRect(), Qt::AlignCenter, "Landing");
        }
        for (const StairFlight& f : plan.flights) {
            const Vec3 left(-f.dir.y() * w / 2, f.dir.x() * w / 2, 0), a(f.start.x(), f.start.y(), 0);
            QPolygonF poly;
            for (const Vec3& c : {a - left, a - left + f.dir * f.run, a + left + f.dir * f.run, a + left}) poly << map(c);
            p.setPen(QPen(QColor(90, 80, 60), 1.5));
            p.setBrush(QColor(214, 190, 150));
            p.drawPolygon(poly);
            p.setPen(QPen(QColor(120, 100, 70), 1));
            for (int i = 1; i <= f.treads; ++i) {  // the nosing of each tread
                const Vec3 c = a + f.dir * (f.tread * float(i));
                p.drawLine(map(c - left), map(c + left));
            }
        }
        // UP: an arrow along the flights, from the first riser to the top.
        QPainterPath path;
        for (size_t i = 0; i < plan.flights.size(); ++i) {
            const StairFlight& f = plan.flights[i];
            const Vec3 a(f.start.x(), f.start.y(), 0);
            const Vec3 b = a + f.dir * f.run;
            if (i == 0) path.moveTo(map(a + f.dir * (f.tread * 0.4f)));
            else path.lineTo(map(a - f.dir * (w / 2)));
            path.lineTo(map(i + 1 == plan.flights.size() ? b - f.dir * (f.tread * 0.4f) : b + f.dir * (w / 2)));
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(30, 80, 200), 2));
        p.drawPath(path);
        const QPointF tip = path.currentPosition();
        const StairFlight& last = plan.flights.back();
        const QPointF back = map(Vec3(0, 0, 0)) - map(last.dir * (w * 0.18f));  // a short step back along the last flight
        const QPointF side(-back.y() * 0.5, back.x() * 0.5);
        p.setBrush(QColor(30, 80, 200));
        p.drawPolygon(QPolygonF() << tip << tip + back + side << tip + back - side);
        p.drawText(map(Vec3(plan.flights[0].start.x(), plan.flights[0].start.y(), 0)) + QPointF(6, -6), "UP");
        // The placement point: the first riser's left corner.
        const QPointF o = map(Vec3(0, 0, 0));
        p.setPen(QPen(QColor(20, 140, 60), 2));
        p.setBrush(QColor(40, 190, 90));
        p.drawEllipse(o, 4.5, 4.5);
    }

private:
    StairDesignInfo m_info;
};

// A length for a field, exact enough to read back unchanged: inches to the 1/16 (with feet from a foot up in the
// feet-and-inches unit), or whole millimeters. (formatLength rounds 7 3/4" to 7.8", which would change the value.)
QString fieldText(float meters) {
    const Unit u = currentUnit();
    if (u == Unit::Feet || u == Unit::FeetInches || u == Unit::Inches) {
        const long sixteenths = std::lround(double(meters) / 0.0254 * 16.0);
        if (u == Unit::Inches || sixteenths < 12 * 16) return qs(formatSize(meters));
        const long feet = sixteenths / (12 * 16);
        return QString("%1' %2").arg(feet).arg(qs(formatSize(float(double(sixteenths - feet * 12 * 16) / 16.0 * 0.0254))));
    }
    return qs(formatSize(meters));
}

QLineEdit* lengthField(float meters) {
    auto* e = new QLineEdit(fieldText(meters));
    e->setMinimumWidth(110);
    return e;
}

bool readLength(QLineEdit* e, float& out) {
    double m = 0;
    const bool ok = parseLength(e->text().trimmed().toStdString(), m) && m >= 0;
    e->setStyleSheet(ok ? QString() : QString("QLineEdit { background: #ffd8d8; }"));
    if (ok) out = float(m);
    return ok;
}

}  // namespace

StairDialogResult runStairDialog(QWidget* parent, StairSettings& s) {
    QDialog dlg(parent);
    dlg.setWindowTitle("Stair Design");
    auto* top = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;
    left->addLayout(form);
    top->addLayout(left, 0);

    StairDesign d = s.design;
    auto* shape = new QComboBox;
    shape->addItems({"Straight", "L-shaped (corner landing)", "U-shaped (half landing)"});
    shape->setCurrentIndex(int(d.shape));
    auto* turn = new QComboBox;
    turn->addItems({"Left", "Right"});
    turn->setCurrentIndex(d.turnLeft ? 0 : 1);
    auto* rise = lengthField(d.rise);
    auto* width = lengthField(d.width);
    auto* maxRiser = lengthField(d.maxRiser);
    auto* tread = lengthField(d.tread);
    auto* first = new QSpinBox;
    first->setRange(0, 99);
    first->setSpecialValueText("Auto (half)");
    first->setValue(d.firstFlightRisers);
    auto* gap = lengthField(d.gap);
    auto* minTread = lengthField(s.minTread);
    auto* side = new QComboBox;
    side->addItems({"Left side", "Middle", "Right side"});
    side->setCurrentIndex(std::clamp(s.align, 0, 2));

    form->addRow("Shape:", shape);
    form->addRow("Turns (walking up):", turn);
    form->addRow("Floor to floor:", rise);
    form->addRow("Width:", width);
    form->addRow("Maximum riser:", maxRiser);
    form->addRow("Tread depth:", tread);
    form->addRow("Risers to the landing:", first);
    form->addRow("Gap between flights:", gap);
    form->addRow("Warn for treads under:", minTread);
    form->addRow("Drawing: path on the stair's", side);
    auto* note = new QLabel("Lengths are in the model's unit unless you add one (36, 3', 2.7m, 7 3/4\"). "
                            "The drawing tool (Tools > Stair) uses the width and the maximum riser.");
    note->setWordWrap(true);
    note->setStyleSheet("color: #666;");
    left->addWidget(note);
    auto* summary = new QLabel;
    summary->setWordWrap(true);
    summary->setTextFormat(Qt::RichText);
    summary->setMinimumHeight(120);
    summary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    left->addWidget(summary, 1);

    auto* plan = new PlanView;
    top->addWidget(plan, 1);

    auto* buttons = new QDialogButtonBox;
    QPushButton* place = buttons->addButton("Place in Model", QDialogButtonBox::AcceptRole);
    QPushButton* draw = buttons->addButton("Draw with Stair Tool", QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    place->setDefault(true);
    place->setToolTip("Close and place this stair with a click (Left / Right turn it).");
    draw->setToolTip("Close and keep the width and maximum riser for drawing a stair with clicks.");
    left->addWidget(buttons);

    bool fieldsOk = true;
    auto refresh = [&] {
        fieldsOk = true;
        StairDesign n = d;
        n.shape = StairShape(shape->currentIndex());
        n.turnLeft = turn->currentIndex() == 0;
        n.firstFlightRisers = first->value();
        float mt = s.minTread;
        QStringList bad;
        auto read = [&](QLineEdit* e, float& v, const char* name) {
            if (!readLength(e, v)) bad << name, fieldsOk = false;
        };
        read(rise, n.rise, "floor to floor");
        read(width, n.width, "width");
        read(maxRiser, n.maxRiser, "maximum riser");
        read(tread, n.tread, "tread depth");
        read(gap, n.gap, "gap");
        read(minTread, mt, "tread warning");
        const bool turned = n.shape != StairShape::Straight;
        turn->setEnabled(turned);
        first->setEnabled(turned);
        gap->setEnabled(n.shape == StairShape::U);
        d = n;
        QString html;
        if (!fieldsOk) {
            html = "<span style='color:#b02020'>Not a length: " + bad.join(", ") + "</span>";
            plan->setInfo(StairDesignInfo{"bad field"});
        } else {
            const StairDesignInfo info = designStair(n);
            plan->setInfo(info);
            std::vector<std::string> warnings;
            const std::vector<std::string> lines = stairDesignSummary(n, info, mt, &warnings);
            const QString color = info.ok() ? "#202020" : "#b02020";
            for (const std::string& l : lines) html += "<div style='color:" + color + "'>" + qs(l).toHtmlEscaped() + "</div>";
            for (const std::string& w : warnings) html += "<div style='color:#b06000'>&#9888; " + qs(w).toHtmlEscaped() + "</div>";
            if (info.ok() && warnings.empty()) html += "<div style='color:#207020'>&#10003; Within the usual rules.</div>";
            fieldsOk = info.ok();
            if (fieldsOk) s.minTread = mt, s.align = side->currentIndex();
        }
        summary->setText(html);
        place->setEnabled(fieldsOk);
    };
    for (QLineEdit* e : {rise, width, maxRiser, tread, gap, minTread}) QObject::connect(e, &QLineEdit::textChanged, &dlg, refresh);
    QObject::connect(shape, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(turn, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(side, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(first, &QSpinBox::valueChanged, &dlg, refresh);

    StairDialogResult result = StairDialogResult::Cancel;
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        result = StairDialogResult::Place;
        dlg.accept();
    });
    QObject::connect(draw, &QPushButton::clicked, &dlg, [&] {
        result = StairDialogResult::Draw;
        dlg.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    const StairSettings before = s;
    refresh();
    dlg.resize(820, 520);
    if (dlg.exec() != QDialog::Accepted || result == StairDialogResult::Cancel) {
        s = before;
        return StairDialogResult::Cancel;
    }
    if (result == StairDialogResult::Draw && !fieldsOk) {  // keep what can be kept: width and riser for drawing
        float w = 0, r = 0;
        if (readLength(width, w) && w > 0.1f) d.width = w;
        if (readLength(maxRiser, r) && r > 0.02f) d.maxRiser = r;
    }
    s.design = d;
    s.align = side->currentIndex();
    return result;
}
