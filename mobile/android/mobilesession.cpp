#include "mobilesession.h"
#include "mobilelibrary.h"
#include "mobileplayer.h"
#include "account_sync/accountsessionruntime.h"
#include "lan_connection/lanconnectionservice.h"
#include "lan_connection/manualdiscoverysource.h"
#include "platform/android/androidcredentialstores.h"
#include <QDir>
#include <QColor>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>

namespace {
QString stateText(LanConnectionState state)
{
    switch (state) {
    case LanConnectionState::Online: return QStringLiteral("已绑定并连接");
    case LanConnectionState::Connecting: return QStringLiteral("正在连接…");
    case LanConnectionState::PairingRequired: return QStringLiteral("请核对指纹并输入服务器配对码");
    case LanConnectionState::PairingCodeRejected: return QStringLiteral("配对未完成，请检查配对码");
    case LanConnectionState::CertificateMismatch: return QStringLiteral("服务器证书已变化，请核实后移除绑定并重新配对");
    case LanConnectionState::ProtocolMismatch: return QStringLiteral("服务器协议不兼容");
    case LanConnectionState::DeviceRevoked: return QStringLiteral("此设备的授权已被撤销");
    case LanConnectionState::ServerUnavailable: return QStringLiteral("服务器暂时无法连接");
    case LanConnectionState::Offline: return QStringLiteral("尚未连接");
    default: return QStringLiteral("等待连接");
    }
}
}

MobileSession::MobileSession(const QString& dataRoot, QObject* parent) : QObject(parent)
{
    m_settings = new QSettings(QDir(dataRoot).filePath("preferences.ini"), QSettings::IniFormat, this);
    const QString devicePath = QDir(dataRoot).filePath("credentials/devices");
    const QString accountPath = QDir(dataRoot).filePath("credentials/accounts");
    std::unique_ptr<ILanCredentialStore> deviceStore;
    std::unique_ptr<IAccountCredentialStore> accountStore;
#ifdef Q_OS_ANDROID
    deviceStore = std::make_unique<AndroidLanCredentialStore>(devicePath);
    accountStore = std::make_unique<AndroidAccountCredentialStore>(accountPath);
#elif defined(Q_OS_WIN)
    deviceStore = std::make_unique<DpapiLanCredentialStore>(devicePath);
    accountStore = std::make_unique<DpapiAccountCredentialStore>(accountPath);
#else
    deviceStore = std::make_unique<EphemeralLanCredentialStore>();
    accountStore = std::make_unique<EphemeralAccountCredentialStore>();
#endif
    m_persistentCredentials = deviceStore->persistenceAvailable() && accountStore->persistenceAvailable();
    m_connections = std::make_unique<LanConnectionService>(std::move(deviceStore));
    m_accounts = std::make_unique<AccountSessionRuntime>(m_connections.get(), std::move(accountStore));
    m_library = std::make_unique<MobileLibrary>(QDir(dataRoot).filePath("database"), m_connections.get(), m_accounts.get());
    m_player = std::make_unique<MobilePlayer>(dataRoot);
    m_selectedId = m_settings->value("connection/serverId").toString();
    m_connections->observe(this, [this] { refresh(); });
    m_accounts->observe(this, [this] { refresh(); });
    refresh();
    // Discovery and network access are user-triggered in this first mobile slice.
}
MobileSession::~MobileSession() = default;

QVariantList MobileSession::servers() const
{
    auto candidates = m_connections->candidates();
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.serverId < b.serverId;
    });
    QVariantList result;
    for (const auto& candidate : candidates) {
        result.append(QVariantMap{{"serverId", candidate.serverId}, {"name", candidate.displayName},
            {"address", candidate.addresses.isEmpty() ? QString() : candidate.addresses.first().toString()}});
    }
    return result;
}
QVariantMap MobileSession::connection() const
{
    const auto state = m_connections->state(m_selectedId);
    const QString error = m_connections->statusMessage(m_selectedId);
    const QString fingerprint = QString::fromLatin1(m_connections->observedFingerprint(m_selectedId).toHex(':')).toUpper();
    return {{"serverId", m_selectedId}, {"address", m_selectedAddress},
        {"bound", m_connections->requestContext(m_selectedId).isValid()},
        {"busy", state == LanConnectionState::Connecting},
        {"needsPairing", state == LanConnectionState::PairingRequired || state == LanConnectionState::PairingCodeRejected},
        {"fingerprint", fingerprint}, {"status", m_selectedId.isEmpty() ? QStringLiteral("先添加一台音乐服务器") : error.isEmpty() ? stateText(state) : error}};
}
QVariantMap MobileSession::account() const
{
    const auto snapshot = m_accounts->snapshot();
    const bool signedIn = !snapshot.userId.isEmpty();
    const bool busy = snapshot.state == AccountSessionState::Authenticating || snapshot.state == AccountSessionState::Refreshing;
    const bool admin = signedIn && snapshot.serverId == m_selectedId
        && snapshot.state == AccountSessionState::SignedIn
        && (snapshot.roles.contains("admin") || snapshot.roles.contains("owner"));
    return {{"signedIn", signedIn}, {"busy", busy}, {"isAdmin", admin},
        {"name", snapshot.displayName.isEmpty() ? snapshot.userId : snapshot.displayName},
        {"serverId", snapshot.serverId}, {"error", snapshot.errorMessage},
        {"canRegister", m_accounts->canRegister(m_selectedId)}};
}
void MobileSession::refresh()
{
    const auto account = m_accounts->snapshot();
    if (!account.userId.isEmpty()) m_selectedId = account.serverId;
    const auto candidates = servers();
    bool found = false;
    for (const auto& value : candidates) {
        const auto item = value.toMap();
        if (item.value("serverId").toString() == m_selectedId) {
            m_selectedAddress = item.value("address").toString();
            found = true;
            break;
        }
    }
    // /connection/info replaces a provisional manual ID with the actual server ID.
    if (!found) for (const auto& value : candidates) {
        const auto item = value.toMap();
        if (item.value("address").toString() == m_selectedAddress) {
            m_selectedId = item.value("serverId").toString();
            found = true;
            break;
        }
    }
    if (!found && !candidates.isEmpty()) {
        const auto first = candidates.first().toMap();
        m_selectedId = first.value("serverId").toString();
        m_selectedAddress = first.value("address").toString();
    }
    if (candidates.isEmpty()) {
        m_selectedId.clear();
        m_selectedAddress.clear();
    }
    m_settings->setValue("connection/serverId", m_selectedId);
    m_library->setServer(m_selectedId);
    if (!account.userId.isEmpty()) {
        m_playbackUserId = account.userId;
        m_player->setContext(account.serverId, account.userId);
    } else if (!m_playbackUserId.isEmpty()) {
        m_playbackUserId.clear();
        m_player->setContext({}, {});
    } else if (connection().value("bound").toBool() && account.state == AccountSessionState::SignedOut) {
        m_player->setContext(m_selectedId, {});
    }
    emit changed();
}
void MobileSession::setMessage(const QString& value) { m_message = value; emit changed(); }
bool MobileSession::mayChangeServer()
{
    const auto snapshot = m_accounts->snapshot();
    if (!snapshot.userId.isEmpty() || snapshot.state == AccountSessionState::Authenticating
        || snapshot.state == AccountSessionState::Refreshing) {
        setMessage(QStringLiteral("请先退出当前账户，再切换服务器"));
        return false;
    }
    return true;
}
void MobileSession::addServer(const QString& address)
{
    if (!mayChangeServer()) return;
    QString error;
    const auto url = ManualLanDiscoverySource::normalizeAddress(address, &error);
    if (!url.isValid() || url.isEmpty()) { setMessage(error); return; }
    m_player->setContext({}, {});
    m_connections->cancelPendingOperations();
    m_selectedId.clear();
    m_selectedAddress = url.toString();
    m_message.clear();
    m_connections->addManualAddress(url.toString());
    refresh();
}
void MobileSession::selectServer(const QString& serverId)
{
    if (serverId == m_selectedId || !mayChangeServer()) return;
    for (const auto& value : servers()) if (value.toMap().value("serverId").toString() == serverId) {
        m_player->setContext({}, {});
        m_connections->cancelPendingOperations();
        m_selectedId = serverId;
        m_message.clear();
        refresh();
        return;
    }
}
void MobileSession::connectSelected()
{
    if (m_selectedId.isEmpty() || connection().value("busy").toBool()) return;
    m_message.clear();
    m_connections->connectToServer(m_selectedId);
}
void MobileSession::pairSelected(const QString& code, bool fingerprintAccepted)
{
    if (!connection().value("needsPairing").toBool() || connection().value("busy").toBool()) return;
    m_message.clear();
    m_connections->pair(m_selectedId, code.trimmed(), fingerprintAccepted);
}
void MobileSession::forgetSelected()
{
    if (!mayChangeServer() || m_selectedId.isEmpty()) return;
    m_player->setContext({}, {});
    m_connections->cancelPendingOperations();
    m_connections->forget(m_selectedId);
    m_message.clear();
    refresh();
}
void MobileSession::login(const QString& username, const QString& password, bool remember)
{
    if (account().value("busy").toBool() || account().value("signedIn").toBool()) return;
    m_message.clear();
    m_accounts->login(m_selectedId, username.trimmed(), password, remember && m_persistentCredentials);
}
void MobileSession::registerAccount(const QString& username, const QString& displayName,
                                  const QString& password, const QString& confirmation, bool remember)
{
    if (!m_accounts->canRegister(m_selectedId)) { setMessage(QStringLiteral("请先绑定并连接服务器")); return; }
    if (password != confirmation) { setMessage(QStringLiteral("两次输入的密码不一致")); return; }
    m_message.clear();
    m_accounts->registerAccount(m_selectedId, username, displayName, password, remember && m_persistentCredentials);
}
void MobileSession::logout() { m_message.clear(); m_player->setContext({}, {}); m_accounts->logout(); }
void MobileSession::retrySession() { m_accounts->ensureAccessToken(true); }
bool MobileSession::dark() const { return m_settings->value("appearance/dark", false).toBool(); }
QObject* MobileSession::library() const { return m_library.get(); }
QObject* MobileSession::player() const { return m_player.get(); }
void MobileSession::playTrack(const QString& id, bool append)
{
    if (!connection().value("bound").toBool() || account().value("busy").toBool()) {
        setMessage(QStringLiteral("请先连接服务器并等待账户会话就绪")); return;
    }
    const auto profile = m_accounts->snapshot();
    m_player->setContext(m_selectedId, profile.userId);
    m_player->playTracks({m_library->playbackTrack(id)}, append);
}
void MobileSession::playVisible()
{
    if (!connection().value("bound").toBool() || account().value("busy").toBool()) {
        setMessage(QStringLiteral("请先连接服务器并等待账户会话就绪")); return;
    }
    m_player->setContext(m_selectedId, m_accounts->snapshot().userId);
    m_player->playTracks(m_library->playbackTracks(), false);
}
bool MobileSession::reduceMotion() const { return m_settings->value("appearance/reduceMotion", false).toBool(); }
void MobileSession::setReduceMotion(bool value)
{
    if (value == reduceMotion()) return;
    m_settings->setValue("appearance/reduceMotion", value);
    emit themeChanged();
}
void MobileSession::setDark(bool value)
{
    if (value == dark()) return;
    m_settings->setValue("appearance/dark", value);
    emit themeChanged();
}
QVariantMap MobileSession::colors() const
{
    QFile file(dark() ? QStringLiteral(":/mobile/themes/stage_dark.json") : QStringLiteral(":/mobile/themes/studio_light.json"));
    if (!file.open(QIODevice::ReadOnly)) return {};
    auto result = QJsonDocument::fromJson(file.readAll()).object().value("colors").toObject().toVariantMap();
    result.insert("onAccent", QColor(result.value("accent").toString()).lightnessF() > 0.6
        ? QStringLiteral("#272725") : QStringLiteral("#FFFFFF"));
    return result;
}
