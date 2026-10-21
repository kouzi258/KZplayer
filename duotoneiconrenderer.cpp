#include "duotoneiconrenderer.h"

#include <QApplication>
#include <QColor>
#include <QPainter>
#include <QPixmapCache>
#include <QVariant>
#include <QtGlobal>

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
