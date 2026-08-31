#ifndef PLUGINCAPABILITY_H
#define PLUGINCAPABILITY_H

#include <QString>
#include <QVersionNumber>

struct PluginCapabilityRequirement
{
    QString capabilityId;
    QString versionRange;
    bool required = true;
};

struct PluginCapabilityProvision
{
    QString capabilityId;
    QVersionNumber version;
};

bool parseStrictStableVersion(const QString& text,
                              QVersionNumber* version,
                              QString* errorString = nullptr);

class PluginVersionRange
{
public:
    static bool parse(const QString& expression,
                      PluginVersionRange* range,
                      QString* errorString = nullptr);
    bool contains(const QVersionNumber& version) const;
    QString normalizedExpression() const;

private:
    bool m_matchesAny = false;
    bool m_hasExactVersion = false;
    bool m_hasMinimumVersion = false;
    bool m_hasMaximumVersion = false;
    QVersionNumber m_exactVersion;
    QVersionNumber m_minimumVersion;
    QVersionNumber m_maximumVersion;
    QString m_normalizedExpression;
};

#endif // PLUGINCAPABILITY_H
