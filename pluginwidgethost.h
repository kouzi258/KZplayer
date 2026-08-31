#ifndef PLUGINWIDGETHOST_H
#define PLUGINWIDGETHOST_H

#include "pluginmetadata.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

class BtForm;
class IPluginWidget;
class QStackedWidget;
class QVBoxLayout;
class QWidget;

class PluginWidgetHost : public QObject
{
    Q_OBJECT

public:
    explicit PluginWidgetHost(QStackedWidget* pageStack,
                              QObject* parent = nullptr);

    void registerNavigationTarget(PluginNavigationPlacement placement,
                                  QWidget* entryParent,
                                  QVBoxLayout* entryLayout);
    bool mount(const QString& pluginId,
               IPluginWidget* pluginWidget,
               PluginNavigationPlacement placement);
    bool unmount(const QString& pluginId);
    QWidget* show(const QString& pluginId);

    bool prepareForQuiesce(const QString& pluginId,
                           quint64 generation);
    bool commitGeneration(const QString& pluginId,
                          quint64 generation,
                          IPluginWidget* pluginWidget,
                          PluginNavigationPlacement placement);
    bool restoreGeneration(const QString& pluginId,
                           quint64 generation);
    void showFailedFallback(const QString& pluginId,
                            const QString& diagnostic);
    bool hasLiveGenerationObjects(const QString& pluginId,
                                  quint64 generation) const;

    bool contains(const QString& pluginId) const;

signals:
    void pluginEntryClicked(const QString& pluginId);
    void currentPluginPageRemoved(const QString& pluginId);

private:
    struct Entry
    {
        QPointer<QWidget> page;
        QPointer<QWidget> fallbackPage;
        QPointer<QWidget> button;
        int pageId = -1;
        quint64 committedGeneration = 0;
        bool quiescing = false;
    };

    struct NavigationTarget
    {
        QWidget* parent = nullptr;
        QVBoxLayout* layout = nullptr;
    };

    void removeEntryButton(const Entry& entry);
    QWidget* ensureFallback(const QString& pluginId, Entry& entry);
    void updateNavigationButton(const QString& pluginId,
                                Entry& entry,
                                IPluginWidget* pluginWidget);
    void destroyPluginPage(Entry& entry);
    bool isOnOwnerThread() const;
    QString pluginIdForPageId(int pageId) const;

private:
    QStackedWidget* m_pageStack;
    QHash<int, NavigationTarget> m_navigationTargets;
    QHash<QString, Entry> m_entries;
    QHash<int, QString> m_pageIdToPluginId;
    int m_nextPageId;
};

#endif // PLUGINWIDGETHOST_H
