#include "themehelper.h"
#include "themeruntime.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSettings>
#include <QStringList>
#include <QtGlobal>
#include <QStandardPaths>
#include <QFileInfo>
#include <QSaveFile>
#include <QImageReader>
#include <QBuffer>
#include <QCryptographicHash>
#include <QRegularExpression>

namespace QtMusicTheme
{
QString themeOverrideDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(QStringLiteral("styles/themes"));
}
namespace
{
QString themeSettingsPath()
{
    QDir appDir(QCoreApplication::applicationDirPath());
    if (!appDir.exists("styles"))
    {
        appDir.mkpath("styles");
    }

    return appDir.filePath("styles/theme.ini");
}

QStringList assetCandidates(const QString& relativePath, const QString& resourcePath)
{
    QStringList candidates;
    const auto appendCandidate = [&candidates](const QString& path) {
        const QString cleanPath = QDir::cleanPath(path);
        if (!candidates.contains(cleanPath))
        {
            candidates.append(cleanPath);
        }
    };

    const QDir appDir(QCoreApplication::applicationDirPath());
    appendCandidate(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(relativePath));
    appendCandidate(appDir.filePath(relativePath));
    appendCandidate(QDir::current().filePath(relativePath));

    QDir probeDir(appDir);
    for (int depth = 0; depth < 5; ++depth)
    {
        appendCandidate(probeDir.filePath(relativePath));
        if (!probeDir.cdUp())
        {
            break;
        }
    }

    appendCandidate(resourcePath);
    return candidates;
}

QStringList themeDirectoryCandidates()
{
    QStringList candidates;
    const auto appendCandidate = [&candidates](const QString& path) {
        const QString cleanPath = QDir::cleanPath(path);
        if (!candidates.contains(cleanPath))
        {
            candidates.append(cleanPath);
        }
    };

    const QDir appDir(QCoreApplication::applicationDirPath());
    appendCandidate(themeOverrideDirectory());
    appendCandidate(appDir.filePath(QStringLiteral("styles/themes")));
    appendCandidate(QDir::current().filePath(QStringLiteral("styles/themes")));

    QDir probeDir(appDir);
    for (int depth = 0; depth < 5; ++depth)
    {
        appendCandidate(
            probeDir.filePath(QStringLiteral("styles/themes")));
        if (!probeDir.cdUp())
        {
            break;
        }
    }
    appendCandidate(QStringLiteral(":/styles/themes"));
    return candidates;
}

QString assetPath(const QString& relativePath, const QString& resourcePath)
{
    const QStringList candidates = assetCandidates(relativePath, resourcePath);
    for (const QString& path : candidates)
    {
        QFile file(path);
        if (file.open(QFile::ReadOnly | QFile::Text))
        {
            return path;
        }
    }

    return {};
}

QByteArray loadAsset(const QString& relativePath, const QString& resourcePath)
{
    QFile file(assetPath(relativePath, resourcePath));
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

QString colorToCss(const QColor& color)
{
    return color.name(QColor::HexRgb);
}

QString rgbaToCss(const QColor& color, int alpha)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(alpha);
}

QColor mixColor(const QColor& leftColor, const QColor& rightColor, int rightWeightPercent)
{
    const int leftWeight = 100 - rightWeightPercent;
    return QColor(
        (leftColor.red() * leftWeight + rightColor.red() * rightWeightPercent) / 100,
        (leftColor.green() * leftWeight + rightColor.green() * rightWeightPercent) / 100,
        (leftColor.blue() * leftWeight + rightColor.blue() * rightWeightPercent) / 100);
}

QColor readableTextColor(const QColor& backgroundColor)
{
    const int brightness = (backgroundColor.red() * 299 + backgroundColor.green() * 587 + backgroundColor.blue() * 114) / 1000;
    return brightness < 140 ? QColor("#F5F7FA") : QColor("#333333");
}

QColor jsonColor(const QJsonObject& colors,
                 const QString& key,
                 const QColor& fallback,
                 bool* valid = nullptr)
{
    const QColor color(colors.value(key).toString());
    const bool isValid = color.isValid();
    if (valid)
    {
        *valid = isValid;
    }
    return isValid ? color : fallback;
}

QString jsonCssColor(const QJsonObject& colors,
                     const QString& key,
                     const QString& fallback)
{
    const QString value = colors.value(key).toString().trimmed();
    if (value.isEmpty())
    {
        return fallback;
    }
    if (QColor(value).isValid() || value.startsWith(QStringLiteral("rgb("))
        || value.startsWith(QStringLiteral("rgba(")))
    {
        return value;
    }
    return fallback;
}

int jsonMetric(const QJsonObject& metrics,
               const QString& key,
               int fallback,
               int minimum,
               int maximum)
{
    const int value = metrics.value(key).toInt(fallback);
    return qBound(minimum, value, maximum);
}

ThemeConfig normalizeTheme(const QColor& backgroundColor, const QColor& accentColor)
{
    ThemeConfig theme;
    theme.id = QStringLiteral("custom");
    theme.displayName = QStringLiteral("Custom");
    theme.accentColor = accentColor.isValid() ? accentColor : QColor("#1ECC94");
    theme.accentSecondaryColor = QColor("#F0B35A");
    theme.backgroundColor = backgroundColor.isValid() ? backgroundColor : QColor("#F5F5F5");
    theme.panelColor = mixColor(theme.backgroundColor, QColor("#FFFFFF"), 6);
    theme.elevatedColor = mixColor(theme.panelColor, QColor("#FFFFFF"), 8);
    theme.textColor = readableTextColor(theme.backgroundColor);
    theme.textSecondaryColor = mixColor(theme.textColor, theme.backgroundColor, 38);
    theme.buttonHoverColor = rgbaToCss(theme.accentColor, 22);
    theme.listHoverColor = rgbaToCss(theme.accentColor, 14);
    theme.listSelectedColor = rgbaToCss(theme.accentColor, 20);
    theme.borderColor = mixColor(theme.backgroundColor, theme.textColor, 18);
    theme.frameBorderColor =
        mixColor(theme.backgroundColor, theme.textColor, 38);
    theme.dividerColor =
        mixColor(theme.backgroundColor, theme.textColor, 26);
    theme.scrollTrackColor = mixColor(theme.backgroundColor, QColor("#FFFFFF"), 22);
    theme.scrollHandleColor = mixColor(theme.backgroundColor, QColor("#000000"), 10);
    theme.lrcTextColor = QColor("#FFFFFF");
    theme.secondaryColor = QColor("#FF6600");
    theme.playerRecordBaseColor = QColor("#0A0E13");
    theme.playerRecordHighlightColor = QColor("#283440");
    theme.playerRecordSpindleColor = QColor("#EEF3F7");
    theme.dangerColor = QColor("#D64545");
    theme.dangerTextColor = QColor("#FF8E8E");
    theme.dangerBackgroundColor = QStringLiteral("rgba(210, 64, 64, 28)");
    theme.dangerHoverColor = QStringLiteral("rgba(210, 64, 64, 46)");
    theme.displayFont = QStringLiteral("Microsoft YaHei UI");
    theme.bodyFont = QStringLiteral("Microsoft YaHei");
    theme.utilityFont = QStringLiteral("Consolas");
    return theme;
}

ThemeConfig loadJsonTheme(const QString& themeId, const ThemeConfig& fallback)
{
    const QString relativePath = QStringLiteral("styles/themes/%1.json").arg(themeId);
    const QString resourcePath = QStringLiteral(":/styles/themes/%1.json").arg(themeId);
    const QByteArray data = loadAsset(relativePath, resourcePath);
    if (data.isEmpty())
    {
        return fallback;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        return fallback;
    }

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schemaVersion")).toInt() != ThemeApiVersion
        || root.value(QStringLiteral("id")).toString().trimmed() != themeId)
    {
        return fallback;
    }

    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
    const QJsonObject metrics = root.value(QStringLiteral("metrics")).toObject();
    const QJsonObject fonts = root.value(QStringLiteral("fonts")).toObject();
    if (colors.isEmpty() || metrics.isEmpty() || fonts.isEmpty())
    {
        return fallback;
    }

    bool windowColorValid = false;
    bool panelColorValid = false;
    bool textColorValid = false;
    bool accentColorValid = false;

    ThemeConfig theme = fallback;
    theme.id = themeId;
    theme.displayName = root.value(QStringLiteral("displayName")).toString(fallback.displayName);
    theme.backgroundColor = jsonColor(colors, QStringLiteral("window"), fallback.backgroundColor, &windowColorValid);
    theme.panelColor = jsonColor(colors, QStringLiteral("panel"), fallback.panelColor, &panelColorValid);
    theme.elevatedColor = jsonColor(colors, QStringLiteral("elevated"), fallback.elevatedColor);
    theme.accentColor = jsonColor(colors, QStringLiteral("accent"), fallback.accentColor, &accentColorValid);
    theme.accentSecondaryColor = jsonColor(colors, QStringLiteral("accentSecondary"), fallback.accentSecondaryColor);
    theme.textColor = jsonColor(colors, QStringLiteral("textPrimary"), fallback.textColor, &textColorValid);
    theme.textSecondaryColor = jsonColor(colors, QStringLiteral("textSecondary"), fallback.textSecondaryColor);
    theme.borderColor = jsonColor(colors, QStringLiteral("border"), fallback.borderColor);
    theme.frameBorderColor =
        jsonColor(colors,
                  QStringLiteral("frameBorder"),
                  fallback.frameBorderColor);
    theme.dividerColor =
        jsonColor(colors,
                  QStringLiteral("divider"),
                  fallback.dividerColor);
    theme.scrollTrackColor = jsonColor(colors, QStringLiteral("scrollTrack"), fallback.scrollTrackColor);
    theme.scrollHandleColor = jsonColor(colors, QStringLiteral("scrollHandle"), fallback.scrollHandleColor);
    theme.lrcTextColor = jsonColor(colors, QStringLiteral("lyricText"), fallback.lrcTextColor);
    theme.secondaryColor = jsonColor(colors, QStringLiteral("secondary"), fallback.secondaryColor);
    theme.playerRecordBaseColor =
        jsonColor(colors,
                  QStringLiteral("playerRecordBase"),
                  fallback.playerRecordBaseColor);
    theme.playerRecordHighlightColor =
        jsonColor(colors,
                  QStringLiteral("playerRecordHighlight"),
                  fallback.playerRecordHighlightColor);
    theme.playerRecordSpindleColor =
        jsonColor(colors,
                  QStringLiteral("playerRecordSpindle"),
                  fallback.playerRecordSpindleColor);
    theme.buttonHoverColor = jsonCssColor(colors, QStringLiteral("buttonHover"), fallback.buttonHoverColor);
    theme.listHoverColor = jsonCssColor(colors, QStringLiteral("listHover"), fallback.listHoverColor);
    theme.listSelectedColor = jsonCssColor(colors, QStringLiteral("listSelected"), fallback.listSelectedColor);
    theme.dangerColor = jsonColor(colors, QStringLiteral("danger"), fallback.dangerColor);
    theme.dangerTextColor = jsonColor(colors, QStringLiteral("dangerText"), fallback.dangerTextColor);
    theme.dangerBackgroundColor =
        jsonCssColor(colors, QStringLiteral("dangerBackground"), fallback.dangerBackgroundColor);
    theme.dangerHoverColor =
        jsonCssColor(colors, QStringLiteral("dangerHover"), fallback.dangerHoverColor);

    if (!windowColorValid || !panelColorValid || !textColorValid || !accentColorValid)
    {
        return fallback;
    }

    theme.radiusSm = jsonMetric(metrics, QStringLiteral("radiusSm"), fallback.radiusSm, 0, 32);
    theme.radiusMd = jsonMetric(metrics, QStringLiteral("radiusMd"), fallback.radiusMd, 0, 40);
    theme.radiusLg = jsonMetric(metrics, QStringLiteral("radiusLg"), fallback.radiusLg, 0, 48);
    theme.spacingSm = jsonMetric(metrics, QStringLiteral("spacingSm"), fallback.spacingSm, 0, 48);
    theme.spacingMd = jsonMetric(metrics, QStringLiteral("spacingMd"), fallback.spacingMd, 0, 64);
    theme.spacingLg = jsonMetric(metrics, QStringLiteral("spacingLg"), fallback.spacingLg, 0, 96);
    theme.controlHeightMd =
        jsonMetric(metrics, QStringLiteral("controlHeightMd"), fallback.controlHeightMd, 20, 72);

    theme.displayFont = fonts.value(QStringLiteral("display")).toString(fallback.displayFont);
    theme.bodyFont = fonts.value(QStringLiteral("body")).toString(fallback.bodyFont);
    theme.utilityFont = fonts.value(QStringLiteral("utility")).toString(fallback.utilityFont);
    const QString scene = root.value(QStringLiteral("scene")).toObject().value(QStringLiteral("image")).toString();
    const QString sourcePath = assetPath(relativePath, resourcePath);
    if (scene.startsWith(QStringLiteral(":/styles/scenes/")) && QFile::exists(scene)) {
        theme.sceneImage = scene;
    } else if (!scene.isEmpty() && !sourcePath.startsWith(QLatin1Char(':'))) {
        const QString localImage = QFileInfo(QFileInfo(sourcePath).dir(),scene).absoluteFilePath();
        if (QFileInfo(localImage).isFile()) theme.sceneImage = localImage;
    }
    return theme;
}

ThemeConfig stageDarkTheme()
{
    ThemeConfig theme = normalizeTheme(QColor("#22221F"), QColor("#E2A27F"));
    theme.id = QStringLiteral("stage_dark");
    theme.displayName = QStringLiteral("Stage Dark");
    theme.accentSecondaryColor = QColor("#A6B595");
    theme.panelColor = QColor("#2B2B27");
    theme.elevatedColor = QColor("#34342F");
    theme.borderColor = QColor("#4A4941");
    theme.frameBorderColor = QColor("#5A584E");
    theme.dividerColor = QColor("#3B3A34");
    theme.scrollTrackColor = QColor("#272723");
    theme.scrollHandleColor = QColor("#68655B");
    theme.textColor = QColor("#F1EFE7");
    theme.textSecondaryColor = QColor("#B8B5AA");
    theme.lrcTextColor = QColor("#FFFFFF");
    theme.secondaryColor = QColor("#F0B35A");
    theme.playerRecordBaseColor = QColor("#080D14");
    theme.playerRecordHighlightColor = QColor("#2B3B4B");
    theme.playerRecordSpindleColor = QColor("#F2F6FA");
    theme.radiusSm = 7;
    theme.radiusMd = 10;
    theme.radiusLg = 16;
    theme.spacingMd = 14;
    theme.spacingLg = 24;
    theme.controlHeightMd = 36;
    theme.bodyFont = QStringLiteral("Microsoft YaHei UI");
    theme.buttonHoverColor = rgbaToCss(theme.accentColor, 24);
    theme.listHoverColor = rgbaToCss(theme.accentColor, 15);
    theme.listSelectedColor = rgbaToCss(theme.accentColor, 32);
    return theme;
}

ThemeConfig studioLightTheme()
{
    ThemeConfig theme = normalizeTheme(QColor("#F7F6F2"), QColor("#A65336"));
    theme.id = QStringLiteral("studio_light");
    theme.displayName = QStringLiteral("Studio Light");
    theme.accentSecondaryColor = QColor("#63745D");
    theme.panelColor = QColor("#FFFEFB");
    theme.elevatedColor = QColor("#EFEDE7");
    theme.borderColor = QColor("#D7D3C9");
    theme.frameBorderColor = QColor("#C4BEB2");
    theme.dividerColor = QColor("#E5E1D8");
    theme.scrollTrackColor = QColor("#F0EEE8");
    theme.scrollHandleColor = QColor("#B7B1A5");
    theme.textColor = QColor("#292823");
    theme.textSecondaryColor = QColor("#68655D");
    theme.lrcTextColor = QColor("#FFFFFF");
    theme.secondaryColor = QColor("#C7792E");
    theme.playerRecordBaseColor = QColor("#111820");
    theme.playerRecordHighlightColor = QColor("#40566D");
    theme.playerRecordSpindleColor = QColor("#F6F8FB");
    theme.radiusSm = 7;
    theme.radiusMd = 10;
    theme.radiusLg = 16;
    theme.spacingMd = 14;
    theme.spacingLg = 24;
    theme.controlHeightMd = 36;
    theme.bodyFont = QStringLiteral("Microsoft YaHei UI");
    theme.buttonHoverColor = rgbaToCss(theme.accentColor, 24);
    theme.listHoverColor = rgbaToCss(theme.accentColor, 15);
    theme.listSelectedColor = rgbaToCss(theme.accentColor, 32);
    return theme;
}
}

bool setThemeBackgroundImage(const QString& themeId, const QString& filePath, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!QRegularExpression(QStringLiteral("^[a-z0-9_]+$")).match(themeId).hasMatch())
        return fail(QStringLiteral("主题标识无效。"));
    const QByteArray original = loadAsset(QStringLiteral("styles/themes/%1.json").arg(themeId),
                                         QStringLiteral(":/styles/themes/%1.json").arg(themeId));
    QJsonDocument document = QJsonDocument::fromJson(original);
    if (!document.isObject() || document.object().value(QStringLiteral("id")).toString() != themeId)
        return fail(QStringLiteral("无法读取当前主题配置。"));
    QFile input(filePath);
    if (!input.open(QFile::ReadOnly)) return fail(QStringLiteral("无法打开所选图片。"));
    if (input.size() > 32*1024*1024) return fail(QStringLiteral("请选择小于 32 MB 的图片。"));
    QByteArray bytes = input.readAll();
    if (input.error() != QFileDevice::NoError) return fail(QStringLiteral("读取图片失败。"));
    QBuffer buffer(&bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format().toLower();
    if (format != "png" && format != "jpeg" && format != "webp" && format != "bmp")
        return fail(QStringLiteral("请选择 PNG、JPG、WebP 或 BMP 图片。"));
    const QSize dimensions = reader.size();
    if (!dimensions.isValid() || qint64(dimensions.width())*dimensions.height() > 40000000
        || reader.read().isNull()) return fail(QStringLiteral("图片无效、已损坏或尺寸过大。"));

    const QDir themes(themeOverrideDirectory());
    const QString images = themes.filePath(QStringLiteral("../scenes"));
    if (!QDir().mkpath(themes.path()) || !QDir().mkpath(images))
        return fail(QStringLiteral("无法创建主题保存目录。"));
    const QString imageName = QStringLiteral("background-%1.%2")
        .arg(QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()),
             QString::fromLatin1(format));
    const QString imagePath = QDir(images).filePath(imageName);
    QSaveFile savedImage(imagePath);
    if (!savedImage.open(QFile::WriteOnly) || savedImage.write(bytes) != bytes.size() || !savedImage.commit())
        return fail(QStringLiteral("保存背景图片失败，原背景保持不变。"));
    QJsonObject root = document.object();
    QJsonObject scene = root.value(QStringLiteral("scene")).toObject();
    scene.insert(QStringLiteral("image"),QStringLiteral("../scenes/%1").arg(imageName));
    root.insert(QStringLiteral("scene"),scene);
    document.setObject(root);
    const QByteArray json = document.toJson(QJsonDocument::Indented);
    QSaveFile savedTheme(themes.filePath(themeId+QStringLiteral(".json")));
    if (!savedTheme.open(QFile::WriteOnly) || savedTheme.write(json) != json.size() || !savedTheme.commit())
        return fail(QStringLiteral("保存主题 JSON 失败，原背景保持不变。"));
    return true;
}

ThemeConfig defaultTheme()
{
    return loadJsonTheme(QStringLiteral("studio_light"), studioLightTheme());
}

ThemeConfig makeTheme(const QColor& backgroundColor, const QColor& accentColor)
{
    return normalizeTheme(backgroundColor, accentColor);
}

ThemeConfig loadTheme()
{
    ThemeConfig theme = defaultTheme();
    QSettings settings(themeSettingsPath(), QSettings::IniFormat);

    const QString themeId = settings.value("theme/id", theme.id).toString();
    if (themeId != QStringLiteral("custom"))
    {
        return themeById(themeId);
    }

    const QColor backgroundColor = settings.value("theme/background", theme.backgroundColor).value<QColor>();
    const QColor accentColor = settings.value("theme/accent", theme.accentColor).value<QColor>();
    return normalizeTheme(backgroundColor, accentColor);
}

void saveTheme(const ThemeConfig& theme)
{
    QSettings settings(themeSettingsPath(), QSettings::IniFormat);
    settings.setValue("theme/id", theme.id);
    settings.setValue("theme/background", theme.backgroundColor);
    settings.setValue("theme/accent", theme.accentColor);
    settings.sync();
}

void applyTheme(QApplication& application, const ThemeConfig& theme)
{
    ThemeRuntime::instance().apply(application, theme);
}

ThemeConfig themeById(const QString& themeId)
{
    const QString id = themeId.trimmed().toLower();
    if (id == QStringLiteral("custom"))
    {
        return loadTheme();
    }

    const ThemeConfig fallback =
        id == QStringLiteral("studio_light")
            ? studioLightTheme()
            : stageDarkTheme();
    const QString requestedId =
        id.isEmpty() ? QStringLiteral("stage_dark") : id;
    return loadJsonTheme(requestedId, fallback);
}

QStringList availableThemeIds()
{
    QStringList themeIds = {
        QStringLiteral("stage_dark"),
        QStringLiteral("studio_light")
    };
    const QStringList directories = themeDirectoryCandidates();
    for (const QString& directoryPath : directories)
    {
        const QDir directory(directoryPath);
        const QStringList files = directory.entryList(
            {QStringLiteral("*.json")},
            QDir::Files,
            QDir::Name);
        for (const QString& fileName : files)
        {
            QFile file(directory.filePath(fileName));
            if (!file.open(QFile::ReadOnly | QFile::Text))
            {
                continue;
            }
            const QJsonDocument document =
                QJsonDocument::fromJson(file.readAll());
            if (!document.isObject())
            {
                continue;
            }
            const QJsonObject root = document.object();
            const QString id =
                root.value(QStringLiteral("id"))
                    .toString()
                    .trimmed()
                    .toLower();
            if (root.value(QStringLiteral("schemaVersion")).toInt()
                    == ThemeApiVersion
                && !id.isEmpty()
                && !themeIds.contains(id))
            {
                themeIds.append(id);
            }
        }
    }
    return themeIds;
}

QVariantMap tokenMap(const ThemeConfig& theme)
{
    QVariantMap tokens;
    tokens.insert(QStringLiteral("color.windowBg"), colorToCss(theme.backgroundColor));
    tokens.insert(QStringLiteral("color.panelBg"), colorToCss(theme.panelColor));
    tokens.insert(QStringLiteral("color.elevatedBg"), colorToCss(theme.elevatedColor));
    tokens.insert(QStringLiteral("color.textPrimary"), colorToCss(theme.textColor));
    tokens.insert(QStringLiteral("color.textSecondary"), colorToCss(theme.textSecondaryColor));
    tokens.insert(QStringLiteral("color.accent"), colorToCss(theme.accentColor));
    tokens.insert(QStringLiteral("color.accentSecondary"), colorToCss(theme.accentSecondaryColor));
    tokens.insert(QStringLiteral("color.iconPrimary"), colorToCss(theme.textSecondaryColor));
    tokens.insert(QStringLiteral("color.iconAccent"), colorToCss(theme.textSecondaryColor));
    tokens.insert(QStringLiteral("color.playerRecordBase"),
                  colorToCss(theme.playerRecordBaseColor));
    tokens.insert(QStringLiteral("color.playerRecordHighlight"),
                  colorToCss(theme.playerRecordHighlightColor));
    tokens.insert(QStringLiteral("color.playerRecordSpindle"),
                  colorToCss(theme.playerRecordSpindleColor));
    tokens.insert(QStringLiteral("color.border"), colorToCss(theme.borderColor));
    tokens.insert(QStringLiteral("color.frameBorder"), colorToCss(theme.frameBorderColor));
    tokens.insert(QStringLiteral("color.divider"), colorToCss(theme.dividerColor));
    tokens.insert(QStringLiteral("color.hover"), theme.listHoverColor);
    tokens.insert(QStringLiteral("color.selected"), theme.listSelectedColor);
    tokens.insert(QStringLiteral("color.danger"), colorToCss(theme.dangerColor));
    tokens.insert(QStringLiteral("color.dangerText"), colorToCss(theme.dangerTextColor));
    tokens.insert(QStringLiteral("color.dangerBackground"), theme.dangerBackgroundColor);
    tokens.insert(QStringLiteral("color.dangerHover"), theme.dangerHoverColor);
    tokens.insert(QStringLiteral("scene.image"), theme.sceneImage);
    tokens.insert(QStringLiteral("geometry.radiusSm"), theme.radiusSm);
    tokens.insert(QStringLiteral("geometry.radiusMd"), theme.radiusMd);
    tokens.insert(QStringLiteral("geometry.radiusLg"), theme.radiusLg);
    tokens.insert(QStringLiteral("geometry.spacingSm"), theme.spacingSm);
    tokens.insert(QStringLiteral("geometry.spacingMd"), theme.spacingMd);
    tokens.insert(QStringLiteral("geometry.spacingLg"), theme.spacingLg);
    tokens.insert(QStringLiteral("geometry.controlHeightMd"), theme.controlHeightMd);
    tokens.insert(QStringLiteral("typography.displayFont"), theme.displayFont);
    tokens.insert(QStringLiteral("typography.bodyFont"), theme.bodyFont);
    tokens.insert(QStringLiteral("typography.utilityFont"), theme.utilityFont);
    return tokens;
}
}
