#include "lancredentialstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace
{
void setError(QString* target, const QString& message)
{
    if (target)
    {
        *target = message;
    }
}

QByteArray protectToken(const QByteArray& token,
                        QString* errorMessage)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{
        static_cast<DWORD>(token.size()),
        reinterpret_cast<BYTE*>(const_cast<char*>(token.constData()))};
    DATA_BLOB output{};
    const QByteArray entropyValue("QtMusic-LAN-device-token-v1");
    DATA_BLOB entropy{
        static_cast<DWORD>(entropyValue.size()),
        reinterpret_cast<BYTE*>(const_cast<char*>(entropyValue.constData()))};
    if (!CryptProtectData(&input, L"QtMusic LAN credential", &entropy,
                          nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &output))
    {
        setError(errorMessage,
                 QStringLiteral("DPAPI 加密失败：%1").arg(GetLastError()));
        return {};
    }
    const QByteArray protectedBytes(
        reinterpret_cast<const char*>(output.pbData),
        static_cast<qsizetype>(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return protectedBytes;
#else
    Q_UNUSED(token)
    setError(errorMessage, QStringLiteral("当前平台不支持 DPAPI 持久凭据"));
    return {};
#endif
}

QByteArray unprotectToken(const QByteArray& protectedBytes,
                          QString* errorMessage)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{
        static_cast<DWORD>(protectedBytes.size()),
        reinterpret_cast<BYTE*>(const_cast<char*>(protectedBytes.constData()))};
    DATA_BLOB output{};
    const QByteArray entropyValue("QtMusic-LAN-device-token-v1");
    DATA_BLOB entropy{
        static_cast<DWORD>(entropyValue.size()),
        reinterpret_cast<BYTE*>(const_cast<char*>(entropyValue.constData()))};
    if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output))
    {
        setError(errorMessage,
                 QStringLiteral("DPAPI 解密失败：%1").arg(GetLastError()));
        return {};
    }
    QByteArray token(reinterpret_cast<const char*>(output.pbData),
                     static_cast<qsizetype>(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return token;
#else
    Q_UNUSED(protectedBytes)
    setError(errorMessage, QStringLiteral("当前平台不支持 DPAPI 持久凭据"));
    return {};
#endif
}
}

bool EphemeralLanCredentialStore::save(
    const LanServerCredential& credential,
    QString* errorMessage)
{
    if (!credential.isValid())
    {
        setError(errorMessage, QStringLiteral("局域网凭据无效"));
        return false;
    }
    m_credentials.insert(credential.serverId, credential);
    return true;
}

std::optional<LanServerCredential>
EphemeralLanCredentialStore::load(
    const QString& serverId,
    QString*) const
{
    const auto found = m_credentials.constFind(serverId);
    if (found == m_credentials.cend())
    {
        return std::nullopt;
    }
    return *found;
}

QList<LanServerCredential> EphemeralLanCredentialStore::loadAll(
    QString*) const
{
    return m_credentials.values();
}

bool EphemeralLanCredentialStore::remove(
    const QString& serverId,
    QString*)
{
    m_credentials.remove(serverId);
    return true;
}

bool EphemeralLanCredentialStore::persistenceAvailable() const
{
    return false;
}

DpapiLanCredentialStore::DpapiLanCredentialStore(
    const QString& directory)
    : m_directory(QDir::cleanPath(directory))
{
}

QString DpapiLanCredentialStore::filePath(
    const QString& serverId) const
{
    const QByteArray digest = QCryptographicHash::hash(
        serverId.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(m_directory).filePath(
        QString::fromLatin1(digest) + QStringLiteral(".json"));
}

bool DpapiLanCredentialStore::save(
    const LanServerCredential& credential,
    QString* errorMessage)
{
    if (!persistenceAvailable() || !credential.isValid())
    {
        setError(errorMessage, QStringLiteral("无法持久化无效的局域网凭据"));
        return false;
    }
    const QByteArray encrypted = protectToken(
        credential.bearerToken, errorMessage);
    if (encrypted.isEmpty())
    {
        return false;
    }
    if (!QDir().mkpath(m_directory))
    {
        setError(errorMessage, QStringLiteral("无法创建局域网凭据目录"));
        return false;
    }
    QJsonObject object{
        {QStringLiteral("version"), 1},
        {QStringLiteral("serverId"), credential.serverId},
        {QStringLiteral("baseUrl"),
         credential.baseUrl.toString(QUrl::FullyEncoded)},
        {QStringLiteral("certificateSha256"),
         QString::fromLatin1(credential.certificateSha256.toHex())},
        {QStringLiteral("deviceId"), credential.deviceId},
        {QStringLiteral("protectedToken"),
         QString::fromLatin1(encrypted.toBase64())}};
    QSaveFile file(filePath(credential.serverId));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) < 0
        || !file.commit())
    {
        setError(errorMessage, QStringLiteral("无法原子写入局域网凭据"));
        return false;
    }
    return true;
}

std::optional<LanServerCredential>
DpapiLanCredentialStore::loadFile(
    const QString& path,
    QString* errorMessage) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        setError(errorMessage, QStringLiteral("无法读取局域网凭据"));
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError
        || !document.isObject())
    {
        setError(errorMessage, QStringLiteral("局域网凭据文件已损坏"));
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    LanServerCredential credential;
    credential.serverId = object.value(QStringLiteral("serverId")).toString();
    credential.baseUrl = QUrl(object.value(QStringLiteral("baseUrl")).toString());
    credential.certificateSha256 = QByteArray::fromHex(
        object.value(QStringLiteral("certificateSha256")).toString().toLatin1());
    credential.deviceId = object.value(QStringLiteral("deviceId")).toString();
    credential.bearerToken = unprotectToken(
        QByteArray::fromBase64(
            object.value(QStringLiteral("protectedToken")).toString().toLatin1()),
        errorMessage);
    if (!credential.isValid())
    {
        credential.bearerToken.fill('\0');
        setError(errorMessage, QStringLiteral("局域网凭据字段无效"));
        return std::nullopt;
    }
    return credential;
}

std::optional<LanServerCredential> DpapiLanCredentialStore::load(
    const QString& serverId,
    QString* errorMessage) const
{
    const QString path = filePath(serverId);
    if (!QFile::exists(path))
    {
        return std::nullopt;
    }
    return loadFile(path, errorMessage);
}

QList<LanServerCredential> DpapiLanCredentialStore::loadAll(
    QString* errorMessage) const
{
    QList<LanServerCredential> credentials;
    const QFileInfoList files = QDir(m_directory).entryInfoList(
        {QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo& file : files)
    {
        QString localError;
        const auto credential = loadFile(file.absoluteFilePath(), &localError);
        if (credential)
        {
            credentials.append(*credential);
        }
        else if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = localError;
        }
    }
    return credentials;
}

bool DpapiLanCredentialStore::remove(
    const QString& serverId,
    QString* errorMessage)
{
    const QString path = filePath(serverId);
    if (!QFile::exists(path) || QFile::remove(path))
    {
        return true;
    }
    setError(errorMessage, QStringLiteral("无法删除局域网凭据"));
    return false;
}

bool DpapiLanCredentialStore::persistenceAvailable() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}
