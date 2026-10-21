#include "accountcredentialstore.h"

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace
{
void setError(QString* errorMessage, const QString& message)
{
    if (errorMessage) *errorMessage = message;
}
}

bool EphemeralAccountCredentialStore::save(
    const AccountCredential& credential,
    QString* errorMessage)
{
    if (!credential.hasRefreshCredential())
    {
        setError(errorMessage, QStringLiteral("账户凭据无效"));
        return false;
    }
    m_credentials.insert(credential.serverId, credential);
    return true;
}

std::optional<AccountCredential> EphemeralAccountCredentialStore::load(
    const QString& serverId,
    QString*) const
{
    const auto found = m_credentials.constFind(serverId);
    return found == m_credentials.cend()
        ? std::nullopt
        : std::optional<AccountCredential>(*found);
}

bool EphemeralAccountCredentialStore::remove(const QString& serverId, QString*)
{
    AccountCredential credential = m_credentials.take(serverId);
    credential.accessToken.fill('\0');
    credential.refreshToken.fill('\0');
    return true;
}

bool EphemeralAccountCredentialStore::persistenceAvailable() const
{
    return false;
}

namespace
{
QByteArray protectBytes(const QByteArray& plain, QString* errorMessage)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{static_cast<DWORD>(plain.size()),
                    reinterpret_cast<BYTE*>(const_cast<char*>(plain.constData()))};
    const QByteArray entropyBytes = QByteArrayLiteral("QtMusic account credential v1");
    DATA_BLOB entropy{static_cast<DWORD>(entropyBytes.size()),
                      reinterpret_cast<BYTE*>(const_cast<char*>(entropyBytes.constData()))};
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"QtMusic account credential", &entropy,
                          nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
    {
        setError(errorMessage, QStringLiteral("DPAPI 加密失败：%1").arg(GetLastError()));
        return {};
    }
    const QByteArray result(reinterpret_cast<const char*>(output.pbData), output.cbData);
    LocalFree(output.pbData);
    return result;
#else
    Q_UNUSED(plain)
    setError(errorMessage, QStringLiteral("当前平台没有可用的受保护凭据存储"));
    return {};
#endif
}

QByteArray unprotectBytes(const QByteArray& encrypted, QString* errorMessage)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{static_cast<DWORD>(encrypted.size()),
                    reinterpret_cast<BYTE*>(const_cast<char*>(encrypted.constData()))};
    const QByteArray entropyBytes = QByteArrayLiteral("QtMusic account credential v1");
    DATA_BLOB entropy{static_cast<DWORD>(entropyBytes.size()),
                      reinterpret_cast<BYTE*>(const_cast<char*>(entropyBytes.constData()))};
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output))
    {
        setError(errorMessage, QStringLiteral("DPAPI 解密失败：%1").arg(GetLastError()));
        return {};
    }
    const QByteArray result(reinterpret_cast<const char*>(output.pbData), output.cbData);
    LocalFree(output.pbData);
    return result;
#else
    Q_UNUSED(encrypted)
    setError(errorMessage, QStringLiteral("当前平台没有可用的受保护凭据存储"));
    return {};
#endif
}

QByteArray secretPayload(const AccountCredential& credential)
{
    return QJsonDocument(QJsonObject{
        {QStringLiteral("refreshToken"), QString::fromLatin1(credential.refreshToken.toBase64())},
        {QStringLiteral("refreshExpiresAtMs"), credential.refreshExpiresAtMs}
    }).toJson(QJsonDocument::Compact);
}
}

DpapiAccountCredentialStore::DpapiAccountCredentialStore(QString directory)
    : m_directory(std::move(directory))
{
}

QString DpapiAccountCredentialStore::filePath(const QString& serverId) const
{
    const QByteArray digest = QCryptographicHash::hash(
        serverId.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(m_directory).filePath(QString::fromLatin1(digest) + QStringLiteral(".json"));
}

bool DpapiAccountCredentialStore::save(
    const AccountCredential& credential,
    QString* errorMessage)
{
    if (!persistenceAvailable() || !credential.hasRefreshCredential())
    {
        setError(errorMessage, QStringLiteral("账户凭据无效或平台不支持安全存储"));
        return false;
    }
    if (!QDir().mkpath(m_directory))
    {
        setError(errorMessage, QStringLiteral("无法创建账户凭据目录"));
        return false;
    }
    const QByteArray encrypted = protectBytes(secretPayload(credential), errorMessage);
    if (encrypted.isEmpty()) return false;
    QJsonArray roles;
    for (const QString& role : credential.roles) roles.append(role);
    const QJsonObject object{
        {QStringLiteral("serverId"), credential.serverId},
        {QStringLiteral("userId"), credential.userId},
        {QStringLiteral("username"), credential.username},
        {QStringLiteral("displayName"), credential.displayName},
        {QStringLiteral("roles"), roles},
        {QStringLiteral("protectedCredential"), QString::fromLatin1(encrypted.toBase64())}
    };
    QSaveFile file(filePath(credential.serverId));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) < 0
        || !file.commit())
    {
        setError(errorMessage, file.errorString());
        return false;
    }
    return true;
}

std::optional<AccountCredential> DpapiAccountCredentialStore::load(
    const QString& serverId,
    QString* errorMessage) const
{
    if (!persistenceAvailable()) return std::nullopt;
    QFile file(filePath(serverId));
    if (!file.exists()) return std::nullopt;
    if (!file.open(QIODevice::ReadOnly))
    {
        setError(errorMessage, file.errorString());
        return std::nullopt;
    }
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    const QByteArray encrypted = QByteArray::fromBase64(
        object.value(QStringLiteral("protectedCredential")).toString().toLatin1());
    const QJsonObject secret = QJsonDocument::fromJson(
        unprotectBytes(encrypted, errorMessage)).object();
    if (secret.isEmpty()) return std::nullopt;
    AccountCredential credential;
    credential.serverId = object.value(QStringLiteral("serverId")).toString();
    credential.userId = object.value(QStringLiteral("userId")).toString();
    credential.username = object.value(QStringLiteral("username")).toString();
    credential.displayName = object.value(QStringLiteral("displayName")).toString();
    for (const QJsonValue& role : object.value(QStringLiteral("roles")).toArray())
    {
        credential.roles.append(role.toString());
    }
    credential.refreshToken = QByteArray::fromBase64(
        secret.value(QStringLiteral("refreshToken")).toString().toLatin1());
    credential.refreshExpiresAtMs = static_cast<qint64>(
        secret.value(QStringLiteral("refreshExpiresAtMs")).toDouble());
    if (!credential.hasRefreshCredential())
    {
        setError(errorMessage, QStringLiteral("保存的账户凭据无效或已过期"));
        return std::nullopt;
    }
    return credential;
}

bool DpapiAccountCredentialStore::remove(const QString& serverId, QString* errorMessage)
{
    const QString path = filePath(serverId);
    if (!QFile::exists(path) || QFile::remove(path)) return true;
    setError(errorMessage, QStringLiteral("无法删除账户凭据"));
    return false;
}

bool DpapiAccountCredentialStore::persistenceAvailable() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}
