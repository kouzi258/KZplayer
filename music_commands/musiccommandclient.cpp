#include "musiccommandclient.h"
#include "musiccommandparser.h"
#include "musiccommandcatalog.h"
#include <QUuid>
MusicCommandClient::MusicCommandClient(QObject* capability, QObject* parent)
    : QObject(parent), m_capability(capability)
{
    if (capability) connect(capability, &QObject::destroyed, this, [this] { m_pending.clear(); });
    if (auto* host = service())
        m_observation = host->observeFeedback(this, [this] { drain(); });
}
MusicCommandClient::~MusicCommandClient() { close(); }
IHostMusicCommands* MusicCommandClient::service() const {
    return m_capability ? qobject_cast<IHostMusicCommands*>(m_capability.data()) : nullptr;
}
bool MusicCommandClient::available() const { return !m_closed && service(); }
bool MusicCommandClient::submitText(const QString& text) {
    MusicCommandRequest request;
    QString error;
    if (!available()) { emit inputRejected(musicCommandErrorText("PROVIDER_UNAVAILABLE")); return false; }
    if (!parseCommandLine(text, &request, &error, service()->commandCatalog())) { emit inputRejected(error); return false; }
    request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.turnId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pending.insert(request.requestId);
    if (!service()->submit(this, request, &error)) {
        m_pending.remove(request.requestId);
        emit inputRejected(musicCommandErrorText(error));
        return false;
    }
    drain();
    return true;
}
void MusicCommandClient::drain() {
    if (m_draining || m_closed) return;
    m_draining = true;
    QPointer<MusicCommandClient> guard(this);
    while (auto* host = service()) {
        const auto page = host->readFeedback(this, m_cursor, 100);
        if (page.gap) {
            emit inputRejected(QStringLiteral("较早的反馈已过期，已恢复到当前记录。"));
            if (!guard) return;
        }
        if (page.events.isEmpty()) break;
        // Advance before callbacks, which may cancel, close, or destroy us.
        m_cursor = page.nextSequence;
        for (const auto& event : page.events) {
            if (m_closed) break;
            if (event.phase == QStringLiteral("completed")) m_pending.remove(event.requestId);
            emit feedback(event);
            if (!guard) return;
        }
        if (m_closed) break;
    }
    m_draining = false;
}
void MusicCommandClient::cancel() {
    if (!available()) return;
    service()->cancelOwner(this);
    drain();
}
void MusicCommandClient::close() {
    if (m_closed) return;
    // Do not emit UI callbacks from destructor/close. Call cancel() explicitly
    // when the caller wants to display cancellation results before closing.
    m_closed = true;
    m_pending.clear();
    if (auto* host = service()) host->closeOwner(this);
    disconnect(m_observation);
    m_observation = {};
}
