#ifndef CACHEINDEX_H
#define CACHEINDEX_H

#include "media_cache/mediacachetypes.h"

#include <QString>
#include <QVector>
#include <QtGlobal>

class QSqlDatabase;
class QSqlQuery;
class QThread;

class CacheIndex
{
public:
    explicit CacheIndex(const QString& cacheRootPath);
    ~CacheIndex();

    CacheIndex(const CacheIndex&) = delete;
    CacheIndex& operator=(const CacheIndex&) = delete;

    bool open(QString* error = nullptr);
    bool close(QString* error = nullptr);
    bool isOpen() const;
    QString databasePath() const;

    bool upsert(const CacheEntrySummary& summary,
                QString* error = nullptr);
    bool find(const QString& cacheKey,
              CacheEntrySummary* summary,
              bool* found = nullptr,
              QString* error = nullptr);
    bool findLatestComplete(
        const QString& mediaId,
        const QString& qualityProfile,
        CacheEntrySummary* summary,
        bool* found = nullptr,
        QString* error = nullptr);

    bool totalStoredBytes(qint64* total,
                          QString* error = nullptr);
    bool entryCount(qint64* count,
                    QString* error = nullptr);
    QVector<CacheEntrySummary> evictionCandidates(
        qsizetype maximumCount,
        QString* error = nullptr);
    QVector<CacheEntrySummary> interruptedEvictions(
        QString* error = nullptr);

    bool markEvicting(const QString& cacheKey,
                      QString* error = nullptr);
    bool clearEvicting(const QString& cacheKey,
                       QString* error = nullptr);
    bool remove(const QString& cacheKey,
                QString* error = nullptr);
    bool rebuild(
        const QVector<CacheEntrySummary>& summaries,
        QString* error = nullptr);
    bool isolateAndRebuild(
        const QVector<CacheEntrySummary>& summaries,
        QString* error = nullptr);

private:
    bool ensureOwner(QString* error) const;
    bool createSchema(QSqlDatabase& database,
                      QString* error);
    bool validateSchema(QSqlDatabase& database,
                        QString* error);
    bool upsertInternal(
        QSqlDatabase& database,
        const CacheEntrySummary& summary,
        QString* error);
    bool validateSummary(
        const CacheEntrySummary& summary,
        QString* error) const;
    bool readSummary(QSqlQuery& query,
                     CacheEntrySummary* summary,
                     QString* error) const;
    QVector<CacheEntrySummary> querySummaries(
        const QString& statement,
        qsizetype maximumCount,
        QString* error);
    QSqlDatabase database(QString* error) const;

    QString m_cacheRootPath;
    QString m_databasePath;
    QString m_connectionName;
    QThread* m_ownerThread = nullptr;
};

#endif // CACHEINDEX_H
