#pragma once

#include "musiccommandexecutor.h"

// Resolves the currently started MV plugin for each use. The host owns this
// adapter; no interface pointer or plugin-owned snapshot survives a call.
class VideoCommandExecutor final : public MusicCommandExecutor
{
    Q_OBJECT
public:
    using Provider = std::function<QObject*()>;
    explicit VideoCommandExecutor(Provider provider,
                                  std::function<void()> showPlayer = {},
                                  int timeoutMs = 15000,
                                  QObject* parent = nullptr);
    QString contextKey() const override;
    qint64 controlRevision() const override;
    void execute(QObject* owner, QObject* operation,
                 const MusicCommandRequest& request, Completion completion) override;

private:
    Provider m_provider;
    std::function<void()> m_showPlayer;
    int m_timeoutMs;
};
