#include "duotoneiconrenderer.h"

#include <QApplication>
#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QVariant>
#include <QtGlobal>
#include <cmath>

namespace
{
QColor applicationThemeColor(const char* propertyName,
                             const QColor& fallback)
{
    if (!qApp)
    {
        return fallback;
    }

    const QColor color(qApp->property(propertyName).toString());
    return color.isValid() ? color : fallback;
}

QPixmap tintedMask(const QString& path,
                   const QSize& pixelSize,
                   const QColor& color)
{
    QPixmap mask(path);
    if (mask.isNull())
    {
        return {};
    }

    mask = mask.scaled(pixelSize,
                       Qt::IgnoreAspectRatio,
                       Qt::SmoothTransformation);
    QPainter painter(&mask);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(mask.rect(), color);
    return mask;
}

bool drawPlayerSymbol(QPainter& painter, const QString& stem, const QColor& ink,
                      qreal phase = 1.0, qreal strength = 1.0)
{
    // Timed accents return to the exact static paths at both ends of a gesture.
    const auto pulse = [phase, strength](qreal begin, qreal duration) {
        const qreal x = qBound(0.0, (phase - begin) / duration, 1.0);
        const qreal hill = 4 * x * (1 - x);
        return strength * hill * hill;
    };
    painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    if (stem == "speaker") {
        painter.drawRoundedRect(QRectF(4.5, 2, 15, 20), 3, 3);
        const qreal cone = 4.15 + 1.25 * pulse(0, 0.32) + 0.95 * pulse(0.34, 0.39);
        painter.drawEllipse(QPointF(12, 14), cone, cone);
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(12, 6), 0.85, 0.85);
    } else if (stem == "phone") {
        painter.drawRoundedRect(QRectF(5.5, 2, 13, 20), 2.5, 2.5);
        painter.drawLine(QPointF(10, 18.5), QPointF(14, 18.5));
        for (int i = 0; i < 2; ++i) {
            const qreal signal = pulse(0.08 + i * 0.13, 0.55);
            if (!signal) continue;
            QColor glow = ink;
            glow.setAlphaF(signal);
            painter.setPen(QPen(glow, 1.6, Qt::SolidLine, Qt::RoundCap));
            const qreal r = 2.3 + i * 3;
            painter.drawArc(QRectF(12 - r, 12 - r, 2 * r, 2 * r), 42 * 16, 96 * 16);
        }
    } else if (stem == "speed") {
        painter.drawArc(QRectF(2.5, 4, 19, 19), -30 * 16, 240 * 16);
        painter.save();
        painter.translate(12, 14);
        painter.rotate(-92 * pulse(0, 0.4) + 48 * pulse(0.30, 0.42) - 10 * pulse(0.67, 0.29));
        painter.translate(-12, -14);
        painter.drawLine(QPointF(12, 14), QPointF(16.5, 9));
        painter.restore();
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(12, 14), 1.4, 1.4);
    } else if (stem == "assistant") {
        QPainterPath outline;
        outline.moveTo(4, 20);
        outline.lineTo(5, 16);
        outline.cubicTo(-3, 4, 19, -2, 21, 10);
        outline.cubicTo(22, 16, 16, 20, 9, 18);
        outline.closeSubpath();
        painter.drawPath(outline);
        for (int i = 0; i < 3; ++i) {
            const qreal hop = pulse(0.1 * i, 0.33) + 0.6 * pulse(0.43 + 0.1 * i, 0.32);
            painter.drawPoint(QPointF(8 + i * 4, 11 - 3.1 * hop));
        }
    } else if (stem == "spectrum") {
        painter.drawLine(3, 10, 3, 14);
        painter.drawLine(7, 6, 7, 18);
        painter.drawLine(12, 3, 12, 21);
        painter.drawLine(17, 8, 17, 16);
        painter.drawLine(21, 10, 21, 14);
    } else if (stem == "playlist") {
        painter.drawLine(QPointF(3, 5), QPointF(18 - 5 * pulse(0, 0.4), 5));
        painter.drawLine(QPointF(3, 10), QPointF(11 - 4 * pulse(0.09, 0.4), 10));
        painter.drawLine(QPointF(3, 15), QPointF(8 - 3 * pulse(0.18, 0.4), 15));
        const qreal hop = pulse(0.08, 0.43) + 0.48 * pulse(0.48, 0.37);
        painter.translate(15, 17 - 2.4 * hop);
        painter.rotate(-16 * hop);
        painter.translate(-15, -17);
        painter.drawLine(17, 17, 17, 10);
        painter.drawLine(17, 10, 21, 9);
        painter.drawEllipse(QPointF(14.5, 17.5), 2.5, 2.0);
    } else if (stem == "servers") {
        for (int y : {4, 14}) {
            painter.drawRoundedRect(QRectF(3, y, 18, 6), 1.5, 1.5);
            const qreal ping = pulse(y == 4 ? 0.0 : 0.18, 0.53);
            if (ping > 0) painter.drawLine(QPointF(7, y + 3), QPointF(7 + 9 * ping, y + 3));
            else painter.drawPoint(7, y + 3);
        }
    } else if (stem == "play_2" || stem == "play3") {
        painter.setBrush(ink);
        painter.drawPolygon(QPolygonF{{7, 4.5}, {19, 12}, {7, 19.5}});
    } else if (stem == "play_on") {
        painter.setBrush(ink);
        painter.drawRoundedRect(QRectF(6, 5, 3, 14), 1, 1);
        painter.drawRoundedRect(QRectF(15, 5, 3, 14), 1, 1);
    } else if (stem == "like" || stem == "like_2" || stem == "like_3") {
        QPainterPath heart;
        heart.moveTo(12, 20);
        heart.cubicTo(7, 16, 3, 13, 3, 9);
        heart.cubicTo(3, 4, 9, 2, 12, 7);
        heart.cubicTo(15, 2, 21, 4, 21, 9);
        heart.cubicTo(21, 13, 17, 16, 12, 20);
        if (stem == "like_2") painter.setBrush(ink);
        painter.drawPath(heart);
    } else if (stem == "add") {
        painter.drawLine(4, 12, 20, 12);
        painter.drawLine(12, 4, 12, 20);
    } else {
        return false;
    }
    return true;
}
}

bool DuotoneIconRenderer::paintHomeSymbol(QPainter& painter, const QRectF& bounds, const QString& stem,
                                          const QColor& ink, qreal phase, qreal strength)
{
    // Draw in logical coordinates. Avoid stretching the raster assets or
    // inserting a separate cache entry for every intermediate pose.
    painter.save();
    painter.translate(bounds.topLeft());
    painter.scale(bounds.width() / 24.0, bounds.height() / 24.0);
    painter.setPen(QPen(ink, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    bool painted = true;
    if (stem == "Email") {
        painter.drawRoundedRect(QRectF(2.5, 5, 19, 14), 2, 2);
        const auto flap = strength * 6.5 * std::pow(std::sin(3.14159265 * phase), 2);
        painter.drawPolyline(QPolygonF{{3.5, 6.5}, {12, 13.2 - flap}, {20.5, 6.5}});
    } else if (stem == "skin") {
        QPainterPath shirt;
        shirt.moveTo(8.5, 3);
        shirt.cubicTo(9, 7, 15, 7, 15.5, 3);
        for (auto point : QPolygonF{{18.5, 4}, {22, 8.5}, {19, 12}, {17.5, 10.8},
                                    {17.5, 20.5}, {6.5, 20.5}, {6.5, 10.8}, {5, 12}, {2, 8.5}, {5.5, 4}})
            shirt.lineTo(point);
        shirt.closeSubpath();
        painter.drawPath(shirt);
    } else if (stem == "settings") {
        painter.translate(12, 12);
        painter.drawEllipse(QPointF(), 3.2, 3.2);
        QPolygonF gear;
        for (int i = 0; i < 8; ++i) {
            const auto turn = QTransform().rotate(i * 45);
            for (auto point : QPolygonF{{-2.5, -7.3}, {-1.7, -10}, {1.7, -10}, {2.5, -7.3}})
                gear << turn.map(point);
        }
        painter.drawPolygon(gear);
    } else if (stem == "download" || stem == "upload") {
        painter.drawPolyline(QPolygonF{{3, 15}, {3, 20}, {21, 20}, {21, 15}});
        const bool up = stem == "upload";
        const auto lift = std::sin(3.14159265 * phase);
        painter.translate(12, (up ? 4 : 13) + strength * (up ? -2 : 2) * lift * lift);
        if (!up) painter.rotate(180);
        painter.drawLine(0, 0, 0, 10);
        painter.drawPolyline(QPolygonF{{-4.5, 4.5}, {0, 0}, {4.5, 4.5}});
    } else if (stem == "music") {
        painter.drawLine(12, 16, 12, 3);
        painter.drawLine(12, 3, 18, 6);
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(8.4, 16.8), 3.8, 3.3);
    } else if (stem == "local" || stem == "recent") {
        const bool folder = stem == "local";
        if (folder) {
            QPainterPath path;
            path.moveTo(2.5, 6);
            path.quadTo(2.5, 4, 4.5, 4);
            path.lineTo(9, 4);
            path.lineTo(11.5, 6.5);
            path.lineTo(19.5, 6.5);
            path.quadTo(21.5, 6.5, 21.5, 8.5);
            path.lineTo(21.5, 18);
            path.quadTo(21.5, 20, 19.5, 20);
            path.lineTo(4.5, 20);
            path.quadTo(2.5, 20, 2.5, 18);
            path.closeSubpath();
            painter.drawPath(path);
            painter.translate(12, 16 - 1.8 * strength * std::sin(3.14159265 * phase));
        } else {
            painter.drawArc(QRectF(2.5, 2.5, 18, 18), 0, 270 * 16);
            painter.translate(11.5, 11.5);
            painter.drawLine(QPointF(), QPointF(3.1, 1.6));
            painter.save();
            painter.rotate(110 * strength * std::pow(std::sin(3.14159265 * phase), 2));
            painter.drawLine(QPointF(), QPointF(0, -5));
            painter.restore();
            painter.translate(6, 7);
        }
        painter.drawLine(0, 0, 0, -4);
        painter.drawLine(0, -4, 3, -5);
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(-1.1, 0), 1.2, 1.0);
    } else {
        painted = drawPlayerSymbol(painter, stem, ink, phase, strength);
    }
    painter.restore();
    return painted;
}

QString DuotoneIconRenderer::stemFromLegacyPath(const QString& iconPath)
{
    QString fileName = iconPath.section(QLatin1Char('/'), -1);
    const int suffixIndex = fileName.lastIndexOf(QLatin1Char('.'));
    if (suffixIndex > 0)
    {
        fileName.truncate(suffixIndex);
    }
    return fileName;
}

QPixmap DuotoneIconRenderer::render(const QString& stem,
                                    const QSize& logicalSize,
                                    const QPalette& palette,
                                    qreal devicePixelRatio)
{
    if (stem.trimmed().isEmpty() || !logicalSize.isValid())
    {
        return {};
    }

    const QColor primaryColor = applicationThemeColor(
        "qtMusicTheme.color.iconPrimary",
        applicationThemeColor(
            "qtMusicTheme.color.accent",
            palette.color(QPalette::Highlight)));
    const QColor accentColor = applicationThemeColor(
        "qtMusicTheme.color.iconAccent",
        applicationThemeColor(
            "qtMusicTheme.color.accentSecondary",
            palette.color(QPalette::LinkVisited)));
    const qulonglong revision = qApp
        ? qApp->property("qtMusicTheme.revision").toULongLong()
        : 0;
    const qreal ratio = qMax<qreal>(1.0, devicePixelRatio);
    const QSize pixelSize(
        qMax(1, qRound(logicalSize.width() * ratio)),
        qMax(1, qRound(logicalSize.height() * ratio)));
    const int ratioKey = qRound(ratio * 100.0);
    const QString cacheKey = QStringLiteral(
        "qtmusic.duotone.%1.%2.%3.%4.%5.%6.%7")
        .arg(stem)
        .arg(pixelSize.width())
        .arg(pixelSize.height())
        .arg(ratioKey)
        .arg(primaryColor.name(QColor::HexArgb))
        .arg(accentColor.name(QColor::HexArgb))
        .arg(revision);

    QPixmap cached;
    if (QPixmapCache::find(cacheKey, &cached))
    {
        return cached;
    }

    QPixmap symbol(pixelSize);
    symbol.fill(Qt::transparent);
    {
        QPainter painter(&symbol);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(pixelSize.width() / 24.0, pixelSize.height() / 24.0);
        const auto ink = stem == "like_2" ? palette.color(QPalette::Highlight) : primaryColor;
        if (drawPlayerSymbol(painter, stem, ink)) {
            painter.end();
            symbol.setDevicePixelRatio(ratio);
            QPixmapCache::insert(cacheKey, symbol);
            return symbol;
        }
    }

    if (stem == QStringLiteral("mv"))
    {
        QPixmap result(pixelSize);
        result.fill(Qt::transparent);
        {
            QPainter painter(&result);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.scale(pixelSize.width() / 24.0, pixelSize.height() / 24.0);
            painter.setPen(QPen(primaryColor, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(2.5, 4.5, 19, 15), 2, 2);
            painter.drawLine(QPointF(6, 5), QPointF(6, 19));
            painter.drawLine(QPointF(18, 5), QPointF(18, 19));
            for (int y : {9, 15}) {
                painter.drawLine(QPointF(3, y), QPointF(5.5, y));
                painter.drawLine(QPointF(18.5, y), QPointF(21, y));
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(accentColor);
            painter.drawPolygon(QPolygonF{QPointF(10, 8), QPointF(15.5, 12), QPointF(10, 16)});
        }
        result.setDevicePixelRatio(ratio);
        QPixmapCache::insert(cacheKey, result);
        return result;
    }

    const QString basePath = QStringLiteral(
        ":/images/generated_duotone/%1").arg(stem);
    QPixmap primary = tintedMask(
        basePath + QStringLiteral("_primary.png"),
        pixelSize,
        primaryColor);
    QPixmap accent = tintedMask(
        basePath + QStringLiteral("_accent.png"),
        pixelSize,
        accentColor);
    if (primary.isNull())
    {
        primary = tintedMask(
            QStringLiteral(":/images/%1.png").arg(stem),
            pixelSize,
            primaryColor);
    }
    if (primary.isNull())
    {
        return {};
    }

    QPixmap result(pixelSize);
    result.fill(Qt::transparent);
    {
        QPainter painter(&result);
        painter.drawPixmap(0, 0, primary);
        if (!accent.isNull())
        {
            painter.drawPixmap(0, 0, accent);
        }
    }
    result.setDevicePixelRatio(ratio);
    QPixmapCache::insert(cacheKey, result);
    return result;
}
