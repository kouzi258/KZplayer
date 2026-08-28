#include "pluginwidgethost.h"

#include "btform.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "themeruntime.h"

#include <QStackedWidget>
#include <QVBoxLayout>
#include <QIcon>

PluginWidgetHost::PluginWidgetHost(QStackedWidget* pageStack,
                                   QObject* parent)
    : QObject(parent)
    , m_pageStack(pageStack)
    , m_nextPageId(1000)
{
}

void PluginWidgetHost::registerNavigationTarget(PluginNavigationPlacement placement,
                                                QWidget* entryParent,
                                                QVBoxLayout* entryLayout)
{
    const int key = static_cast<int>(placement);
    if (!entryParent || !entryLayout)
    {
        m_navigationTargets.remove(key);
        return;
    }
    m_navigationTargets.insert(key, NavigationTarget{entryParent, entryLayout});
}

bool PluginWidgetHost::mount(const QString& pluginId,
                             IPluginWidget* pluginWidget,
                             PluginNavigationPlacement placement)
{
    if (pluginId.trimmed().isEmpty() || !pluginWidget || !m_pageStack)
    {
        return false;
    }
    if (m_entries.contains(pluginId))
    {
        return true;
    }

    QWidget* page = pluginWidget->widget();
    if (!page)
    {
        return false;
    }

    page->setProperty("pluginPage", true);
    ThemeRuntime::instance().registerWidget(page);

    if (m_pageStack->indexOf(page) < 0)
    {
        m_pageStack->addWidget(page);
    }

    const bool showInNavigation =
        placement != PluginNavigationPlacement::Hidden;
    const int pageId = showInNavigation ? m_nextPageId++ : -1;
    BtForm* button = nullptr;
    const auto* presentation =
        dynamic_cast<const IPluginWidgetPresentation*>(pluginWidget);
    if (showInNavigation)
    {
        const NavigationTarget target =
            m_navigationTargets.value(static_cast<int>(placement));
        if (!target.parent || !target.layout)
        {
            m_pageStack->removeWidget(page);
            return false;
        }

        button = new BtForm(target.parent);
        const QString title =
            pluginWidget->widgetTitle().trimmed().isEmpty()
                ? pluginId
                : pluginWidget->widgetTitle().trimmed();
        const QString iconStem = presentation
            ? presentation->widgetIconStem().trimmed()
            : QString();
        if (!iconStem.isEmpty())
        {
            button->setIconAndText(
                QStringLiteral(":/images/%1.png").arg(iconStem),
                title,
                pageId);
        }
        else
        {
            const QIcon icon = pluginWidget->widgetIcon();
            if (icon.isNull())
            {
                button->setIconAndText(
                    QStringLiteral(":/images/music.png"),
                    title,
                    pageId);
            }
            else
            {
                button->setIconAndText(icon, title, pageId);
            }
        }
        target.layout->addWidget(button);
        connect(button,
                &BtForm::btClick,
                this,
                [this](int clickedPageId) {
            emit pluginEntryClicked(
                pluginIdForPageId(clickedPageId));
        });
    }

    Entry entry;
    entry.page = page;
    entry.button = button;
    entry.pageId = pageId;
    m_entries.insert(pluginId, entry);
    if (pageId >= 0)
    {
        m_pageIdToPluginId.insert(pageId, pluginId);
    }
    return true;
}

bool PluginWidgetHost::unmount(const QString& pluginId)
{
    if (!m_entries.contains(pluginId))
    {
        return false;
    }

    const Entry entry = m_entries.take(pluginId);
    m_pageIdToPluginId.remove(entry.pageId);

    const bool wasCurrent = m_pageStack && entry.page && m_pageStack->currentWidget() == entry.page;
    if (m_pageStack && entry.page)
    {
        m_pageStack->removeWidget(entry.page);
        entry.page->setParent(nullptr);
    }
    removeEntryButton(entry);

    if (wasCurrent)
    {
        emit currentPluginPageRemoved(pluginId);
    }
    return true;
}

QWidget* PluginWidgetHost::show(const QString& pluginId)
{
    const Entry entry = m_entries.value(pluginId);
    if (!entry.page || !m_pageStack)
    {
        return nullptr;
    }

    m_pageStack->setCurrentWidget(entry.page);
    if (entry.button)
    {
        entry.button->showAnimal(true);
    }
    return entry.page;
}

bool PluginWidgetHost::contains(const QString& pluginId) const
{
    return m_entries.contains(pluginId);
}

QString PluginWidgetHost::pluginIdForPageId(int pageId) const
{
    return m_pageIdToPluginId.value(pageId);
}

void PluginWidgetHost::removeEntryButton(const Entry& entry)
{
    if (entry.button)
    {
        entry.button->deleteLater();
    }
}
