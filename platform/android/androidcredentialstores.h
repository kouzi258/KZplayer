#pragma once

#include "account_sync/accountcredentialstore.h"
#include "lan_connection/lancredentialstore.h"

class AndroidAccountCredentialStore final : public IAccountCredentialStore
{
public:
    explicit AndroidAccountCredentialStore(QString directory);
    bool save(const AccountCredential&, QString* error = nullptr) override;
    std::optional<AccountCredential> load(const QString& serverId, QString* error = nullptr) const override;
    bool remove(const QString& serverId, QString* error = nullptr) override;
    bool persistenceAvailable() const override;
private:
    QString m_directory;
};

class AndroidLanCredentialStore final : public ILanCredentialStore
{
public:
    explicit AndroidLanCredentialStore(QString directory);
    bool save(const LanServerCredential&, QString* error = nullptr) override;
    std::optional<LanServerCredential> load(const QString& serverId, QString* error = nullptr) const override;
    QList<LanServerCredential> loadAll(QString* error = nullptr) const override;
    bool remove(const QString& serverId, QString* error = nullptr) override;
    bool persistenceAvailable() const override;
private:
    std::optional<LanServerCredential> loadRecord(const QString& id, QString* error) const;
    QString m_directory;
};
