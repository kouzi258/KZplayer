#ifndef ACCOUNTCREDENTIALSTORE_H
#define ACCOUNTCREDENTIALSTORE_H

#include "interface/AccountSyncTypes.h"

#include <QHash>
#include <optional>

class IAccountCredentialStore
{
public:
    virtual ~IAccountCredentialStore() = default;
    virtual bool save(const AccountCredential& credential, QString* errorMessage = nullptr) = 0;
    virtual std::optional<AccountCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const = 0;
    virtual bool remove(const QString& serverId, QString* errorMessage = nullptr) = 0;
    virtual bool persistenceAvailable() const = 0;
};

class EphemeralAccountCredentialStore final : public IAccountCredentialStore
{
public:
    bool save(const AccountCredential& credential, QString* errorMessage = nullptr) override;
    std::optional<AccountCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const override;
    bool remove(const QString& serverId, QString* errorMessage = nullptr) override;
    bool persistenceAvailable() const override;

private:
    QHash<QString, AccountCredential> m_credentials;
};

class DpapiAccountCredentialStore final : public IAccountCredentialStore
{
public:
    explicit DpapiAccountCredentialStore(QString directory);
    bool save(const AccountCredential& credential, QString* errorMessage = nullptr) override;
    std::optional<AccountCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const override;
    bool remove(const QString& serverId, QString* errorMessage = nullptr) override;
    bool persistenceAvailable() const override;

private:
    QString filePath(const QString& serverId) const;
    QString m_directory;
};

#endif // ACCOUNTCREDENTIALSTORE_H
