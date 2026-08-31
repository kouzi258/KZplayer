#include "plugincapability.h"
#include "pluginmetadatareader.h"

#include <QTest>

class PluginMetadataTest final : public QObject
{
    Q_OBJECT

private slots:
    void strictStableVersionParserAcceptsNumericVersion();
    void strictStableVersionParserRejectsNonStableInput_data();
    void strictStableVersionParserRejectsNonStableInput();
    void exactRangeMatchesOnlyExactVersion();
    void lowerBoundAcceptsNewerVersions();
    void boundedRangeRejectsUpperMajor();
    void wildcardAcceptsEveryStableVersion();
    void unsupportedRangesAreRejected_data();
    void unsupportedRangesAreRejected();
    void structuredMetadataAndLegacyFieldsAreParsed();
    void invalidRequiredRequirementInvalidatesMetadata();
    void invalidProvidedCapabilityInvalidatesMetadata();
    void duplicateRequiredRequirementInvalidatesMetadata();
    void duplicateOptionalRequirementWarnsAndIsSkipped();
    void duplicateProvidedCapabilityInvalidatesMetadata();
};

namespace
{
bool containsWarning(const QStringList& warnings, const QString& fragment)
{
    for (const QString& warning : warnings)
    {
        if (warning.contains(fragment, Qt::CaseInsensitive))
        {
            return true;
        }
    }
    return false;
}

PluginCapabilityProvision provisionById(
    const QList<PluginCapabilityProvision>& provisions,
    const QString& capabilityId)
{
    for (const PluginCapabilityProvision& provision : provisions)
    {
        if (provision.capabilityId == capabilityId)
        {
            return provision;
        }
    }
    return {};
}
}

void PluginMetadataTest::strictStableVersionParserAcceptsNumericVersion()
{
    QVersionNumber version;
    QString error;

    QVERIFY2(parseStrictStableVersion(QStringLiteral("1.2.0"), &version, &error),
             qPrintable(error));
    QCOMPARE(version, QVersionNumber(1, 2, 0));
    QVERIFY(error.isEmpty());
}

void PluginMetadataTest::strictStableVersionParserRejectsNonStableInput_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<QString>("errorFragment");

    QTest::newRow("prerelease")
        << QStringLiteral("1.2.0-beta.1") << QStringLiteral("prerelease");
    QTest::newRow("range")
        << QStringLiteral(">=1.2") << QStringLiteral("numeric");
    QTest::newRow("empty")
        << QString() << QStringLiteral("numeric");
}

void PluginMetadataTest::strictStableVersionParserRejectsNonStableInput()
{
    QFETCH(QString, expression);
    QFETCH(QString, errorFragment);

    QVersionNumber version;
    QString error;
    QVERIFY(!parseStrictStableVersion(expression, &version, &error));
    QVERIFY2(error.contains(errorFragment, Qt::CaseInsensitive), qPrintable(error));
}

void PluginMetadataTest::exactRangeMatchesOnlyExactVersion()
{
    PluginVersionRange range;
    QString error;

    QVERIFY2(PluginVersionRange::parse(QStringLiteral("1.2.0"), &range, &error),
             qPrintable(error));
    QCOMPARE(range.normalizedExpression(), QStringLiteral("1.2.0"));
    QVERIFY(range.contains(QVersionNumber(1, 2, 0)));
    QVERIFY(!range.contains(QVersionNumber(1, 2, 1)));
}

void PluginMetadataTest::lowerBoundAcceptsNewerVersions()
{
    PluginVersionRange range;
    QString error;

    QVERIFY2(PluginVersionRange::parse(QStringLiteral(">=1.2"), &range, &error),
             qPrintable(error));
    QCOMPARE(range.normalizedExpression(), QStringLiteral(">=1.2"));
    QVERIFY(!range.contains(QVersionNumber(1, 1, 9)));
    QVERIFY(range.contains(QVersionNumber(1, 2, 0)));
    QVERIFY(range.contains(QVersionNumber(3, 0, 0)));
}

void PluginMetadataTest::boundedRangeRejectsUpperMajor()
{
    PluginVersionRange range;
    QString error;

    QVERIFY2(PluginVersionRange::parse(QStringLiteral(">=1.2 <2.0"), &range, &error),
             qPrintable(error));
    QCOMPARE(range.normalizedExpression(), QStringLiteral(">=1.2 <2.0"));
    QVERIFY(range.contains(QVersionNumber(1, 9, 4)));
    QVERIFY(!range.contains(QVersionNumber(2, 0, 0)));
}

void PluginMetadataTest::wildcardAcceptsEveryStableVersion()
{
    PluginVersionRange range;
    QString error;

    QVERIFY2(PluginVersionRange::parse(QStringLiteral("*"), &range, &error),
             qPrintable(error));
    QCOMPARE(range.normalizedExpression(), QStringLiteral("*"));
    QVERIFY(range.contains(QVersionNumber(0, 0, 0)));
    QVERIFY(range.contains(QVersionNumber(42, 7, 3)));
}

void PluginMetadataTest::unsupportedRangesAreRejected_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<QString>("errorFragment");

    QTest::newRow("caret") << QStringLiteral("^1.2") << QStringLiteral("caret");
    QTest::newRow("tilde") << QStringLiteral("~1.2") << QStringLiteral("tilde");
    QTest::newRow("disjunction") << QStringLiteral(">=1 || <2") << QStringLiteral("disjunction");
    QTest::newRow("prerelease") << QStringLiteral("1.2.0-beta.1") << QStringLiteral("prerelease");
    QTest::newRow("empty") << QString() << QStringLiteral("empty");
    QTest::newRow("missing-version") << QStringLiteral(">=") << QStringLiteral("version");
    QTest::newRow("unsupported-comparator") << QStringLiteral(">1.0") << QStringLiteral("supported");
}

void PluginMetadataTest::unsupportedRangesAreRejected()
{
    QFETCH(QString, expression);
    QFETCH(QString, errorFragment);

    PluginVersionRange range;
    QString error;
    QVERIFY(!PluginVersionRange::parse(expression, &range, &error));
    QVERIFY2(error.contains(errorFragment, Qt::CaseInsensitive), qPrintable(error));
}

void PluginMetadataTest::structuredMetadataAndLegacyFieldsAreParsed()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_VALID_METADATA_PLUGIN));

    QVERIFY(metadata.valid);
    QCOMPARE(metadata.id, QStringLiteral("test.structured"));
    QCOMPARE(metadata.requirements.size(), 2);
    QCOMPARE(metadata.requirements.first().capabilityId,
             QStringLiteral("host.media-actions"));
    QCOMPARE(metadata.requirements.first().versionRange,
             QStringLiteral(">=1.0 <2.0"));
    QVERIFY(metadata.requirements.first().required);
    QCOMPARE(metadata.requirements.at(1).capabilityId,
             QStringLiteral("host.optional-preview"));
    QCOMPARE(metadata.requirements.at(1).versionRange, QStringLiteral("1.1"));
    QVERIFY(!metadata.requirements.at(1).required);

    QCOMPARE(metadata.providedCapabilities.size(), 2);
    QCOMPARE(provisionById(metadata.providedCapabilities,
                           QStringLiteral("music.lan-source")).version,
             QVersionNumber(1, 4, 2));
    QCOMPARE(provisionById(metadata.providedCapabilities,
                           QStringLiteral("legacy.feature")).version,
             QVersionNumber(0, 0, 0));

    QCOMPARE(metadata.dependencies, QStringList({QStringLiteral("legacy.plugin")}));
    QVERIFY(metadata.capabilities.contains(QStringLiteral("music.lan-source")));
    QVERIFY(metadata.capabilities.contains(QStringLiteral("legacy.feature")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("optional")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("caret")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("dependencies")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("capabilities")));
}

void PluginMetadataTest::invalidRequiredRequirementInvalidatesMetadata()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_INVALID_REQUIRED_METADATA_PLUGIN));

    QVERIFY(!metadata.valid);
    QVERIFY(metadata.requirements.isEmpty());
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("required")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("caret")));
}

void PluginMetadataTest::invalidProvidedCapabilityInvalidatesMetadata()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_INVALID_PROVIDE_METADATA_PLUGIN));

    QVERIFY(!metadata.valid);
    QVERIFY(metadata.providedCapabilities.isEmpty());
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("provide")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("prerelease")));
}

void PluginMetadataTest::duplicateRequiredRequirementInvalidatesMetadata()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_DUPLICATE_REQUIRED_METADATA_PLUGIN));

    QVERIFY(!metadata.valid);
    QCOMPARE(metadata.requirements.size(), 1);
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("duplicate")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("host.media-actions")));
}

void PluginMetadataTest::duplicateOptionalRequirementWarnsAndIsSkipped()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_DUPLICATE_OPTIONAL_METADATA_PLUGIN));

    QVERIFY(metadata.valid);
    QCOMPARE(metadata.requirements.size(), 1);
    QVERIFY(!metadata.requirements.first().required);
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("duplicate")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("optional")));
}

void PluginMetadataTest::duplicateProvidedCapabilityInvalidatesMetadata()
{
    const PluginMetadata metadata = PluginMetadataReader().read(
        QString::fromUtf8(QTMUSIC_DUPLICATE_PROVIDE_METADATA_PLUGIN));

    QVERIFY(!metadata.valid);
    QCOMPARE(metadata.providedCapabilities.size(), 1);
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("duplicate")));
    QVERIFY(containsWarning(metadata.warnings, QStringLiteral("music.lan-source")));
}

QTEST_MAIN(PluginMetadataTest)

#include "tst_pluginmetadata.moc"
