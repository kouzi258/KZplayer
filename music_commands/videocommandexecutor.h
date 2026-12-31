#pragma once

#include "musiccommandexecutor.h"

// Resolves the currently started MV plugin for each use. The host owns this
// adapter; no interface pointer or plugin-owned snapshot survives a call.
class VideoCommandExecutor final : public MusicCommandExecutor
{
    Q_OBJECT
public:
    using Provider = std::function<QObject*()>;
    using Resolved = std::function<void(QString source, QString title, QString error)>;
    using BoundResolver = std::function<void(QObject* operation, Resolved resolved)>;
    void setBoundResolver(BoundResolver resolve) { m_resolve = std::move(resolve); }
    explicit VideoCommandExecutor(Provider provider,
                                  std::function<void()> showPlayer = {},
                                  int timeoutMs = 15000,
                                  QObject* parent = nullptr);
    QString contextKey() const override;
    qint64 controlRevision() const override;
    void execute(QObject* owner, QObject* operation,
                 const MusicCommandRequest& request, Completion completion) override;
signals:
    void boundVideoStarted(QObject* operation, const QString& videoSession);

private:
    BoundResolver m_resolve;
    Provider m_provider;
    std::function<void()> m_showPlayer;
    int m_timeoutMs;
};
