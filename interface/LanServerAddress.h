#pragma once

#include <QUrl>

// The host and the standalone LAN page must accept the same address syntax.
inline QUrl normalizedLanServerAddress(const QString& address)
{
    QString value = address.trimmed();
    if (!value.contains(QStringLiteral("://")))
    {
        value.prepend(QStringLiteral("https://"));
    }
    QUrl url(value, QUrl::StrictMode);
    if (!url.isValid()
        || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0
        || url.host().trimmed().isEmpty()
        || !url.userInfo().isEmpty()
        || url.hasQuery()
        || url.hasFragment()
        || url.port() == 0
        || (url.path() != QStringLiteral("/") && !url.path().isEmpty()))
    {
        return {};
    }
    url.setScheme(QStringLiteral("https"));
    if (url.port() < 0)
    {
        url.setPort(9001);
    }
    url.setPath(QStringLiteral("/"));
    return url;
}

inline bool matchesLanServerAddress(const QUrl& endpoint, const QUrl& normalized)
{
    // Older credentials may store the origin without a trailing slash.
    return (endpoint.path().isEmpty() || endpoint.path() == QStringLiteral("/"))
        && endpoint.matches(normalized, QUrl::RemovePath);
}
