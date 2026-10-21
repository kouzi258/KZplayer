
#ifndef ITHEMEMANAGER_H
#define ITHEMEMANAGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <QtPlugin>

class QWidget;

struct ThemeSnapshot
{
    QString themeId;
    QString displayName;
    int apiVersion = 2;
    quint64 revision = 0;
    QVariantMap tokens;
};

Q_DECLARE_METATYPE(ThemeSnapshot)

class IThemeManager
{
public:
    virtual ~IThemeManager() = default;
    virtual QString currentTheme() const = 0;
    virtual void setTheme(const QString &themeName) = 0;
    virtual QStringList availableThemes() const = 0;
    virtual ThemeSnapshot currentSnapshot() const = 0;
    virtual QVariant token(const QString &name, const QVariant &fallback = QVariant()) const = 0;
    virtual QString loadFile(const QString &relativePath) const = 0;
    virtual void registerWidget(const QString &ownerId, QWidget *widget) = 0;
    virtual bool setBackgroundImage(const QString& filePath, QString* error = nullptr)
    {
        Q_UNUSED(filePath);
        if (error) *error = QStringLiteral("当前宿主不支持更换背景图。");
        return false;
    }
};

#define ITHEMEMANAGER_IID "com.qtmusic.IThemeManager/2.0"

Q_DECLARE_INTERFACE(IThemeManager, ITHEMEMANAGER_IID)

#endif // ITHEMEMANAGER_H
