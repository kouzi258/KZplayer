#pragma once

#include <QColor>
#include <QString>

namespace LibraryArt {
inline QString image(const QColor& background, const QString& scene)
{
    if (!scene.isEmpty()) return scene;
    return background.lightness() < 135 ? QStringLiteral(":/styles/scenes/lake-nocturne.png")
                                        : QStringLiteral(":/styles/scenes/lake-sunset.png");
}
}
