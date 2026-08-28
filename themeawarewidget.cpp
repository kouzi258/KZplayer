#include "themeawarewidget.h"

#include "themeruntime.h"

ThemeAwareWidget::ThemeAwareWidget(QWidget* parent)
    : QWidget(parent)
    , m_theme(ThemeRuntime::instance().current())
{
    ThemeRuntime::instance().registerWidget(this);
    connect(&ThemeRuntime::instance(),
            &ThemeRuntime::themeChanged,
            this,
            &ThemeAwareWidget::setThemeSnapshot);
}

const ThemeSnapshot& ThemeAwareWidget::themeSnapshot() const
{
    return m_theme;
}

QColor ThemeAwareWidget::themeColor(const QString& tokenName,
                                    const QColor& fallback) const
{
    const QColor color(m_theme.tokens.value(tokenName).toString());
    return color.isValid() ? color : fallback;
}

void ThemeAwareWidget::onThemeChanged()
{
}

void ThemeAwareWidget::setThemeSnapshot(const ThemeSnapshot& snapshot)
{
    if (snapshot.revision == m_theme.revision)
    {
        return;
    }

    m_theme = snapshot;
    onThemeChanged();
    update();
}
