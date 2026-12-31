#ifndef DUOTONEICONRENDERER_H
#define DUOTONEICONRENDERER_H

#include <QPalette>
#include <QPixmap>
#include <QSize>
#include <QString>

class DuotoneIconRenderer final
{
public:
    static QString stemFromLegacyPath(const QString& iconPath);
    static bool paintHomeSymbol(QPainter& painter, const QRectF& bounds, const QString& stem,
                                const QColor& ink, qreal phase, qreal strength);
    static QPixmap render(const QString& stem,
                          const QSize& logicalSize,
                          const QPalette& palette,
                          qreal devicePixelRatio = 1.0);
};

#endif // DUOTONEICONRENDERER_H
