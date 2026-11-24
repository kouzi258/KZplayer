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

void PluginWidgetHost::registerPageTarget(const QString& pluginId, QStackedWidget* stack)
{
    if (!isOnOwnerThread() || m_entries.contains(pluginId)) return;
    if (stack) m_pageTargets.insert(pluginId, stack);
    else m_pageTargets.remove(pluginId);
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
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    if (!isOnOwnerThread() || pluginId.trimmed().isEmpty()
        || !pluginWidget || !stack)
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
        entry.stack = stack;
        const bool showInNavigation =
            placement != PluginNavigationPlacement::Hidden
            && !m_pageTargets.contains(pluginId);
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
            button->setVisible(isAccessAllowed(pluginId));
            connect(button, &BtForm::btClick, this,
                    [this](int clickedPageId) {
                emit pluginEntryClicked(
                    pluginIdForPageId(clickedPageId));
            });
        }

        page->setProperty("pluginPage", true);
        ThemeRuntime::instance().registerWidget(page);
        if (stack->indexOf(page) < 0)
        {
            stack->addWidget(page);
        }
        entry.page = page;
        entry.committedGeneration = generation;
        updateNavigationButton(pluginId, entry, pluginWidget);
        m_entries.insert(pluginId, entry);
        if (entry.pageId >= 0)
        {
            m_pageIdToPluginId.insert(entry.pageId, pluginId);
        }
        emit pluginPageAvailabilityChanged(pluginId, true);
        return true;
    }

    Entry& entry = existing.value();
    if (!entry.quiescing || page == entry.page)
    {
        return false;
    }

    const bool replaceVisiblePage =
        stack->currentWidget() == entry.fallbackPage
        || stack->currentWidget() == entry.page;
    page->setProperty("pluginPage", true);
    ThemeRuntime::instance().registerWidget(page);
    stack->addWidget(page);

    destroyPluginPage(entry);
    entry.page = page;
    entry.committedGeneration = generation;
    entry.quiescing = false;
    updateNavigationButton(pluginId, entry, pluginWidget);
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    if (replaceVisiblePage && isAccessAllowed(pluginId))
    {
        stack->setCurrentWidget(page);
    }
    return true;
}

bool PluginWidgetHost::unmount(const QString& pluginId)
{
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    if (!m_entries.contains(pluginId))
    {
        return false;
    }

    Entry entry = m_entries.take(pluginId);
    m_pageIdToPluginId.remove(entry.pageId);

    const bool wasCurrent = stack
        && (stack->currentWidget() == entry.page
            || stack->currentWidget() == entry.fallbackPage);
    destroyPluginPage(entry);
    if (stack && entry.fallbackPage)
    {
        QWidget* fallback = entry.fallbackPage.data();
        stack->removeWidget(fallback);
        delete fallback;
    }
    removeEntryButton(entry);
    emit pluginPageAvailabilityChanged(pluginId, false);

    if (wasCurrent)
    {
        emit currentPluginPageRemoved(pluginId);
    }
    return true;
}

QWidget* PluginWidgetHost::show(const QString& pluginId)
{
    if (!isAccessAllowed(pluginId)) return nullptr;
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end() || !stack)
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

    stack->setCurrentWidget(page);
    page->show();
    refreshNavigationSelection();
    return page;
}

void PluginWidgetHost::refreshNavigationSelection()
{
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        const auto& entry = it.value();
        if (!entry.button) continue;
        const bool selected = entry.stack && m_pageStack && isAccessAllowed(it.key())
            && (entry.stack == m_pageStack || (m_pageStack->isAncestorOf(entry.stack) && entry.stack->isVisibleTo(m_pageStack)))
            && ((entry.page && entry.stack->currentWidget() == entry.page)
                || (entry.fallbackPage && entry.stack->currentWidget() == entry.fallbackPage));
        static_cast<BtForm*>(entry.button.data())->setActive(selected);
    }
}

void PluginWidgetHost::setAccessAllowed(const QString& pluginId, bool allowed)
{
    if (!isOnOwnerThread() || pluginId.isEmpty()) return;
    if (allowed) m_deniedPlugins.remove(pluginId);
    else m_deniedPlugins.insert(pluginId);
    auto found = m_entries.find(pluginId);
    if (found == m_entries.end()) return;
    const Entry& entry = found.value();
    if (entry.button) entry.button->setVisible(allowed);
    if (!allowed && entry.stack
        && (entry.stack->currentWidget() == entry.page
            || entry.stack->currentWidget() == entry.fallbackPage))
    {
        // Move off the protected widget before notifying shell navigation.
        for (int index = 0; index < entry.stack->count(); ++index)
        {
            QWidget* candidate = entry.stack->widget(index);
            if (candidate == entry.page || candidate == entry.fallbackPage) continue;
            bool protectedPage = false;
            for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
                if (!isAccessAllowed(it.key())
                    && (candidate == it->page || candidate == it->fallbackPage))
                    protectedPage = true;
            if (!protectedPage) { entry.stack->setCurrentWidget(candidate); break; }
        }
        if (entry.page) entry.page->hide();
        if (entry.fallbackPage) entry.fallbackPage->hide();
        emit currentPluginPageRemoved(pluginId);
    }
}

bool PluginWidgetHost::isAccessAllowed(const QString& pluginId) const
{
    return !m_deniedPlugins.contains(pluginId);
}

bool PluginWidgetHost::prepareForQuiesce(const QString& pluginId,
                                         quint64 generation)
{
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    if (!isOnOwnerThread() || !stack)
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
    if (stack->currentWidget() == entry.page)
    {
        stack->setCurrentWidget(fallback);
    }
    stack->removeWidget(entry.page);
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
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    if (!isOnOwnerThread() || !stack)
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
        stack->currentWidget() == entry.fallbackPage;
    if (stack->indexOf(entry.page) < 0)
    {
        stack->addWidget(entry.page);
    }
    entry.quiescing = false;
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    if (fallbackWasCurrent && isAccessAllowed(pluginId))
    {
        stack->setCurrentWidget(entry.page);
    }
    return true;
}

void PluginWidgetHost::showFailedFallback(const QString& pluginId,
                                          const QString& diagnostic)
{
    QStackedWidget* stack = m_pageTargets.contains(pluginId)
        ? m_pageTargets.value(pluginId).data() : m_pageStack;
    if (!isOnOwnerThread() || !stack)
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
    const bool wasCurrent = stack->currentWidget() == entry.page
        || stack->currentWidget() == entry.fallbackPage;
    destroyPluginPage(entry);
    entry.quiescing = true;
    if (entry.button)
    {
        entry.button->setEnabled(true);
    }
    if (wasCurrent && isAccessAllowed(pluginId)) stack->setCurrentWidget(fallback);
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
    if (!entry.stack)
    {
        return nullptr;
    }

    auto* fallback = new QWidget(entry.stack);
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
    entry.stack->addWidget(fallback);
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
    button->setVisible(isAccessAllowed(pluginId));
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
    if (entry.stack)
    {
        entry.stack->removeWidget(page);
    }
    page->setParent(nullptr);
    delete page;
}

bool PluginWidgetHost::isOnOwnerThread() const
{
    return QThread::currentThread() == thread();
}
