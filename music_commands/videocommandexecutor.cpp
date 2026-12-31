#include "videocommandexecutor.h"
#include "interface/IMvPlayerService.h"

#include <QJsonDocument>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <limits>
#include <utility>

namespace {
QJsonObject owned(const QJsonObject& value)
{
    return QJsonDocument::fromJson(QJsonDocument(value).toJson(QJsonDocument::Compact)).object();
}

qint64 revision(const QJsonObject& snapshot)
{
    bool valid = false;
    const qint64 value = snapshot.value("controlRevision").toString().toLongLong(&valid);
    return valid && value >= 0 ? value : -1;
}

bool available(const QJsonObject& snapshot)
{
    return snapshot.value("available").toBool()
           && snapshot.value("state").toString() != QStringLiteral("unavailable")
           && revision(snapshot) >= 0;
}

QJsonObject projection(const QJsonObject& snapshot)
{
    QJsonObject result;
    for (const auto* key : {"state", "title", "positionMs", "durationMs", "seekable",
                            "volume", "muted", "controlRevision", "playbackSessionId"}) {
        if (snapshot.contains(key)) result.insert(key, snapshot.value(key));
    }
    return owned(result);
}

QString failureCode(const QString& code)
{
    // The interface promises machine codes. Fail closed if a provider returns
    // arbitrary diagnostics containing a source path, URL or credentials.
    for (const auto* known : {"VIDEO_UNAVAILABLE", "INVALID_ARGUMENTS", "INVALID_VIDEO_SOURCE",
                              "NO_CURRENT_VIDEO", "VIDEO_PLAYBACK_FAILED",
                              "VIDEO_DIALOG_OPEN", "DIALOG_ALREADY_OPEN"}) {
        if (code == QLatin1String(known)) return QString::fromLatin1(known);
    }
    return QStringLiteral("VIDEO_COMMAND_FAILED");
}

// Owned by the caller's operation. Cancellation deletes this observer, never
// issues another transport command, and never undoes a submitted playback.
class VideoObservation final : public QObject
{
public:
    VideoObservation(VideoCommandExecutor* executor, QObject* owner, QObject* operation,
                     VideoCommandExecutor::Provider provider, std::function<void()> showPlayer,
                     int timeoutMs, MusicCommandExecutor::Completion completion)
        : QObject(operation), m_operation(operation), m_provider(std::move(provider)),
          m_showPlayer(std::move(showPlayer)), m_completion(std::move(completion))
    {
        m_timeout.setSingleShot(true);
        m_timeout.setInterval(qMax(1, timeoutMs));
        m_identityWatch.setInterval(50);
        connect(&m_timeout, &QTimer::timeout, this, [this] {
            QPointer<VideoObservation> guard(this);
            check();
            if (guard && !m_done && (!m_submitting || m_resolving)) finish("timed_out", "VIDEO_TIMEOUT");
        });
        connect(&m_identityWatch, &QTimer::timeout, this, [this] { check(); });
        connect(executor, &QObject::destroyed, this, [this] { cancel(); deleteLater(); });
        connect(owner, &QObject::destroyed, this, [this] { cancel(); deleteLater(); });
    }

    ~VideoObservation() override { cancel(); }

    void startBound(MusicCommandRequest request, VideoCommandExecutor::BoundResolver resolve)
    {
        if (!request.arguments.isEmpty()) { finish("failed", "INVALID_ARGUMENTS"); return; }
        if (!resolve) { finish("failed", "NO_BOUND_VIDEO"); return; }
        QPointer<VideoObservation> guard(this);
        const auto factory = m_provider;
        auto* initial = factory ? factory() : nullptr;
        if (!guard) return;
        m_serviceObject = initial;
        if (!capture()) return;
        if (request.expectedControlRevision < 0) request.expectedControlRevision = revision(m_snapshot);
        m_resolving = true;
        m_timeout.start();
        resolve(m_operation, [guard, request](QString source, QString title, QString error) mutable {
            if (!guard || guard->m_done || !guard->m_resolving) return;
            guard->m_resolving = false;
            if (!guard->capture()) return;
            if (!error.isEmpty() || source.isEmpty()) {
                guard->finish("failed", error == "STALE_CONTEXT" || error == "NO_CURRENT_TRACK"
                                            ? error : QStringLiteral("NO_BOUND_VIDEO"));
                return;
            }
            // Only the host's binding resolver can supply the URL or title.
            guard->m_boundTitle = title.left(256);
            request.command = QStringLiteral("video.play");
            request.arguments = {{"source",source}};
            guard->start(request);
        });
    }

    void start(const MusicCommandRequest& request)
    {
        const QString command = request.command;
        const bool transport = command == "video.play" || command == "video.pause"
                               || command == "video.resume" || command == "video.stop";
        if (!transport && command != "video.open" && command != "video.status") {
            finish("failed", "UNKNOWN_COMMAND");
            return;
        }
        const bool validArguments = command == "video.play"
            ? request.arguments.size() == 1 && request.arguments.value("source").isString()
                  && !request.arguments.value("source").toString().trimmed().isEmpty()
            : request.arguments.isEmpty();
        if (!validArguments) {
            finish("failed", "INVALID_ARGUMENTS");
            return;
        }

        QPointer<VideoObservation> guard(this);
        const auto factory = m_provider;
        QObject* initial = factory ? factory() : nullptr;
        if (!guard) return;
        m_serviceObject = initial;
        if (!capture()) return;
        if (command == "video.status") {
            finish("succeeded", "OK", false);
            return;
        }
        const qint64 beforeRevision = revision(m_snapshot);
        const QString beforeSession = m_snapshot.value("playbackSessionId").toString();
        if (request.expectedControlRevision >= 0
            && request.expectedControlRevision != beforeRevision) {
            finish("superseded", "SUPERSEDED");
            return;
        }

        m_targetState = command == "video.pause" ? QStringLiteral("paused")
                        : command == "video.stop" ? QStringLiteral("stopped")
                                                  : QStringLiteral("playing");
        m_destroyed = connect(m_serviceObject, &QObject::destroyed, this, [this] {
            // executeVideoCommand may destroy its operation reentrantly.
            if (!m_submitting) finish("failed", "VIDEO_UNAVAILABLE");
        });
        auto* service = qobject_cast<IMvPlayerService*>(m_serviceObject.data());
        const auto observed = service->observeVideo(this, [guard] {
            if (guard) guard->check();
        });
        if (!guard) {
            QObject::disconnect(observed);
            return;
        }
        m_observed = observed;
        if (!m_observed) {
            finish("failed", "VIDEO_UNAVAILABLE");
            return;
        }
        m_timeout.start();
        m_identityWatch.start();

        if ((command == "video.play" || command == "video.resume" || command == "video.open")
            && m_showPlayer) {
            const auto show = m_showPlayer;
            show();
            if (!guard) return;
        }
        if (!capture()) return;
        if (revision(m_snapshot) != beforeRevision
            || m_snapshot.value("playbackSessionId").toString() != beforeSession) {
            finish("superseded", "SUPERSEDED");
            return;
        }
        service = qobject_cast<IMvPlayerService*>(m_serviceObject.data());
        QString error;
        auto args = request.arguments;
        if (!m_boundTitle.isEmpty()) args.insert("title", m_boundTitle);
        const bool admitted = service->executeVideoCommand(command, args, &error);
        if (!guard || m_done) return;
        m_submitted = admitted;
        m_operation->setProperty("submitted", m_submitted);
        if (!guard || m_done) return;
        m_submitting = false;
        if (!capture()) return;
        m_revision = revision(m_snapshot);
        m_session = m_snapshot.value("playbackSessionId").toString();
        m_submitted = admitted || m_revision != beforeRevision;
        m_operation->setProperty("submitted", m_submitted);
        if (!guard || m_done) return;
        // More than this command advanced the revision during its synchronous
        // call; an intervening user command owns the resulting state.
        if (beforeRevision == std::numeric_limits<qint64>::max()
            || m_revision > beforeRevision + 1 || m_revision < beforeRevision) {
            finish("superseded", "SUPERSEDED");
            return;
        }
        if (!admitted) {
            finish("failed", failureCode(error));
            return;
        }
        if (m_revision != beforeRevision + 1) {
            finish("failed", "VIDEO_COMMAND_FAILED");
            return;
        }
        if (command == "video.open") {
            if (m_snapshot.value("fileDialogOpen").toBool())
                finish("succeeded", "DIALOG_OPENED");
            else
                finish("failed", "VIDEO_COMMAND_FAILED");
            return;
        }
        check();
    }

private:
    bool capture()
    {
        if (m_done) return false;
        QPointer<VideoObservation> guard(this);
        const auto factory = m_provider;
        QObject* current = factory ? factory() : nullptr;
        if (!guard) return false;
        if (!m_serviceObject || current != m_serviceObject.data()
            || current->thread() != thread()) {
            finish("failed", "VIDEO_UNAVAILABLE");
            return false;
        }
        auto* service = qobject_cast<IMvPlayerService*>(current);
        if (!service) {
            finish("failed", "VIDEO_UNAVAILABLE");
            return false;
        }
        const auto snapshot = owned(service->videoState());
        if (!guard) return false;
        QObject* afterSnapshot = factory ? factory() : nullptr;
        if (!guard) return false;
        if (!m_serviceObject || afterSnapshot != m_serviceObject.data() || !available(snapshot)) {
            finish("failed", "VIDEO_UNAVAILABLE");
            return false;
        }
        m_snapshot = snapshot;
        return true;
    }

    void check()
    {
        if (m_done || m_submitting || !capture()) return;
        if (revision(m_snapshot) != m_revision
            || m_snapshot.value("playbackSessionId").toString() != m_session) {
            finish("superseded", "SUPERSEDED");
            return;
        }
        const auto state = m_snapshot.value("state").toString();
        if (state == "error") finish("failed", "VIDEO_PLAYBACK_FAILED");
        else if (state == m_targetState)
            finish("succeeded", state == "playing" ? "PLAYING" : "OK");
    }

    void cancel()
    {
        m_done = true;
        m_timeout.stop();
        m_identityWatch.stop();
        QObject::disconnect(m_observed);
        QObject::disconnect(m_destroyed);
        m_completion = {};
    }

    void finish(const QString& outcome, const QString& code, bool includeSubmitted = true)
    {
        if (m_done) return;
        auto completion = std::move(m_completion);
        auto data = projection(m_snapshot);
        if (includeSubmitted) data.insert("submitted", m_submitted);
        cancel();
        deleteLater();
        // Completion can synchronously destroy this object and its parent.
        if (completion) completion(outcome, code, data);
    }

    QPointer<QObject> m_operation;
    QPointer<QObject> m_serviceObject;
    VideoCommandExecutor::Provider m_provider;
    std::function<void()> m_showPlayer;
    MusicCommandExecutor::Completion m_completion;
    QJsonObject m_snapshot;
    QMetaObject::Connection m_observed;
    QMetaObject::Connection m_destroyed;
    QTimer m_timeout;
    QTimer m_identityWatch;
    QString m_targetState;
    QString m_boundTitle;
    bool m_resolving = false;
    QString m_session;
    qint64 m_revision = -1;
    bool m_submitting = true;
    bool m_submitted = false;
    bool m_done = false;
};
}

VideoCommandExecutor::VideoCommandExecutor(Provider provider, std::function<void()> showPlayer,
                                         int timeoutMs, QObject* parent)
    : MusicCommandExecutor(parent), m_provider(std::move(provider)),
      m_showPlayer(std::move(showPlayer)), m_timeoutMs(qMax(1, timeoutMs))
{}

QString VideoCommandExecutor::contextKey() const { return QStringLiteral("video"); }

qint64 VideoCommandExecutor::controlRevision() const
{
    if (QThread::currentThread() != thread() || !m_provider) return -1;
    QThread* const affinity = thread();
    const auto factory = m_provider;
    QPointer<QObject> object(factory());
    if (!object || object->thread() != affinity) return -1;
    auto* service = qobject_cast<IMvPlayerService*>(object.data());
    if (!service) return -1;
    const auto snapshot = owned(service->videoState());
    return object && available(snapshot) ? revision(snapshot) : -1;
}

void VideoCommandExecutor::execute(QObject* owner, QObject* operation,
                                   const MusicCommandRequest& request, Completion completion)
{
    if (!completion) return;
    if (QThread::currentThread() != thread() || !owner || !operation
        || owner->thread() != thread() || operation->thread() != thread()) {
        completion("failed", "INVALID_OWNER", {});
        return;
    }
    if (request.command == "video.current") {
        auto bound = [this, operation, done = std::move(completion)](QString outcome, QString code, QJsonObject data) {
            if (outcome == "succeeded") emit boundVideoStarted(operation, data.value("playbackSessionId").toString());
            done(outcome, code, data);
        };
        auto* observation = new VideoObservation(this, owner, operation, m_provider,
                                                 m_showPlayer, m_timeoutMs, std::move(bound));
        observation->startBound(request, m_resolve);
        return;
    }
    auto* observation = new VideoObservation(this, owner, operation, m_provider,
                                             m_showPlayer, m_timeoutMs, std::move(completion));
    observation->start(request);
}
