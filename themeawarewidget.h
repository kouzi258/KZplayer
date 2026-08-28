#ifndef THEMEAWAREWIDGET_H
#define THEMEAWAREWIDGET_H

#include "interface/IThemeManager.h"

#include <QColor>
#include <QWidget>

class ThemeAwareWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ThemeAwareWidget(QWidget* parent = nullptr);

    const ThemeSnapshot& themeSnapshot() const;
    QColor themeColor(const QString& tokenName,
                      const QColor& fallback = QColor()) const;

protected:
    virtual void onThemeChanged();

private:
    void setThemeSnapshot(const ThemeSnapshot& snapshot);

private:
    ThemeSnapshot m_theme;
};

#endif // THEMEAWAREWIDGET_H
