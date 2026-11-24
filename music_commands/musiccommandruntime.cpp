#include "musiccommandruntime.h"
#include "musiccommandcatalog.h"
#include "musiccommandjournal.h"
#include <QJsonDocument>
#include <QPointer>
#include <QThread>
#include <QMap>

namespace {
QString owned(const QString& value) { return QString(value.constData(), value.size()); }
QJsonObject ownedJson(const QJsonObject& value) {
    return QJsonDocument::fromJson(QJsonDocument(value).toJson(QJsonDocument::Compact)).object();
}
}
struct MusicCommandRuntime::State {
    struct Entry { MusicCommandRequest request; QByteArray digest; bool done = false;
                   QString context; QPointer<QObject> operation;
                   QPointer<MusicCommandExecutor> executor; };
    bool closed = false;
    int pending = 0;
    quint64 callbackId = 0;
    QHash<QString, Entry> requests;
    QMap<quint64, std::function<void()>> callbacks;
    QList<QMetaObject::Connection> connections;
    MusicCommandJournal journal;
};
MusicCommandRuntime::MusicCommandRuntime(std::function<QJsonObject()> reader, QObject* parent)
    : QObject(parent), m_statusReader(std::move(reader)) {}
MusicCommandRuntime::~MusicCommandRuntime()
{
    const auto owners = m_states.keys();
    for (auto* owner : owners) closeOwner(owner);
}
bool MusicCommandRuntime::validThread(QObject* owner) const
{
    return owner && QThread::currentThread() == thread() && owner->thread() == thread();
}
std::shared_ptr<MusicCommandRuntime::State> MusicCommandRuntime::ensureOwner(QObject* owner)
{
    if (!validThread(owner)) return {};
    if (m_states.contains(owner)) return m_states.value(owner);
    auto state = std::make_shared<State>();
    m_states.insert(owner, state);
    connect(owner, &QObject::destroyed, this, [this, owner] {
        closeOwner(owner);
        m_states.remove(owner);
    });
    return state;
}
QJsonArray MusicCommandRuntime::commandCatalog() const {
    return musicCommandCatalog(m_executor != nullptr, m_videoExecutor != nullptr);
}
MusicCommandExecutor* MusicCommandRuntime::executorFor(const QString& command) const {
    return command.startsWith("video.") ? m_videoExecutor.data() : m_executor.data();
}
void MusicCommandRuntime::cancelDomain(bool video) {
    for (auto* owner : m_states.keys()) {
        const auto state = m_states.value(owner);
        if (!state || state->closed) continue;
        for (const auto& id : state->requests.keys()) {
            const auto entry = state->requests.value(id);
            if (entry.done || entry.request.command.startsWith("video.") != video) continue;
            finish(owner, state, id, "cancelled", "CANCELLED",
                {{"submitted", entry.operation && entry.operation->property("submitted").toBool()}});
            delete entry.operation.data();
        }
    }
}
void MusicCommandRuntime::setExecutor(MusicCommandExecutor* executor) {
    if (m_executor == executor) return;
    disconnect(m_musicInvalidated);
    disconnect(m_musicDestroyed);
    cancelDomain(false);
    m_executor = executor;
    if (executor) m_musicInvalidated = connect(executor, &MusicCommandExecutor::contextInvalidated, this, [this] {
        cancelDomain(false);
    });
    if (executor) m_musicDestroyed = connect(executor, &QObject::destroyed, this, [this] { cancelDomain(false); });
}
void MusicCommandRuntime::setVideoExecutor(MusicCommandExecutor* executor) {
    if (m_videoExecutor == executor) return;
    disconnect(m_videoInvalidated);
    disconnect(m_videoDestroyed);
    cancelDomain(true);
    m_videoExecutor = executor;
    if (executor) m_videoInvalidated = connect(executor, &MusicCommandExecutor::contextInvalidated, this, [this] {
        cancelDomain(true);
    });
    if (executor) m_videoDestroyed = connect(executor, &QObject::destroyed, this, [this] { cancelDomain(true); });
}
bool MusicCommandRuntime::submit(QObject* owner, const MusicCommandRequest& input, QString* error)
{
    if (error) error->clear();
    const auto reject = [error](const QString& code) { if (error) *error = code; return false; };
    if (!validThread(owner)) return reject(QStringLiteral("INVALID_OWNER"));
    auto state = ensureOwner(owner);
    if (state->closed) return reject(QStringLiteral("OWNER_CLOSED"));
    if (input.protocolVersion != 1 || input.requestId.isEmpty() || input.turnId.isEmpty()
        || input.requestId.size() > 128 || input.turnId.size() > 128 || input.command.size() > 64
        || QJsonDocument(input.arguments).toJson(QJsonDocument::Compact).size() > 8192)
        return reject(QStringLiteral("INVALID_REQUEST"));
    const QByteArray digest = QJsonDocument(QJsonObject{
        {"command", input.command}, {"arguments", input.arguments},
        {"turnId", input.turnId}, {"revision", QString::number(input.expectedControlRevision)}
    }).toJson(QJsonDocument::Compact);
    const auto previous = state->requests.constFind(input.requestId);
    if (previous != state->requests.cend())
        return previous->digest == digest ? true : reject(QStringLiteral("REQUEST_ID_CONFLICT"));
    if (state->pending >= 16) return reject(QStringLiteral("QUEUE_FULL"));
    // Never evict idempotency keys during a live session. Bound retained memory
    // by refusing new requests once the session budget is exhausted.
    if (state->requests.size() >= 4096) return reject(QStringLiteral("SESSION_FULL"));
    MusicCommandRequest request = input;
    request.requestId = owned(input.requestId);
    request.turnId = owned(input.turnId);
    request.command = owned(input.command);
    request.arguments = ownedJson(input.arguments);
    auto* executor = executorFor(request.command);
    if (executor && request.expectedControlRevision < 0)
        request.expectedControlRevision = executor->controlRevision();
    state->requests.insert(request.requestId, {request, digest, false,
        executor ? executor->contextKey() : QString(), {}, executor});
    ++state->pending;
    append(owner, state, {0, request.requestId, request.turnId,
                          QStringLiteral("accepted"), {}, QStringLiteral("ACCEPTED"), {}});
    QPointer<QObject> guard(owner);
    QMetaObject::invokeMethod(this, [this, guard, state, id = request.requestId] {
        if (guard && !state->closed && m_states.value(guard.data()) == state)
            execute(guard.data(), state, id);
    }, Qt::QueuedConnection);
    return true;
}
void MusicCommandRuntime::append(QObject* owner, const std::shared_ptr<State>& state, MusicCommandEvent event)
{
    state->journal.append(std::move(event));
    emit feedbackReady(owner);
}
void MusicCommandRuntime::execute(QObject* owner, const std::shared_ptr<State>& state, const QString& id)
{
    auto it = state->requests.find(id);
    if (it == state->requests.end() || it->done || state->closed) return;
    const MusicCommandRequest request = it->request;
    QString code = validateMusicCommand(request.command, request.arguments);
    QJsonObject result;
    auto* executor = executorFor(request.command);
    if (code.isEmpty() && executor && request.command != "help") {
        if (it->executor != executor || it->context != executor->contextKey()) {
            finish(owner, state, id, "failed", "STALE_CONTEXT");
            return;
        }
        auto* operation = new QObject(this);
        it->operation = operation;
        QPointer<MusicCommandRuntime> guard(this);
        executor->execute(owner, operation, request,
            [guard, owner, state, id](QString outcome, QString resultCode, QJsonObject data) {
                if (guard) guard->finish(owner, state, id, outcome, resultCode, data);
            });
        return;
    }
    if (code.isEmpty()) {
        if (request.command == "help") result.insert("commands", commandCatalog());
        else if (request.command.startsWith("video.")) code = QStringLiteral("VIDEO_UNAVAILABLE");
        else if (request.command != "status") code = QStringLiteral("PROVIDER_UNAVAILABLE");
        else if (m_statusReader) {
            const auto snapshot = m_statusReader();
            // An explicit projection keeps future snapshot fields (paths/tokens)
            // out of both the model and the terminal by default.
            for (const auto& key : {"state", "title", "artist", "positionMs", "durationMs",
                                   "volume", "muted", "mode", "queueSize", "currentIndex"})
                if (snapshot.contains(key)) result.insert(key, snapshot.value(key));
        } else code = QStringLiteral("PROVIDER_UNAVAILABLE");
    }
    finish(owner, state, id, code.isEmpty() ? "succeeded" : "failed",
           code.isEmpty() ? "OK" : code, result);
}
void MusicCommandRuntime::finish(QObject* owner, const std::shared_ptr<State>& state,
    const QString& id, QString outcome, QString code, QJsonObject data) {
    auto it = state->requests.find(id);
    if (state->closed || it == state->requests.end() || it->done) return;
    it->done = true;
    const auto request = it->request;
    if (it->operation) {
        auto* operation = it->operation.data();
        it->operation = nullptr;
        operation->deleteLater();
    }
    --state->pending;
    append(owner, state, {0, request.requestId, request.turnId,
        QStringLiteral("completed"), owned(outcome), owned(code), ownedJson(data)});
}
MusicCommandFeedbackPage MusicCommandRuntime::readFeedback(QObject* owner, quint64 after, int limit) const
{
    if (!validThread(owner)) return {};
    const auto state = m_states.value(owner);
    return state && !state->closed ? state->journal.read(after, limit) : MusicCommandFeedbackPage{};
}
QMetaObject::Connection MusicCommandRuntime::observeFeedback(QObject* owner, std::function<void()> callback)
{
    const auto state = ensureOwner(owner);
    if (!state || state->closed || !callback) return {};
    const quint64 id = ++state->callbackId;
    state->callbacks.insert(id, std::move(callback));
    std::weak_ptr<State> weak = state;
    auto connection = connect(this, &MusicCommandRuntime::feedbackReady, owner,
        [weak, owner, id](QObject* target) {
            if (target != owner) return;
            const auto live = weak.lock();
            if (!live || live->closed) return;
            const auto callback = live->callbacks.value(id);
            if (callback) callback();
        }, Qt::QueuedConnection);
    state->connections.append(connection);
    return connection;
}
void MusicCommandRuntime::cancelOwner(QObject* owner)
{
    if (QThread::currentThread() != thread()) return;
    const auto state = m_states.value(owner);
    if (!state || state->closed) return;
    const auto keys = state->requests.keys();
    for (const auto& key : keys) {
        const auto entry = state->requests.value(key);
        if (entry.done) continue;
        QJsonObject data;
        if (entry.operation) data.insert("submitted", entry.operation->property("submitted").toBool());
        finish(owner, state, key, "cancelled", "CANCELLED", data);
        // Cancel immediately; deferred deletion alone could still deliver a reply.
        delete entry.operation.data();
    }
}
void MusicCommandRuntime::closeOwner(QObject* owner)
{
    if (QThread::currentThread() != thread()) return;
    const auto state = m_states.value(owner);
    if (!state || state->closed) return;
    cancelOwner(owner);
    state->closed = true;
    for (const auto& connection : state->connections) disconnect(connection);
    state->connections.clear();
    state->callbacks.clear();
    state->requests.clear();
    state->journal.clear();
    if (m_executor) m_executor->releaseOwner(owner);
    if (m_videoExecutor && m_videoExecutor != m_executor) m_videoExecutor->releaseOwner(owner);
}
