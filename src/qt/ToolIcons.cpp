#include "qt/ToolIcons.h"

#include "app/IconArt.h"

#include <QPainter>
#include <QPixmap>
#include <QPolygonF>

namespace {

// Paints the shared icon drawings (app/IconArt) with QPainter.
class QtIconSink : public IconSink {
public:
    explicit QtIconSink(QPainter& p) : m_p(p) {}
    void fill(const std::vector<IconPt>& poly, IconColor c) override {
        m_p.setPen(Qt::NoPen);
        m_p.setBrush(QColor(c.r, c.g, c.b, c.a));
        m_p.drawPolygon(toQt(poly), Qt::WindingFill);
    }
    void stroke(const std::vector<IconPt>& pts, bool closed, IconColor c, float width) override {
        m_p.setPen(QPen(QColor(c.r, c.g, c.b, c.a), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        m_p.setBrush(Qt::NoBrush);
        if (closed) m_p.drawPolygon(toQt(pts));
        else m_p.drawPolyline(toQt(pts));
    }

private:
    static QPolygonF toQt(const std::vector<IconPt>& pts) {
        QPolygonF q;
        q.reserve(int(pts.size()));
        for (const IconPt& p : pts) q << QPointF(p.x, p.y);
        return q;
    }
    QPainter& m_p;
};

}  // namespace

QIcon toolIcon(const QString& id) {
    const std::string key = id.toStdString();
    if (!hasToolIcon(key)) return QIcon();
    QIcon icon;
    for (int px : {16, 24, 32, 48, 64}) {
        QPixmap pm(px, px);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(px / 32.0, px / 32.0);
        QtIconSink sink(p);
        drawToolIcon(key, sink);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}
