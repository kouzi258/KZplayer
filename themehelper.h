#ifndef THEMEHELPER_H
#define THEMEHELPER_H

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

class QApplication;

namespace QtMusicTheme
{
inline constexpr int ThemeApiVersion = 2;

struct ThemeConfig
{
    QString id;
    QString displayName;
    QColor accentColor;
    QColor accentSecondaryColor;
    QColor backgroundColor;
    QColor panelColor;
    QColor elevatedColor;
    QString buttonHoverColor;
    QString listHoverColor;
    QString listSelectedColor;
    QColor borderColor;
    QColor frameBorderColor;
    QColor dividerColor;
    QColor scrollTrackColor;
    QColor scrollHandleColor;
    QColor textColor;
    QColor textSecondaryColor;
    QColor lrcTextColor;
    QColor secondaryColor;
    QColor playerRecordBaseColor;
    QColor playerRecordHighlightColor;
    QColor playerRecordSpindleColor;
    QColor dangerColor;
    QColor dangerTextColor;
    QString dangerBackgroundColor;
    QString dangerHoverColor;
    int radiusSm = 4;
    int radiusMd = 8;
    int radiusLg = 14;
    int spacingSm = 8;
    int spacingMd = 12;
    int spacingLg = 18;
    int controlHeightMd = 34;
    QString displayFont;
    QString bodyFont;
    QString utilityFont;
    QString sceneImage;
};

ThemeConfig defaultTheme();
ThemeConfig loadTheme();
void saveTheme(const ThemeConfig& theme);
bool loadReducedMotion();
bool saveReducedMotion(bool reduced);
void applyTheme(QApplication& application, const ThemeConfig& theme);
ThemeConfig makeTheme(const QColor& backgroundColor, const QColor& accentColor);
ThemeConfig themeById(const QString& themeId);
QStringList availableThemeIds();
QString themeOverrideDirectory();
bool setThemeBackgroundImage(const QString& themeId, const QString& filePath, QString* error = nullptr);
QVariantMap tokenMap(const ThemeConfig& theme);
}

#endif // THEMEHELPER_H
