#include "pluginwidgethost.h"

#include "btform.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "themeruntime.h"

#include <QLabel>
#include <QStackedWidget>
#include <QThread>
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
    if (m_entries.contains(pluginId))
    {
        return true;
    }

    return commitGeneration(pluginId, 0, pluginWidget, placement);
}

bool PluginWidgetHost::commitGeneration(
    const QString& pluginId,
    quint64 generation,
    IPluginWidget* pluginWidget,
    PluginNavigationPlacement placement)
{
    if (!isOnOwnerThread() || pluginId.trimmed().isEmpty()
        || !pluginWidget || !m_pageStack)
    {
        return false;
    }

    QWidget* page = pluginWidget->widget();
    if (!page)
    {
        return false;
    }

    auto existing = m_entries.find(pluginId);
    if (existing == m_entries.end())
    {
        Entry entry;
        const bool showInNavigation =
            placement != PluginNavigationPlacement::Hidden;
        entry.pageId = showInNavigation ? m_nextPageId++ : -1;
        if (showInNavigation)
        {
            const NavigationTarget target = m_navigationTargets.value(
                static_cast<int>(placement));
            if (!target.parent || !target.layout)
            {
                return false;
            }
            auto* button = new BtForm(target.parent);
            entry.button = button;
            target.layout->addWidget(button);
            connect(button, &BtForm::btClick, this,
                    [this](int clickedPageId) {
                emit pluginEntryClicked(
                    pluginIdForPageId(clickedPageId));
            });
        }

        page->setProperty("pluginPage", true);
        ThemeRuntime::instance().registerWidget(page);
        if (m_pageStack->indexOf(page) < 0)
        {
            m_pageStack->addWidget(page);
        }
        entry.page = page;
        entry.committedGeneration = generation;
        updateNavigationButton(pluginId, entry, pluginWidget);
        m_entries.insert(pluginId, entry);
        if (entry.pageId >= 0)
        {
            m_pageIdToPluginId.insert(entry.pageId, pluginId);
        }
        return true;
    }

    Entry& entry = existing.value();
    if (!entry.quiescing || page == entry.page)
    {
        return false;
    }

    const bool replaceVisiblePage =
        m_pageStack->currentWidget() == entry.fallbackPage
        || m_pageStack->currentWidget() == entry.page;
    page->setProperty("pluginPage", true);
    ThemeRuntime::instance().registerWidget(page);
    m_pageStack->addWidget(page);

    destroyPluginPage(entry);
    entry.page = page;
    entry.committedGeneration = generation;
    entry.quiescing = false;
    updateNavigationButton(pluginId, entry, pluginWidget);
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    if (replaceVisiblePage)
    {
        m_pageStack->setCurrentWidget(page);
    }
    return true;
}

bool PluginWidgetHost::unmount(const QString& pluginId)
{
    if (!m_entries.contains(pluginId))
    {
        return false;
    }

    Entry entry = m_entries.take(pluginId);
    m_pageIdToPluginId.remove(entry.pageId);

    const bool wasCurrent = m_pageStack
        && (m_pageStack->currentWidget() == entry.page
            || m_pageStack->currentWidget() == entry.fallbackPage);
    destroyPluginPage(entry);
    if (m_pageStack && entry.fallbackPage)
    {
        QWidget* fallback = entry.fallbackPage.data();
        m_pageStack->removeWidget(fallback);
        delete fallback;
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
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end() || !m_pageStack)
    {
        return nullptr;
    }

    Entry& entry = found.value();
    QWidget* page = entry.quiescing || entry.page.isNull()
        ? ensureFallback(pluginId, entry)
        : entry.page.data();
    if (!page)
    {
        return nullptr;
    }

    m_pageStack->setCurrentWidget(page);
    if (entry.button)
    {
        static_cast<BtForm*>(entry.button.data())->showAnimal(true);
    }
    return page;
}

bool PluginWidgetHost::prepareForQuiesce(const QString& pluginId,
                                         quint64 generation)
{
    if (!isOnOwnerThread() || !m_pageStack)
    {
        return false;
    }
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end())
    {
        return false;
    }
    Entry& entry = found.value();
    if (!entry.page || entry.committedGeneration != generation)
    {
        return false;
    }

    QWidget* fallback = ensureFallback(pluginId, entry);
    if (!fallback)
    {
        return false;
    }
    if (m_pageStack->currentWidget() == entry.page)
    {
        m_pageStack->setCurrentWidget(fallback);
    }
    m_pageStack->removeWidget(entry.page);
    entry.quiescing = true;
    if (entry.button)
    {
        entry.button->setEnabled(false);
    }
    return true;
}

bool PluginWidgetHost::restoreGeneration(const QString& pluginId,
                                         quint64 generation)
{
    if (!isOnOwnerThread() || !m_pageStack)
    {
        return false;
    }
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end())
    {
        return false;
    }
    Entry& entry = found.value();
    if (!entry.page || entry.committedGeneration != generation)
    {
        return false;
    }

    const bool fallbackWasCurrent =
        m_pageStack->currentWidget() == entry.fallbackPage;
    if (m_pageStack->indexOf(entry.page) < 0)
    {
        m_pageStack->addWidget(entry.page);
    }
    entry.quiescing = false;
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    if (fallbackWasCurrent)
    {
        m_pageStack->setCurrentWidget(entry.page);
    }
    return true;
}

void PluginWidgetHost::showFailedFallback(const QString& pluginId,
                                          const QString& diagnostic)
{
    if (!isOnOwnerThread() || !m_pageStack)
    {
        return;
    }
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end())
    {
        return;
    }
    Entry& entry = found.value();
    QWidget* fallback = ensureFallback(pluginId, entry);
    if (!fallback)
    {
        return;
    }
    if (QLabel* label = fallback->findChild<QLabel*>(
            QStringLiteral("pluginFailureDiagnostic")))
    {
        label->setText(diagnostic);
    }
    destroyPluginPage(entry);
    entry.quiescing = true;
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    m_pageStack->setCurrentWidget(fallback);
}

bool PluginWidgetHost::hasLiveGenerationObjects(
    const QString& pluginId,
    quint64 generation) const
{
    const auto found = m_entries.constFind(pluginId);
    return found != m_entries.constEnd()
        && found->committedGeneration == generation
        && !found->page.isNull();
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
        delete entry.button.data();
    }
}

QWidget* PluginWidgetHost::ensureFallback(const QString& pluginId,
                                          Entry& entry)
{
    if (entry.fallbackPage)
    {
        return entry.fallbackPage;
    }
    if (!m_pageStack)
    {
        return nullptr;
    }

    auto* fallback = new QWidget(m_pageStack);
    fallback->setObjectName(QStringLiteral("pluginGenerationFallback"));
    fallback->setProperty("pluginFallback", true);
    auto* layout = new QVBoxLayout(fallback);
    auto* title = new QLabel(
        tr("%1 正在更新").arg(pluginId), fallback);
    title->setObjectName(QStringLiteral("pluginFallbackTitle"));
    auto* diagnostic = new QLabel(tr("请稍候…"), fallback);
    diagnostic->setObjectName(QStringLiteral("pluginFailureDiagnostic"));
    diagnostic->setWordWrap(true);
    layout->addStretch();
    layout->addWidget(title, 0, Qt::AlignHCenter);
    layout->addWidget(diagnostic, 0, Qt::AlignHCenter);
    layout->addStretch();
    ThemeRuntime::instance().registerWidget(fallback);
    m_pageStack->addWidget(fallback);
    entry.fallbackPage = fallback;
    return fallback;
}

void PluginWidgetHost::updateNavigationButton(
    const QString& pluginId,
    Entry& entry,
    IPluginWidget* pluginWidget)
{
    if (!entry.button || !pluginWidget)
    {
        return;
    }
    auto* button = static_cast<BtForm*>(entry.button.data());
    const QString title = pluginWidget->widgetTitle().trimmed().isEmpty()
        ? pluginId
        : pluginWidget->widgetTitle().trimmed();
    const auto* presentation =
        dynamic_cast<const IPluginWidgetPresentation*>(pluginWidget);
    const QString iconStem = presentation
        ? presentation->widgetIconStem().trimmed()
        : QString();
    if (!iconStem.isEmpty())
    {
        button->setIconAndText(
            QStringLiteral(":/images/%1.png").arg(iconStem),
            title, entry.pageId);
        return;
    }

    const QIcon icon = pluginWidget->widgetIcon();
    if (icon.isNull())
    {
        button->setIconAndText(QStringLiteral(":/images/music.png"),
                               title,
                               entry.pageId);
    }
    else
    {
        button->setIconAndText(icon, title, entry.pageId);
    }
}

void PluginWidgetHost::destroyPluginPage(Entry& entry)
{
    if (!entry.page)
    {
        return;
    }
    QWidget* page = entry.page.data();
    if (m_pageStack)
    {
        m_pageStack->removeWidget(page);
    }
    page->setParent(nullptr);
    delete page;
}

bool PluginWidgetHost::isOnOwnerThread() const
{
    return QThread::currentThread() == thread();
}
