#pragma once
#include "interface/IHostMusicCommands.h"
#include <QObject>
#include <QHash>
#include <QMap>
#include <QTemporaryDir>
#include <memory>
#include <QPointer>
#include "musiccommandexecutor.h"

class MusicCommandRuntime final : public QObject, public IHostMusicCommands
{
    Q_OBJECT
    Q_INTERFACES(IHostMusicCommands)
public:
    explicit MusicCommandRuntime(std::function<QJsonObject()> statusReader, QObject* parent = nullptr);
    ~MusicCommandRuntime() override;
    void setExecutor(MusicCommandExecutor* executor);
    void setVideoExecutor(MusicCommandExecutor* executor);
    void setVideoExecutor(MusicCommandExecutor* executor, const QJsonArray& definitions);
    void setPluginTools(const QString& pluginId, QObject* provider);
    // The desktop has a plugin manager. Standalone command hosts can still
    // use the bundled command definitions without loading a widget or DLL.
    void requirePluginBindings();
    QString catalogReadmePath() const;
    QJsonArray commandCatalog() const override;
    bool submit(QObject*, const MusicCommandRequest&, QString* error = nullptr) override;
    MusicCommandFeedbackPage readFeedback(QObject*, quint64 afterSequence, int limit = 100) const override;
    QMetaObject::Connection observeFeedback(QObject*, std::function<void()>) override;
    void cancelOwner(QObject*) override;
    void closeOwner(QObject*) override;
signals:
    void feedbackReady(QObject* owner);
    void catalogChanged();
private:
    struct State;
    struct PluginTool {
        QString pluginId;
        QPointer<QObject> provider;
        QJsonObject definition;
    };
    QMap<QString, PluginTool> m_pluginTools;
    QHash<QString, QJsonObject> m_bindings;
    QHash<QString, QMetaObject::Connection> m_providerDestroyed;
    quint64 m_catalogRevision = 0;
    QString m_videoGeneration;
    QJsonArray m_videoTools;
    QTemporaryDir m_catalogDirectory;
    void writeCatalogReadme();
    std::shared_ptr<State> ensureOwner(QObject*);
    void execute(QObject* owner, const std::shared_ptr<State>&, const QString& id);
    void append(QObject* owner, const std::shared_ptr<State>&, MusicCommandEvent);
    void finish(QObject* owner, const std::shared_ptr<State>&, const QString& id,
                QString outcome, QString code, QJsonObject data = {});
    bool validThread(QObject*) const;
    MusicCommandExecutor* executorFor(const QString& command) const;
    void cancelDomain(bool video);
    void cancelPluginGeneration(const QString& generation);
    std::function<QJsonObject()> m_statusReader;
    QHash<QObject*, std::shared_ptr<State>> m_states;
    QPointer<MusicCommandExecutor> m_executor;
    QPointer<MusicCommandExecutor> m_videoExecutor;
    QMetaObject::Connection m_musicInvalidated;
    QMetaObject::Connection m_musicDestroyed;
    QMetaObject::Connection m_videoInvalidated;
    QMetaObject::Connection m_videoDestroyed;
};
