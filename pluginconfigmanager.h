#ifndef PLUGINCONFIGMANAGER_H
#define PLUGINCONFIGMANAGER_H

#include "interface/IConfigManager.h"

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariant>

#include <functional>

class BasicConfigManager : public QObject, public IConfigManager
{
    Q_OBJECT

public:
    explicit BasicConfigManager(QObject* parent = nullptr);

    QVariant get(const QString& key, const QVariant& defaultValue = QVariant()) const override;
    void set(const QString& key, const QVariant& value) override;
    void setMultiple(const QVariantMap& map) override;
    QVariantMap getAll() const override;
    bool contains(const QString& key) const override;
    void remove(const QString& key) override;
    void clear() override;
    bool load(const QString& filePath = QString()) override;
    bool save(const QString& filePath = QString()) override;
    bool reload() override;
    void setHotReloadEnabled(bool enabled) override;
    bool isHotReloadEnabled() const override;
    void watch(const QString& key, std::function<void(const QVariant&)> callback) override;
    void unwatch(const QString& key) override;
    void beginGroup(const QString& group) override;
    void endGroup() override;
    QString currentGroup() const override;
    QStringList allKeys() const override;
    QString getConfigFilePath() const override;
    QList<ConfigItem> getConfigItems() const override;
    void addConfigItem(const ConfigItem& item) override;
    void updateConfigItem(const ConfigItem& item) override;
    void deleteConfigItem(const QString& key) override;
    void deleteGroup(const QString& group) override;
    void renameGroup(const QString& oldGroup, const QString& newGroup) override;
    QStringList groups() const override;

private:
    QString scopedKey(const QString& key) const;
    void notifyWatchers(const QString& key, const QVariant& value);

private:
    QString m_filePath;
    QVariantMap m_values;
    QList<ConfigItem> m_items;
    QStringList m_groupStack;
    bool m_hotReloadEnabled;
    QHash<QString, std::function<void(const QVariant&)>> m_watchers;
};

#endif // PLUGINCONFIGMANAGER_H
