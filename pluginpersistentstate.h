#ifndef PLUGINPERSISTENTSTATE_H
#define PLUGINPERSISTENTSTATE_H

#include <QHash>
#include <QString>
#include <QStringList>

class PluginPersistentState
{
public:
    explicit PluginPersistentState(const QString& filePath = QString());

    void setFilePath(const QString& filePath);
    QString filePath() const;

    QHash<QString, bool> activationOverrides() const;
    void saveActivationOverrides(const QHash<QString, bool>& overrides) const;

private:
    QString m_filePath;
};

#endif // PLUGINPERSISTENTSTATE_H
