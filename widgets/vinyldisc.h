#pragma once

#include <QPainter>

// In a 100-unit square with a three-unit margin. The highlights stay fixed
// while the printed label and groove breaks turn with the record.
inline void drawVinylDisc(QPainter& paint, QPointF spindle, const QColor& accent, const QColor& ink,
                          bool printed, qreal angle)
{
    paint.save();
    paint.translate(spindle);
    QLinearGradient vinyl(-22, -42, 32, 38);
    vinyl.setColorAt(0, QColor("#1D1D20"));
    vinyl.setColorAt(0.45, QColor("#414044"));
    vinyl.setColorAt(0.72, QColor("#242326"));
    vinyl.setColorAt(1, QColor("#171719"));
    paint.setPen(QPen(QColor(255, 255, 255, 62), 1.2));
    paint.setBrush(vinyl);
    paint.drawEllipse(QPointF(), 47, 47);
    paint.setPen(QPen(QColor(255, 255, 255, 44), 1.2));
    paint.setBrush(Qt::NoBrush);
    for (int radius : {26, 34, 42})
        paint.drawEllipse(QPointF(), radius, radius);
    if (printed) {
        paint.rotate(angle);
        paint.setPen(QPen(QColor(255, 255, 255, 130), 2.2, Qt::SolidLine, Qt::RoundCap));
        paint.drawArc(QRectF(-38, -38, 76, 76), 35 * 16, 48 * 16);
        paint.setPen(QPen(QColor(255, 255, 255, 100), 1.8, Qt::SolidLine, Qt::RoundCap));
        paint.drawArc(QRectF(-30, -30, 60, 60), 210 * 16, 28 * 16);
    }
    paint.setPen(Qt::NoPen);
    paint.setBrush(accent.lighter(135));
    paint.drawEllipse(QPointF(), 16, 16);
    if (printed) {
        paint.setBrush(accent);
        paint.drawPie(QRectF(-16, -16, 32, 32), 0, 180 * 16);
        paint.setBrush(ink);
        paint.drawRoundedRect(QRectF(-5, -11, 10, 3), 1.5, 1.5);
    }
    paint.setBrush(QColor("#242326"));
    paint.drawEllipse(QPointF(), 4, 4);
    paint.restore();
}

inline void drawSleevedRecord(QPainter& p, QColor accent, qreal phase, bool dark, qreal reveal = 1.0)
{
    // The printed sleeve and the tone arm stay still as the label turns.
    p.save();
    p.translate(44*(1-reveal),0);
    p.rotate(-10*reveal);
    const QRectF sleeve(-108,-49,96,96);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(25,15,35,58)); p.drawRoundedRect(sleeve.translated(3,5),4,4);
    QLinearGradient paper(-102,-54,-58,57);
    paper.setColorAt(0,dark?QColor("#ffc480"):QColor("#ec8457"));
    paper.setColorAt(1,dark?QColor("#b7603b"):QColor("#9b3928"));
    p.setBrush(paper); p.drawRoundedRect(sleeve,4,4);
    p.save();
    p.setClipRect(sleeve.adjusted(2,2,-2,-2));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255,239,186,225),1.15));
    for (int i=0;i<13;++i) p.drawEllipse(QPointF(-71,7),8.+5*i,8.+5*i);
    p.restore();
    p.restore();
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(13,20,41,73));
    p.drawEllipse(QPointF(3,7),59,59);
    p.scale(1.26,1.26);
    drawVinylDisc(p,{},accent,QColor("#fff3d1"),true,phase*360.);
    p.restore();
    p.save();
    p.translate(59,-32);
    p.rotate(-26*(1-reveal));
    p.translate(-59,32);
    p.setPen(QPen(QColor(31,32,44,115),7.,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    const QPolygonF arm{{59,-32},{50,10},{37,20}};
    p.drawPolyline(arm.translated(1,2));
    p.setPen(QPen(QColor("#f6d8a4"),3.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.drawPolyline(arm);
    p.setBrush(QColor("#464044")); p.drawEllipse(QPointF(59,-32),6,6);
    p.save(); p.translate(36,21); p.rotate(-31);
    p.setPen(QPen(QColor(255,240,211,230),1));
    p.setBrush(QColor("#bc563a")); p.drawRoundedRect(QRectF(-8,-4,16,8),1.6,1.6);
    p.restore();
    p.restore();
}
