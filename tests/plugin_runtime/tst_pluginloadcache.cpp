#include "pluginloadcache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

namespace
{
bool writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

class PluginLoadCacheTest final : public QObject
{
    Q_OBJECT
private slots:
    void stagesIndependentImmutableGenerations();
    void sameIdentityReusesVerifiedArtifact();
    void identitiesAndDigestsHaveDistinctPaths();
    void corruptArtifactIsRejectedWithoutOverwrite();
    void invalidInputsLeaveNoArtifacts();
    void removalDoesNotTouchSourceOrOtherGenerations();
    void legacyCallsDoNotCollide();
};

void PluginLoadCacheTest::stagesIndependentImmutableGenerations()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "version-one"));
    QString error;
    const auto first = cache.stage(source, "test.plugin", 1, &error);
    QVERIFY2(!first.cachedPath.isEmpty(), qPrintable(error));
    QCOMPARE(first.sourcePath, source);
    QCOMPARE(first.generation, quint64(1));
    QCOMPARE(first.sourceDigest,
             QCryptographicHash::hash("version-one", QCryptographicHash::Sha256));

    QVERIFY(writeFile(source, "version-two"));
    const auto second = cache.stage(source, "test.plugin", 2, &error);
    QVERIFY2(!second.cachedPath.isEmpty(), qPrintable(error));
    QVERIFY(second.cachedPath != first.cachedPath);
    QCOMPARE(readFile(first.cachedPath), QByteArray("version-one"));
    QCOMPARE(readFile(second.cachedPath), QByteArray("version-two"));
    QCOMPARE(QDir(cache.cacheDirectory()).entryList(QDir::Files).size(), 2);
}

void PluginLoadCacheTest::sameIdentityReusesVerifiedArtifact()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "unchanged"));
    const auto first = cache.stage(source, "test.plugin", 3);
    QVERIFY(!first.cachedPath.isEmpty());
    const auto second = cache.stage(source, "test.plugin", 3);
    QCOMPARE(second.cachedPath, first.cachedPath);
    QCOMPARE(QDir(cache.cacheDirectory()).entryList(QDir::Files).size(), 1);
}

void PluginLoadCacheTest::identitiesAndDigestsHaveDistinctPaths()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "same-bytes"));
    const auto first = cache.stage(source, "one.plugin", 1);
    const auto differentId = cache.stage(source, "../../two.plugin", 1);
    const auto differentGeneration = cache.stage(source, "one.plugin", 2);
    QVERIFY(!first.cachedPath.isEmpty());
    QVERIFY(!differentId.cachedPath.isEmpty());
    QVERIFY(!differentGeneration.cachedPath.isEmpty());
    QVERIFY(first.cachedPath != differentId.cachedPath);
    QVERIFY(first.cachedPath != differentGeneration.cachedPath);
    QCOMPARE(QFileInfo(differentId.cachedPath).absolutePath(), cache.cacheDirectory());
    QVERIFY(writeFile(source, "changed-bytes"));
    const auto differentDigest = cache.stage(source, "one.plugin", 1);
    QVERIFY(!differentDigest.cachedPath.isEmpty());
    QVERIFY(first.cachedPath != differentDigest.cachedPath);
    QCOMPARE(readFile(first.cachedPath), QByteArray("same-bytes"));
}

void PluginLoadCacheTest::corruptArtifactIsRejectedWithoutOverwrite()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "original"));
    const auto first = cache.stage(source, "test.plugin", 1);
    QVERIFY(!first.cachedPath.isEmpty());
    QVERIFY(writeFile(first.cachedPath, "corrupt"));
    QString error;
    const auto retry = cache.stage(source, "test.plugin", 1, &error);
    QVERIFY(retry.cachedPath.isEmpty());
    QVERIFY(error.contains("integrity"));
    QCOMPARE(readFile(first.cachedPath), QByteArray("corrupt"));
    QCOMPARE(QDir(cache.cacheDirectory()).entryList(QDir::Files).size(), 1);
}

void PluginLoadCacheTest::invalidInputsLeaveNoArtifacts()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QString error;
    QVERIFY(cache.stage(source, "test.plugin", 1, &error).cachedPath.isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(writeFile(source, "bytes"));
    QVERIFY(cache.stage(source, "", 1).cachedPath.isEmpty());
    QVERIFY(cache.stage(source, "test.plugin", 0).cachedPath.isEmpty());
    QVERIFY(PluginLoadCache().stage(source, "test.plugin", 1).cachedPath.isEmpty());
    QVERIFY(writeFile(source, ""));
    QVERIFY(cache.stage(source, "test.plugin", 1).cachedPath.isEmpty());
    QVERIFY(QDir(cache.cacheDirectory()).entryList(QDir::Files).isEmpty());
}

void PluginLoadCacheTest::removalDoesNotTouchSourceOrOtherGenerations()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "bytes"));
    const auto first = cache.stage(source, "test.plugin", 1);
    const auto second = cache.stage(source, "test.plugin", 2);
    QVERIFY(!first.cachedPath.isEmpty());
    QVERIFY(!second.cachedPath.isEmpty());
    QVERIFY(!cache.removeIfCached(source));
    QVERIFY(!cache.removeIfCached(directory.filePath("cache/../plugin.dll")));
    QVERIFY(cache.removeIfCached(first.cachedPath));
    QCOMPARE(readFile(second.cachedPath), QByteArray("bytes"));
    QCOMPARE(readFile(source), QByteArray("bytes"));
}

void PluginLoadCacheTest::legacyCallsDoNotCollide()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    PluginLoadCache cache(directory.filePath("cache"));
    QVERIFY(writeFile(source, "bytes"));
    const QString first = cache.prepareForLoading(source);
    const QString second = cache.prepareForLoading(source);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());
    QVERIFY(first != second);
}

QTEST_GUILESS_MAIN(PluginLoadCacheTest)
#include "tst_pluginloadcache.moc"
