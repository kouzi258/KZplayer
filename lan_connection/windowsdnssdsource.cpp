#include "windowsdnssdsource.h"

#ifdef Q_OS_WIN
#include <QHostAddress>
#include <QMetaObject>
#include <QPointer>
#include <QUrl>

#include <winsock2.h>
#include <windns.h>

#include <memory>

class WindowsDnsSdSource::Impl
{
public:
    struct ResolveContext
    {
        QPointer<WindowsDnsSdSource> owner;
        DNS_SERVICE_CANCEL cancel{};
    };

    explicit Impl(WindowsDnsSdSource* source)
        : owner(source)
    {
        browseContext.owner = source;
    }

    struct BrowseContext
    {
        QPointer<WindowsDnsSdSource> owner;
    } browseContext;

    static void WINAPI resolved(DWORD status,
                                PVOID context,
                                PDNS_SERVICE_INSTANCE instance)
    {
        std::unique_ptr<ResolveContext> holder(
            static_cast<ResolveContext*>(context));
        const QPointer<WindowsDnsSdSource> owner = holder->owner;
        if (!owner || status != ERROR_SUCCESS || !instance)
        {
            if (instance)
            {
                DnsServiceFreeInstance(instance);
            }
            return;
        }

        LanServerCandidate candidate;
        QHash<QString, QString> txt;
        for (DWORD index = 0; index < instance->dwPropertyCount; ++index)
        {
            txt.insert(QString::fromWCharArray(instance->keys[index]),
                       QString::fromWCharArray(instance->values[index]));
        }
        candidate.serverId = txt.value(QStringLiteral("serverId"));
        candidate.displayName = txt.value(
            QStringLiteral("name"),
            QString::fromWCharArray(instance->pszInstanceName));
        candidate.protocolVersion = txt.value(
            QStringLiteral("protocol")).toInt();
        candidate.tlsRequired =
            txt.value(QStringLiteral("tls")) == QStringLiteral("required");
        const quint16 port = ntohs(instance->wPort);
        const QString host = QString::fromWCharArray(instance->pszHostName);
        if (!host.isEmpty())
        {
            QUrl url;
            url.setScheme(QStringLiteral("https"));
            url.setHost(host.endsWith(QLatin1Char('.'))
                            ? host.chopped(1) : host);
            url.setPort(port);
            url.setPath(QStringLiteral("/"));
            candidate.addresses.append(url);
        }
        if (instance->ip4Address != nullptr)
        {
            QUrl url;
            url.setScheme(QStringLiteral("https"));
            url.setHost(
                QHostAddress(ntohl(*instance->ip4Address)).toString());
            url.setPort(port);
            url.setPath(QStringLiteral("/"));
            if (!candidate.addresses.contains(url))
            {
                candidate.addresses.append(url);
            }
        }
        candidate.expiresAtUtc = QDateTime::currentDateTimeUtc().addSecs(120);
        DnsServiceFreeInstance(instance);
        QMetaObject::invokeMethod(owner, [owner, candidate]() {
            if (owner && candidate.isValid())
            {
                emit owner->candidateUpserted(candidate);
            }
        }, Qt::QueuedConnection);
    }

    static void WINAPI browsed(DWORD status,
                               PVOID context,
                               PDNS_RECORD records)
    {
        auto* browse = static_cast<BrowseContext*>(context);
        const QPointer<WindowsDnsSdSource> owner = browse->owner;
        if (!owner || status != ERROR_SUCCESS)
        {
            if (records)
            {
                DnsRecordListFree(records, DnsFreeRecordList);
            }
            return;
        }
        for (PDNS_RECORD record = records; record; record = record->pNext)
        {
            if (record->wType != DNS_TYPE_PTR || !record->Data.PTR.pNameHost)
            {
                continue;
            }
            auto resolve = std::make_unique<ResolveContext>();
            resolve->owner = owner;
            DNS_SERVICE_RESOLVE_REQUEST request{};
            request.Version = DNS_QUERY_REQUEST_VERSION1;
            request.InterfaceIndex = 0;
            request.QueryName = record->Data.PTR.pNameHost;
            request.pResolveCompletionCallback = &Impl::resolved;
            request.pQueryContext = resolve.get();
            if (DnsServiceResolve(&request, &resolve->cancel) == ERROR_SUCCESS)
            {
                resolve.release();
            }
        }
        DnsRecordListFree(records, DnsFreeRecordList);
    }

    QPointer<WindowsDnsSdSource> owner;
    DNS_SERVICE_CANCEL browseCancel{};
    bool active = false;
};

#else
class WindowsDnsSdSource::Impl
{
public:
    explicit Impl(WindowsDnsSdSource*) {}
};
#endif

WindowsDnsSdSource::WindowsDnsSdSource(QObject* parent)
    : LanDiscoverySource(parent)
    , d(new Impl(this))
{
}

WindowsDnsSdSource::~WindowsDnsSdSource()
{
    stop();
    delete d;
}

void WindowsDnsSdSource::start()
{
#ifdef Q_OS_WIN
    if (d->active)
    {
        return;
    }
    DNS_SERVICE_BROWSE_REQUEST request{};
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.InterfaceIndex = 0;
    request.QueryName = const_cast<PWSTR>(L"_qtmusic._tcp.local");
    request.pBrowseCallback = &Impl::browsed;
    request.pQueryContext = &d->browseContext;
    const DNS_STATUS status = DnsServiceBrowse(&request, &d->browseCancel);
    if (status == ERROR_SUCCESS)
    {
        d->active = true;
    }
    else
    {
        emit discoveryWarning(
            tr("Windows DNS-SD 启动失败：%1").arg(status));
    }
#else
    emit discoveryWarning(tr("当前平台仅支持手动局域网地址"));
#endif
}

void WindowsDnsSdSource::stop()
{
#ifdef Q_OS_WIN
    if (d->active)
    {
        DnsServiceBrowseCancel(&d->browseCancel);
        d->active = false;
    }
#endif
}
