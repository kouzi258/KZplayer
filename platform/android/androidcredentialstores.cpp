#include "androidcredentialstores.h"
#include "androidcredentialcipher.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <utility>

namespace {
QString recordId(const QString& serverId)
{
    return QString::fromLatin1(QCryptographicHash::hash(serverId.toUtf8(), QCryptographicHash::Sha256).toHex());
}
QString recordPath(const QString& directory, const QString& id)
{
    return QDir(directory).filePath(id + QStringLiteral(".secure"));
}
void fail(QString* error, const QString& message)
{
    if (error) *error = message;
}
QString context(const QString& kind, const QString& id)
{
    return QStringLiteral("qtmusic/%1/v1/%2").arg(kind, id);
}
bool writeRecord(const QString& directory, const QString& kind, const QString& serverId,
                 const QJsonObject& object, QString* error)
{
    QByteArray plain = QJsonDocument(object).toJson(QJsonDocument::Compact);
    const QString id = recordId(serverId);
    const QByteArray sealed = AndroidCredentialCipher::seal(plain, context(kind, id), error);
    plain.fill('\0');
    if (sealed.isEmpty()) return false;
    if (!QDir().mkpath(directory)) {
        fail(error, QStringLiteral("无法创建安全凭据目录"));
        return false;
    }
    QSaveFile file(recordPath(directory, id));
    if (!file.open(QIODevice::WriteOnly) || file.write(sealed) != sealed.size() || !file.commit()) {
        fail(error, QStringLiteral("无法保存安全凭据"));
        return false;
    }
    return true;
}
std::optional<QJsonObject> readRecord(const QString& directory, const QString& kind,
                                    const QString& id, QString* error)
{
    QFile file(recordPath(directory, id));
    if (!file.exists()) return std::nullopt;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024 + 64) {
        fail(error, QStringLiteral("无法读取安全凭据文件"));
        return std::nullopt;
    }
    QByteArray plain = AndroidCredentialCipher::open(file.readAll(), context(kind, id), error);
    if (plain.isEmpty()) return std::nullopt;
    QJsonParseError parse;
    const QJsonDocument document = QJsonDocument::fromJson(plain, &parse);
    plain.fill('\0');
    const QJsonObject object = document.object();
    if (parse.error != QJsonParseError::NoError || !document.isObject()
        || object.value("version").toInt() != 1
        || recordId(object.value("serverId").toString()) != id) {
        fail(error, QStringLiteral("安全凭据内容无效，请重新绑定或登录"));
        return std::nullopt;
    }
    return object;
}
bool removeRecord(const QString& directory, const QString& serverId, QString* error)
{
    const QString path = recordPath(directory, recordId(serverId));
    if (!QFile::exists(path) || QFile::remove(path)) return true;
    fail(error, QStringLiteral("无法删除安全凭据"));
    return false;
}
}

AndroidAccountCredentialStore::AndroidAccountCredentialStore(QString directory)
    : m_directory(std::move(directory)) {}
bool AndroidAccountCredentialStore::persistenceAvailable() const { return AndroidCredentialCipher::available(); }
bool AndroidAccountCredentialStore::save(const AccountCredential& value, QString* error)
{
    if (!value.hasRefreshCredential()) {
        fail(error, QStringLiteral("账户凭据无效或已过期"));
        return false;
    }
    return writeRecord(m_directory, QStringLiteral("account"), value.serverId,
        {{"version", 1}, {"serverId", value.serverId}, {"userId", value.userId},
         {"username", value.username}, {"displayName", value.displayName},
         {"roles", QJsonArray::fromStringList(value.roles)},
         {"refreshToken", QString::fromLatin1(value.refreshToken.toBase64())},
         {"refreshExpiresAtMs", QString::number(value.refreshExpiresAtMs)}}, error);
}
std::optional<AccountCredential> AndroidAccountCredentialStore::load(const QString& serverId, QString* error) const
{
    const auto object = readRecord(m_directory, QStringLiteral("account"), recordId(serverId), error);
    if (!object) return std::nullopt;
    AccountCredential result;
    result.serverId = object->value("serverId").toString();
    result.userId = object->value("userId").toString();
    result.username = object->value("username").toString();
    result.displayName = object->value("displayName").toString();
    for (const auto& role : object->value("roles").toArray()) result.roles.append(role.toString());
    result.refreshToken = QByteArray::fromBase64(object->value("refreshToken").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    result.refreshExpiresAtMs = object->value("refreshExpiresAtMs").toString().toLongLong();
    if (result.serverId != serverId || !result.hasRefreshCredential()) {
        fail(error, QStringLiteral("账户登录已过期，请重新登录"));
        return std::nullopt;
    }
    return result; // Access tokens are deliberately not persisted.
}
bool AndroidAccountCredentialStore::remove(const QString& serverId, QString* error)
{
    return removeRecord(m_directory, serverId, error);
}

AndroidLanCredentialStore::AndroidLanCredentialStore(QString directory)
    : m_directory(std::move(directory)) {}
bool AndroidLanCredentialStore::persistenceAvailable() const { return AndroidCredentialCipher::available(); }
bool AndroidLanCredentialStore::save(const LanServerCredential& value, QString* error)
{
    if (!value.isValid()) {
        fail(error, QStringLiteral("服务器凭据无效"));
        return false;
    }
    return writeRecord(m_directory, QStringLiteral("device"), value.serverId,
        {{"version", 1}, {"serverId", value.serverId}, {"baseUrl", value.baseUrl.toString(QUrl::FullyEncoded)},
         {"certificateSha256", QString::fromLatin1(value.certificateSha256.toHex())},
         {"deviceId", value.deviceId}, {"bearerToken", QString::fromLatin1(value.bearerToken.toBase64())}}, error);
}
std::optional<LanServerCredential> AndroidLanCredentialStore::loadRecord(const QString& id, QString* error) const
{
    const auto object = readRecord(m_directory, QStringLiteral("device"), id, error);
    if (!object) return std::nullopt;
    LanServerCredential result;
    result.serverId = object->value("serverId").toString();
    result.baseUrl = QUrl(object->value("baseUrl").toString());
    result.certificateSha256 = QByteArray::fromHex(object->value("certificateSha256").toString().toLatin1());
    result.deviceId = object->value("deviceId").toString();
    result.bearerToken = QByteArray::fromBase64(object->value("bearerToken").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!result.isValid() || !result.baseUrl.userInfo().isEmpty()) {
        fail(error, QStringLiteral("服务器凭据内容无效"));
        return std::nullopt;
    }
    return result;
}
std::optional<LanServerCredential> AndroidLanCredentialStore::load(const QString& serverId, QString* error) const
{
    auto result = loadRecord(recordId(serverId), error);
    if (result && result->serverId != serverId) return std::nullopt;
    return result;
}
QList<LanServerCredential> AndroidLanCredentialStore::loadAll(QString* error) const
{
    QList<LanServerCredential> result;
    for (const auto& file : QDir(m_directory).entryInfoList({QStringLiteral("*.secure")}, QDir::Files, QDir::Name)) {
        QString localError;
        const auto value = loadRecord(file.completeBaseName(), &localError);
        if (value) result.append(*value);
        else if (error && error->isEmpty()) *error = localError;
    }
    return result;
}
bool AndroidLanCredentialStore::remove(const QString& serverId, QString* error)
{
    return removeRecord(m_directory, serverId, error);
}
