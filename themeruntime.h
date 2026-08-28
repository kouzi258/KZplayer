#ifndef THEMERUNTIME_H
#define THEMERUNTIME_H

#include "interface/IThemeManager.h"
#include "themehelper.h"

#include <QObject>
#include <QPalette>
#include <QPointer>
#include <QVariant>

class QApplication;
class QWidget;

class ThemeRuntime final : public QObject
{
    Q_OBJECT

public:
    static ThemeRuntime& instance();

    void apply(QApplication& application, const QtMusicTheme::ThemeConfig& theme);
    void registerWidget(QWidget* widget);
    ThemeSnapshot current() const;
    QVariant token(const QString& name, const QVariant& fallback = QVariant()) const;

signals:
    void themeChanged(const ThemeSnapshot& snapshot);

private:
    explicit ThemeRuntime(QObject* parent = nullptr);

    void applyPalette(QWidget* widget);
    void applySemanticPresentation(QWidget* widget);
    void publishApplicationProperties(QApplication& application);
    void pruneWidgets();

private:
    ThemeSnapshot m_snapshot;
    QPalette m_palette;
    QList<QPointer<QWidget>> m_widgets;
    bool m_fusionInstalled = false;
};

#endif // THEMERUNTIME_H
