#include "plugincapability.h"

#include <QRegularExpression>
#include <QStringList>

namespace
{
void setError(QString* errorString, const QString& error)
{
    if (errorString)
    {
        *errorString = error;
    }
}
}

bool parseStrictStableVersion(const QString& text,
                              QVersionNumber* version,
                              QString* errorString)
{
    if (!version)
    {
        setError(errorString, QStringLiteral("A version output is required"));
        return false;
    }
    if (text.contains(QLatin1Char('-')))
    {
        setError(errorString,
                 QStringLiteral("Prerelease versions are not supported: '%1'").arg(text));
        return false;
    }

    qsizetype suffixIndex = 0;
    const QVersionNumber parsed = QVersionNumber::fromString(text, &suffixIndex);
    if (parsed.isNull() || suffixIndex != text.size())
    {
        setError(errorString,
                 QStringLiteral("Expected a stable numeric version, got '%1'").arg(text));
        return false;
    }

    *version = parsed;
    if (errorString)
    {
        errorString->clear();
    }
    return true;
}

namespace
{
int compareVersions(const QVersionNumber& left, const QVersionNumber& right)
{
    return QVersionNumber::compare(left.normalized(), right.normalized());
}
}

bool PluginVersionRange::parse(const QString& expression,
                               PluginVersionRange* range,
                               QString* errorString)
{
    if (!range)
    {
        setError(errorString, QStringLiteral("A version range output is required"));
        return false;
    }

    const QString trimmed = expression.trimmed();
    if (trimmed.isEmpty())
    {
        setError(errorString, QStringLiteral("Version range expression is empty"));
        return false;
    }
    if (trimmed.contains(QStringLiteral("||")))
    {
        setError(errorString,
                 QStringLiteral("Version range disjunction '||' is not supported; use one exact or bounded range"));
        return false;
    }
    if (trimmed.contains(QLatin1Char('^')))
    {
        setError(errorString,
                 QStringLiteral("Caret version ranges are not supported; use an exact or bounded range"));
        return false;
    }
    if (trimmed.contains(QLatin1Char('~')))
    {
        setError(errorString,
                 QStringLiteral("Tilde version ranges are not supported; use an exact or bounded range"));
        return false;
    }

    PluginVersionRange parsedRange;
    if (trimmed == QStringLiteral("*"))
    {
        parsedRange.m_matchesAny = true;
        parsedRange.m_normalizedExpression = QStringLiteral("*");
        *range = parsedRange;
        if (errorString)
        {
            errorString->clear();
        }
        return true;
    }

    const QStringList tokens = trimmed.split(QRegularExpression(QStringLiteral("\\s+")),
                                             Qt::SkipEmptyParts);
    if (tokens.size() == 1 && !tokens.first().startsWith(QLatin1Char('<'))
        && !tokens.first().startsWith(QLatin1Char('>'))
        && !tokens.first().startsWith(QLatin1Char('=')))
    {
        if (!parseStrictStableVersion(tokens.first(),
                                      &parsedRange.m_exactVersion,
                                      errorString))
        {
            return false;
        }
        parsedRange.m_hasExactVersion = true;
        parsedRange.m_normalizedExpression = parsedRange.m_exactVersion.toString();
    }
    else if (tokens.size() == 1 && tokens.first().startsWith(QStringLiteral(">=")))
    {
        const QString versionText = tokens.first().mid(2);
        if (!parseStrictStableVersion(versionText,
                                      &parsedRange.m_minimumVersion,
                                      errorString))
        {
            return false;
        }
        parsedRange.m_hasMinimumVersion = true;
        parsedRange.m_normalizedExpression = QStringLiteral(">=%1")
                                                   .arg(parsedRange.m_minimumVersion.toString());
    }
    else if (tokens.size() == 2 && tokens.at(0).startsWith(QStringLiteral(">="))
             && tokens.at(1).startsWith(QLatin1Char('<'))
             && !tokens.at(1).startsWith(QStringLiteral("<=")))
    {
        if (!parseStrictStableVersion(tokens.at(0).mid(2),
                                      &parsedRange.m_minimumVersion,
                                      errorString)
            || !parseStrictStableVersion(tokens.at(1).mid(1),
                                         &parsedRange.m_maximumVersion,
                                         errorString))
        {
            return false;
        }
        if (compareVersions(parsedRange.m_minimumVersion,
                            parsedRange.m_maximumVersion) >= 0)
        {
            setError(errorString,
                     QStringLiteral("Bounded range minimum must be lower than its upper bound"));
            return false;
        }
        parsedRange.m_hasMinimumVersion = true;
        parsedRange.m_hasMaximumVersion = true;
        parsedRange.m_normalizedExpression = QStringLiteral(">=%1 <%2")
                                                   .arg(parsedRange.m_minimumVersion.toString(),
                                                        parsedRange.m_maximumVersion.toString());
    }
    else
    {
        setError(errorString,
                 QStringLiteral("Supported version ranges are exact versions, >=minimum, >=minimum <maximum, and *"));
        return false;
    }

    *range = parsedRange;
    if (errorString)
    {
        errorString->clear();
    }
    return true;
}

bool PluginVersionRange::contains(const QVersionNumber& version) const
{
    if (version.isNull())
    {
        return false;
    }
    if (m_matchesAny)
    {
        return true;
    }
    if (m_hasExactVersion)
    {
        return compareVersions(version, m_exactVersion) == 0;
    }
    if (m_hasMinimumVersion && compareVersions(version, m_minimumVersion) < 0)
    {
        return false;
    }
    if (m_hasMaximumVersion && compareVersions(version, m_maximumVersion) >= 0)
    {
        return false;
    }
    return m_hasMinimumVersion || m_hasMaximumVersion;
}

QString PluginVersionRange::normalizedExpression() const
{
    return m_normalizedExpression;
}
