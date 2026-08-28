#ifndef PLUGINWIDGETHOST_H
#define PLUGINWIDGETHOST_H

#include "pluginmetadata.h"

#include <QHash>
#include <QObject>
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

    bool contains(const QString& pluginId) const;

signals:
    void pluginEntryClicked(const QString& pluginId);
    void currentPluginPageRemoved(const QString& pluginId);

private:
    struct Entry
    {
        QWidget* page = nullptr;
        BtForm* button = nullptr;
        int pageId = -1;
    };

    struct NavigationTarget
    {
        QWidget* parent = nullptr;
        QVBoxLayout* layout = nullptr;
    };

    void removeEntryButton(const Entry& entry);
    QString pluginIdForPageId(int pageId) const;

private:
    QStackedWidget* m_pageStack;
    QHash<int, NavigationTarget> m_navigationTargets;
    QHash<QString, Entry> m_entries;
    QHash<int, QString> m_pageIdToPluginId;
    int m_nextPageId;
};

#endif // PLUGINWIDGETHOST_H
