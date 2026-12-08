#include "appicon.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPixmap>
#include <QPointF>
#include <QRectF>

namespace {

QPixmap render(int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const qreal s = size;

    QLinearGradient g(0, 0, s, s);
    g.setColorAt(0.0, QColor(0x25, 0x63, 0xEB));
    g.setColorAt(1.0, QColor(0x06, 0xB6, 0xD4));

    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(QRectF(0, 0, s, s), s * 0.22, s * 0.22);

    QPen pen(Qt::white);
    pen.setWidthF(s * 0.075);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);

    const qreal yTop    = s * 0.39;
    const qreal yBottom = s * 0.63;
    const qreal xLeft   = s * 0.24;
    const qreal xRight  = s * 0.76;
    const qreal head    = s * 0.10;

    // 上箭头：向右
    p.drawLine(QPointF(xLeft, yTop), QPointF(xRight, yTop));
    p.drawLine(QPointF(xRight, yTop), QPointF(xRight - head, yTop - head));
    p.drawLine(QPointF(xRight, yTop), QPointF(xRight - head, yTop + head));

    // 下箭头：向左
    p.drawLine(QPointF(xRight, yBottom), QPointF(xLeft, yBottom));
    p.drawLine(QPointF(xLeft, yBottom), QPointF(xLeft + head, yBottom - head));
    p.drawLine(QPointF(xLeft, yBottom), QPointF(xLeft + head, yBottom + head));

    p.end();
    return pm;
}

} // namespace

QIcon AppIcon::create(int size)
{
    QIcon icon;
    if (size <= 0)
        size = 256;
    for (int px : {16, 24, 32, 48, 64, 128, 256}) {
        if (px > size && !icon.isNull())
            continue;
        icon.addPixmap(render(px));
    }
    if (icon.isNull())
        icon.addPixmap(render(size));
    return icon;
}