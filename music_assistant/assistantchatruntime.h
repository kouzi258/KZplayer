#pragma once
#include "chathistorystore.h"
#include "spokenlibrary.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostAssistantSessions.h"
#include "interface/IHostAssistantPresence.h"
#include "interface/IHostMusicCommands.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSet>
#include <QMap>
#include <QTimer>
#include <memory>

struct AssistantModelConfig
{
    QUrl endpoint = QUrl(QStringLiteral("https://ws-8gbk6azj9vmf2zhn.cn-beijing.maas.aliyuncs.com/"
                                        "compatible-mode/v1/chat/completions"));
    QString model = QStringLiteral("deepseek-v4.1-flash");
    std::function<QString()> keyReader;
    int turnTimeoutMs = 180000;
    bool preferLocalControls = true;
    static QString environmentKey();
};

class AssistantChatRuntime final : public QObject, public IHostAssistantChat, public IHostAssistantPresence,
                                   public IHostAssistantSessions
{
    Q_OBJECT
    Q_INTERFACES(IHostAssistantChat IHostAssistantPresence IHostAssistantSessions)
  public:
    AssistantChatRuntime(QObject *commands, QString databasePath, bool writable,
                         std::function<qint64()> revisionReader, QObject *parent = nullptr,
                         AssistantModelConfig config = {},
                         QNetworkAccessManager *network = nullptr);
    ~AssistantChatRuntime() override;
    QObject* createPrivateChat() override;
    QStringList availableTools() const override;
    void invalidateContext();
    QJsonArray history() const override;
    QJsonObject chatState() const override;
    bool sendMessage(const QString &text, QString *error = nullptr) override;
    bool sendIdleHeartbeat() override;
    void cancelIdleHeartbeat() override;
    void cancelReply() override;
    QMetaObject::Connection observeChat(QObject *context, std::function<void()> callback) override;
    static QSet<QString> allowedWrites(const QString &text);
  signals:
    void changed();
    void contextInvalidated();

  private:
    bool startTurn(const QString &text, bool heartbeat, QString *error);
    IHostMusicCommands *commands() const;
    void requestCompletion();
    void consumeResponse(const QByteArray &bytes);
    void runNextTool();
    void drainFeedback();
    void appendToolResult(const QJsonObject &result);
    void verifyPlayback();
    void finishPlaybackReply(const QJsonObject &statusResult);
    void finish(const QString &reply, const QString &emotion = "none", bool bubble = false,
                const QString &state = "error");
    QJsonArray modelTools() const;
    QString systemPrompt() const;
    void preparePluginTools(const QString& text);
    void prepareModelTurn(const QString& text);
    QString pluginFeedback() const;
    void abandonNetwork();
    QPointer<QObject> m_commands;
    std::unique_ptr<ChatHistoryStore> m_history;
    AssistantModelConfig m_config;
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    std::function<qint64()> m_revisionReader;
    QTimer m_deadline;
    QJsonArray m_messages, m_tools;
    bool m_directTurn = false;
    QStringList m_directReplies;
    QJsonObject m_directStep;
    SpokenLibrary m_library;
    QSet<QString> m_allowedWrites;
    QHash<QString, QString> m_toolGenerations;
    QMap<QString, QJsonArray> m_pluginArguments;
    QMap<QString, QJsonObject> m_knownPluginIntents;
    QMap<QString, QJsonObject> m_pluginResults;
    QSet<QString> m_videoSources;
    bool m_videoTurn = false;
    bool m_videoOnlyTurn = false;
    QString m_turn, m_pendingRequest, m_toolCallId, m_status, m_error;
    QString m_pendingCommand;
    QString m_pendingDigest;
    QHash<QString, QJsonObject> m_writeResults;
    QString m_requestedTransport, m_transportCommand;
    QJsonObject m_transportResult, m_lastToolFailure;
    QJsonObject m_pageResult;
    QString m_controlIntent;
    QJsonObject m_volumeReference;
    QJsonObject m_startupGreeting;
    QString m_sessionId, m_startedUtc;
    qint64 m_visibleAfterOrdinal = 0;
    quint64 m_sessionTurn = 0;
    QByteArray m_response;
    qint64 m_revision = -1;
    quint64 m_cursor = 0;
    int m_toolCount = 0;
    bool m_busy = false;
    bool m_formatRepair = false;
    bool m_actionRepair = false;
    bool m_requireTool = false;
    bool m_verifyingPlayback = false;
    bool m_draining = false;
    bool m_heartbeat = false;
    QString m_responseAction = QStringLiteral("none");
};
