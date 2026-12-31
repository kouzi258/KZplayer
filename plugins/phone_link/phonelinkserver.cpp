#include "phonelinkserver.h"
#include "interface/IHostAssistantChat.h"
#include "library_core/audioformats.h"
#include "interface/IHostAssistantSessions.h"
#include <QJsonArray>
#include <QCoreApplication>
#include <QSettings>
#include <QUuid>
#include <QSslServer>
#include <QSslSocket>
#include <QSslKey>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QCryptographicHash>
#include <QUdpSocket>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include "interface/IPlaybackRate.h"
#include <QScopeGuard>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#endif

namespace {
// One 1000-character message including JSON escapes and the session header.
constexpr int requestLimit = 8192;
constexpr int legacyBlock = 384 * 1024;
// A multiple of the original checkpoint size, including after a downgrade.
constexpr int transferBlock = 4 * legacyBlock;
constexpr int idleTimeoutMs = 12000;
bool identity(QSslConfiguration& tls)
{
#ifdef Q_OS_WIN
    // An ephemeral Windows key container. No private key or CA is shipped with the player.
    NCRYPT_PROV_HANDLE provider = 0;
    if (NCryptOpenStorageProvider(&provider,MS_KEY_STORAGE_PROVIDER,0)) return false;
    auto release = qScopeGuard([&]{ NCryptFreeObject(provider); });
    NCRYPT_KEY_HANDLE key = 0;
    if (NCryptCreatePersistedKey(provider,&key,NCRYPT_RSA_ALGORITHM,nullptr,0,0)) return false;
    auto destroy = qScopeGuard([&]{ NCryptFreeObject(key); });
    DWORD policy = NCRYPT_ALLOW_EXPORT_FLAG | NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG;
    DWORD bits = 2048;
    if (NCryptSetProperty(key,NCRYPT_EXPORT_POLICY_PROPERTY,reinterpret_cast<PBYTE>(&policy),sizeof(policy),0)
        || NCryptSetProperty(key,NCRYPT_LENGTH_PROPERTY,reinterpret_cast<PBYTE>(&bits),sizeof(bits),0)
        || NCryptFinalizeKey(key,0)) return false;
    BYTE name[256];
    DWORD length = sizeof(name);
    if (!CertStrToNameW(X509_ASN_ENCODING,L"CN=QtMusic Link",CERT_X500_NAME_STR,nullptr,name,&length,nullptr)) return false;
    CERT_NAME_BLOB subject{length,name};
    CRYPT_ALGORITHM_IDENTIFIER algorithm{};
    algorithm.pszObjId = const_cast<LPSTR>(szOID_RSA_SHA256RSA);
    auto* certificate = CertCreateSelfSignCertificate(key,&subject,CERT_CREATE_SELFSIGN_NO_KEY_INFO,nullptr,
                                                      &algorithm,nullptr,nullptr,nullptr);
    if (!certificate) { qWarning()<<"phone link: certificate"<<GetLastError(); return false; }
    auto freeCert = qScopeGuard([&]{ CertFreeCertificateContext(certificate); });
    QSslCertificate cert(QByteArray(reinterpret_cast<char*>(certificate->pbCertEncoded),certificate->cbCertEncoded),QSsl::Der);
    BYTE blob[4096], der[4096];
    DWORD size = sizeof(blob), encoded = sizeof(der);
    auto wipe = qScopeGuard([&]{ SecureZeroMemory(blob,sizeof(blob)); SecureZeroMemory(der,sizeof(der)); });
    if (NCryptExportKey(key,0,LEGACY_RSAPRIVATE_BLOB,nullptr,blob,sizeof(blob),&size,0)
        || !CryptEncodeObject(X509_ASN_ENCODING,PKCS_RSA_PRIVATE_KEY,blob,der,&encoded)) {
        qWarning()<<"phone link: key encoding"<<GetLastError(); return false;
    }
    QSslKey secret(QByteArray(reinterpret_cast<char*>(der),encoded),QSsl::Rsa,QSsl::Der);
    if (secret.isNull() || cert.isNull()) {
        qWarning()<<"phone link: SSL identity import"<<secret.isNull()<<cert.isNull(); return false;
    }
    tls.setLocalCertificate(cert);
    tls.setPrivateKey(secret);
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    tls.setPeerVerifyMode(QSslSocket::VerifyNone);
    return true;
#else
    Q_UNUSED(tls)
    return false;
#endif
}
void respond(QSslSocket* s, QJsonObject message, const QByteArray& body = {})
{
    // Half duplex. Only a complete request with a successful reply can
    // opt into reuse. Each subsequent header still goes through read().
    const bool keep = s->property("continuous").toBool() && !message.contains("error")
                      && !s->bytesAvailable();
    if (keep) {
        message.insert("keepAlive", true);
        message.insert("maxPart", transferBlock);
    }
    s->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    if (!body.isEmpty()) s->write(body);
    if (!keep) {
        s->disconnectFromHost();
        return;
    }
    s->setProperty("continuous", false);
    s->setProperty("answered", false);
    s->setReadBufferSize(requestLimit);
    if (auto* timer = s->findChild<QTimer*>("linkDeadline", Qt::FindDirectChildrenOnly))
        timer->start(idleTimeoutMs);
}
}

PhoneLinkServer::PhoneLinkServer(IPhonePlayback* host, QObject* parent) : QObject(parent), m_host(host)
{
    m_expiry.setSingleShot(true);
    connect(&m_expiry,&QTimer::timeout,this,&PhoneLinkServer::revoke);
    connect(&m_announcements,&QTimer::timeout,this,[this] {
        if (!m_server || paired() || m_broadcast.isNull()) return;
        QUdpSocket udp;
        if (udp.bind(m_server->serverAddress(),0))
            udp.writeDatagram("QtMusic.Link.1",m_broadcast,port);
    });
}
PhoneLinkServer::~PhoneLinkServer() { stop(); }

bool PhoneLinkServer::start(QHostAddress address, QHostAddress broadcast)
{
    if (active()) return true;
    error.clear();
    if (!m_host || (!address.isLoopback() && !address.isPrivateUse())) {
        error = tr("请选择局域网 IPv4 地址"); return false;
    }
    auto tls = QSslConfiguration::defaultConfiguration();
    if (!QSslSocket::supportsSsl() || !identity(tls)) {
        qWarning()<<"phone link: TLS backend"<<QSslSocket::activeBackend()<<QSslSocket::supportsSsl();
        error = tr("无法生成临时证书，请检查 Windows TLS 组件"); return false;
    }
    m_fingerprint = tls.localCertificate().toDer();
    auto* server = new QSslServer(this);
    server->setSslConfiguration(tls);
    server->setHandshakeTimeout(5000);
    server->setMaxPendingConnections(12);
    if (!server->listen(address,port)) { error = server->errorString(); delete server; return false; }
    // A non-secret library identifier lets a freshly approved phone match old tasks.
    // Never persist the pairing token, TLS key or the phone's permissions.
    QSettings ids(QCoreApplication::applicationDirPath()+"/user_data/phone-link.ini",QSettings::IniFormat);
    auto library = QUuid::fromString(ids.value("libraryId").toString());
    if (library.isNull()) {
        library = QUuid::createUuid();
        ids.setValue("libraryId",library.toString(QUuid::WithoutBraces));
        ids.sync();
    }
    m_libraryId = library.toString(QUuid::WithoutBraces);
    m_server = server;
    connect(server,&QSslServer::startedEncryptionHandshake,server,[server](QSslSocket* socket) {
        if (server->findChildren<QSslSocket*>().size() > 16) socket->abort();
    });
    connect(server,&QTcpServer::pendingConnectionAvailable,this,[this,server] {
        while (auto* pending = server->nextPendingConnection()) {
            auto* s = qobject_cast<QSslSocket*>(pending);
            if (!s) { pending->deleteLater(); continue; }
            connect(s,&QSslSocket::disconnected,s,&QObject::deleteLater);
            auto* deadline = new QTimer(s);
            deadline->setObjectName("linkDeadline");
            deadline->setSingleShot(true);
            connect(deadline, &QTimer::timeout, s, &QSslSocket::abort);
            // A large response on slow Wi-Fi can take longer than the idle
            // timeout. Keep the deadline tied to progress on the socket.
            connect(s, &QSslSocket::bytesWritten, deadline, [deadline](qint64 n) {
                if (n > 0) deadline->start(idleTimeoutMs);
            });
            deadline->start(idleTimeoutMs);
            s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            s->setReadBufferSize(requestLimit);
            connect(s,&QSslSocket::readyRead,s,[this,s] { read(s); });
            if (s->bytesAvailable()) read(s);
        }
    });
    m_broadcast = broadcast;
    if (!broadcast.isNull()) m_announcements.start(1400);
    emit changed();
    return true;
}
void PhoneLinkServer::stop()
{
    m_announcements.stop();
    delete m_server.data();
    m_fingerprint.clear();
    revoke();
}
void PhoneLinkServer::revoke()
{
    m_expiry.stop();
    m_receive = false;
    m_incoming.clear();
    m_receipts.clear();
    m_token.clear(); m_pending.clear(); m_code.clear(); m_peer.clear();
    if (m_chat) {
        auto* session = m_chat.data();
        m_chat.clear();
        if (auto* chat = qobject_cast<IHostAssistantChat*>(session)) chat->cancelReply();
        session->deleteLater();
    }
    emit changed();
}
bool PhoneLinkServer::assistantAvailable() const
{
    return qobject_cast<IHostAssistantSessions*>(m_assistant.data()) != nullptr;
}
void PhoneLinkServer::approve(bool allowAssistant, bool allowReceive)
{
    if (m_pending.isEmpty() || !m_expiry.isActive()) return;
    m_expiry.stop();
    m_receive = allowReceive && inboxAvailable();
    m_token = m_pending; m_pending.clear(); m_code.clear();
    auto* factory = qobject_cast<IHostAssistantSessions*>(m_assistant.data());
    if (allowAssistant && factory) m_chat = factory->createPrivateChat();
    emit changed();
}
QJsonObject PhoneLinkServer::assistantRequest(const QJsonObject& request)
{
    auto* factory = qobject_cast<IHostAssistantSessions*>(m_assistant.data());
    auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data());
    if (!factory) return {{"reason",tr("电脑端暂未提供小汐助手。请更新电脑端。")}};
    if (!chat) return {{"reason",tr("本次配对未授权助手。请重新连接，在电脑上勾选允许小汐控制。")}};

    const auto op = request.value("op").toString();
    const auto lastId = [](const QJsonArray& turns) {
        return turns.isEmpty() ? QStringLiteral("") : turns.last().toObject().value("id").toString();
    };
    QString notice;
    bool accepted = false;
    if (op == "assistant.ask" || op == "assistant.cancel") {
        // Compare with the caller's last displayed turn. A delayed packet must
        // neither repeat a completed action nor cancel somebody's next turn.
        const auto previous = request.value("previous");
        if (!previous.isString() || previous.toString() != lastId(chat->history())) {
            notice = tr("对话已更新，请核对最新回复。");
        } else if (op == "assistant.cancel") {
            chat->cancelReply();
        } else {
            const auto text = request.value("text").toString().trimmed();
            if (text.isEmpty() || text.size() > 1000) notice = tr("请输入 1 到 1000 个字符。");
            else accepted = chat->sendMessage(text, &notice);
        }
    }
    const auto state = chat->chatState();
    const auto tools = factory->availableTools();
    const auto prompts = state.value("prompts").toArray();
    const auto history = chat->history();
    const auto last = lastId(history);
    const auto cursor = last + (state.value("busy").toBool() ? "/pending" : "/done");
    QJsonObject result{{"busy",state.value("busy")},{"status",state.value("status")},
        {"accepted",accepted},{"notice",notice},{"latest",last},{"cursor",cursor},
        {"prompts",prompts},{"toolCount",tools.size()}};
    if (!state.value("configured").toBool() && !state.value("localTools").toBool())
        result.insert("reason",tr("请在电脑上配置小汐的模型密钥，再回来发送。手机无需填写密钥。"));
    else if (!state.value("writable").toBool())
        result.insert("reason",tr("电脑无法创建临时会话，请检查 SQLite 组件。"));
    else if (!state.value("error").toString().isEmpty())
        result.insert("notice",state.value("error"));
    if (request.value("cursor") != cursor) {
        QJsonArray turns;
        for (qsizetype i = qMax<qsizetype>(0,history.size()-12); i < history.size(); ++i) {
            const auto row = history.at(i).toObject();
            turns.append(QJsonObject{{"user",row.value("user")},{"state",row.value("state")},
                                     {"reply",row.value("reply").toString().left(3000)}});
        }
        result.insert("turns",turns);
    }
    return result;
}

bool PhoneLinkServer::inboxAvailable() const
{
    const auto inbox = dynamic_cast<IPhoneInbox*>(m_host);
    return inbox && !inbox->inboxDirectory().isEmpty();
}

void PhoneLinkServer::receivePart(QSslSocket* s, const QJsonObject& req)
{
    const auto fail = [s](const QString& reason) { respond(s,{{"error",reason}}); };
    if (!m_receive || !inboxAvailable()) return fail("receive_disabled");
    const QString id = req.value("transfer").toString();
    static const QRegularExpression key("^[a-zA-Z0-9-]{16,64}$");
    if (!key.match(id).hasMatch()) return fail("invalid");
    if (req.value("op") == "discard") {
        m_incoming.remove(id);
        return respond(s,{{"ok",true}});
    }
    const QString name = req.value("name").toString();
    static const QRegularExpression audio(
        QStringLiteral(R"(^[^\\/:*?"<>|\x00-\x1f]{1,150}\.(%1)$)").arg(AudioFormats::extensions().join('|')),
        QRegularExpression::CaseInsensitiveOption);
    const qint64 total = req.value("total").toInteger(-1);
    const qint64 pos = req.value("offset").toInteger(-1);
    const int length = req.value("length").toInt();
    const int limit = s->property("continuous").toBool() ? transferBlock : legacyBlock;
    if (!audio.match(name).hasMatch() || name.startsWith('.') || name != name.trimmed() ||
        total < 1 || total > 200LL*1024*1024 || pos < 0 || pos >= total ||
        length < 1 || length > limit || length > total-pos) return fail("invalid");
    if (s->bytesAvailable() < length) {
        if (auto* deadline = s->findChild<QTimer*>("linkDeadline", Qt::FindDirectChildrenOnly))
            deadline->start(idleTimeoutMs);
        s->setProperty("pendingPart",req);
        s->setReadBufferSize(length);
        return;
    }
    s->setProperty("pendingPart",QVariant());
    const auto bytes = s->read(length);
    if (bytes.size()!=length) return fail("invalid");
    if (m_receipts.contains(id)) return respond(s,m_receipts.value(id));
    auto* inbox = dynamic_cast<IPhoneInbox*>(m_host);
    if (!m_incoming.contains(id)) {
        if (pos) return respond(s,{{"offset",0}});
        if (m_incoming.size() >= 16) return fail("too_many");
        QDir dir(inbox->inboxDirectory());
        if (!dir.mkpath(".")) return fail("storage");
        auto file = std::make_shared<QTemporaryFile>(dir.filePath(".phone-XXXXXX.part"));
        if (!file->open()) return fail("storage");
        m_incoming.insert(id,{name,total,file});
    }
    const auto item = m_incoming.value(id);
    auto file = item.file;
    if (item.name != name || item.total != total) return fail("changed");
    if (file->size() != pos) return respond(s,{{"offset",file->size()}});
    if (file->write(bytes)!=length || !file->flush()) {
        m_incoming.remove(id);
        return fail("storage");
    }
    if (file->size() < total) return respond(s,{{"offset",file->size()}});
    m_incoming.remove(id);
    if (!file->seek(0)) return fail("storage");
    const auto head = file->read(12);
    if (!(head.startsWith("ID3") || head.startsWith("fLaC") || head.startsWith("OggS") ||
          (head.startsWith("RIFF") && head.mid(8)=="WAVE") || head.mid(4,4)=="ftyp" ||
          head.startsWith(QByteArray::fromHex("3026b275")) ||
          (head.size()>=2 && uchar(head[0])==255 && (uchar(head[1])&224)==224)))
        return fail("format");
    const QDir dir(QFileInfo(file->fileName()).absolutePath());
    const QFileInfo info(name);
    QString dest = dir.filePath(name);
    for (int i=1; QFileInfo::exists(dest); ++i) {
        if (i>9999) return fail("storage");
        dest = dir.filePath(info.completeBaseName()+QString(" (%1).").arg(i)+info.suffix());
    }
    if (!file->rename(dest)) return fail("storage");
    file->setAutoRemove(false);
    file->close();
    const QJsonObject ack{{"offset",total},{"saved",QFileInfo(dest).fileName()}};
    m_receipts.insert(id,ack);
    inbox->receivedAudio(dest);
    respond(s,ack);
}

void PhoneLinkServer::read(QSslSocket* s)
{
    const auto pending = s->property("pendingPart").toJsonObject();
    if (!pending.isEmpty()) {
        if (!paired() || pending.value("token").toString() != m_token || m_peer != s->peerAddress())
            return s->abort();
        return receivePart(s,pending);
    }
    if (s->property("answered").toBool()) return;
    // TLS can still have control records queued when application data
    // arrives. Bound the backlog without rejecting the first request.
    if (s->bytesToWrite() + s->encryptedBytesToWrite() > transferBlock) return s->abort();
    if (!s->canReadLine()) { if (s->bytesAvailable() >= requestLimit) s->abort(); return; }
    s->setProperty("answered",true);
    const auto req = QJsonDocument::fromJson(s->readLine(requestLimit)).object();
    const QString op = req.value("op").toString();
    const QString token = req.value("token").toString();
    if (op == "pair") {
        if (!m_pending.isEmpty() || paired()) return respond(s,{{"error","busy"}});
        QByteArray random(32,Qt::Uninitialized);
        for (char& c : random) c = char(QRandomGenerator::system()->generate());
        m_pending = QString::fromLatin1(random.toHex());
        m_peer = s->peerAddress();
        const auto digest = QCryptographicHash::hash(m_fingerprint + random.toHex(),QCryptographicHash::Sha256);
        m_code = QString("%1").arg(qFromBigEndian<quint32>(digest.constData()) % 1000000,6,10,QLatin1Char('0'));
        m_expiry.start(75000);
        emit changed();
        return respond(s,{{"pending",m_pending}});
    }
    if (!token.isEmpty() && m_peer == s->peerAddress() && token == m_pending) {
        if (op == "disconnect") { revoke(); return respond(s,{{"ok",true}}); }
        return respond(s,{{"error","waiting"}});
    }
    if (m_token.isEmpty() || token != m_token || m_peer != s->peerAddress())
        return respond(s,{{"error","denied"}});
    if (op == "disconnect") { revoke(); return respond(s,{{"ok",true}}); }
    if (req.value("keepAlive").toBool() &&
        (op == "audio" || op == "stat" || op == "put" || op == "list" || op == "state"))
        s->setProperty("continuous", true);
    if (op == "put" || op == "discard") return receivePart(s,req);
    if (op == "audio" || op == "stat") {
        const qint64 offset = req.value("offset").toInteger(-1);
        const QString path = m_host->localAudioPath(req.value("id").toString());
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || offset < 0 || offset >= file.size() || !file.seek(offset))
            return respond(s,{{"error","missing"}});
        const QFileInfo info(file);
        const QString version = QString::number(info.size())+"-"+QString::number(info.lastModified().toMSecsSinceEpoch());
        if (op == "stat") return respond(s,{{"size",file.size()},{"name",info.fileName()},{"version",version}});
        if (req.contains("version") && req.value("version") != version) return respond(s,{{"error","changed"}});
        const int length = s->property("continuous").toBool()
            ? req.value("length").toInt(legacyBlock) : legacyBlock;
        if (length < 1 || length > transferBlock) return respond(s,{{"error","invalid"}});
        const QByteArray chunk = file.read(length);
        if (chunk.size() != qMin<qint64>(length, info.size() - offset))
            return respond(s,{{"error","changed"}});
        return respond(s,{{"size",file.size()},{"length",chunk.size()},{"version",version}},chunk);
    }
    if (op == "assistant.ask" || op == "assistant.cancel")
        return respond(s,{{"assistant",assistantRequest(req)}});
    auto* speed = qobject_cast<IPlaybackRate*>(m_rate.data());
    if (op == "rate") {
        const int n = req.value("value").toInt();
        if (!speed || n<50 || n>200 || n%25 || !speed->setPlaybackRate(n/100.0))
            return respond(s,{{"error","invalid"}});
    }
    auto result = m_host->dispatch(op=="rate" ? QJsonObject{{"op","state"}} : req);
    result.insert("libraryId",m_libraryId);
    result.insert("receive",m_receive);
    if (speed) result.insert("rate",qRound(speed->playbackRate()*100));
    if (op == "state" && req.value("chat").toBool())
        result.insert("assistant",assistantRequest(req));
    respond(s,result);
}
