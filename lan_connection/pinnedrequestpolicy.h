#ifndef PINNEDREQUESTPOLICY_H
#define PINNEDREQUESTPOLICY_H

#include "lan_connection/lanconnectiontypes.h"

#include <functional>

class QObject;
class QNetworkReply;
class QNetworkRequest;

class PinnedRequestPolicy final
{
public:
    static void applyHeaders(
        QNetworkRequest& request,
        const LanRequestContext& context);
    static void attachTlsGuard(
        QNetworkReply* reply,
        const LanRequestContext& context,
        QObject* lifetime,
        std::function<void(QString)> reject);

private:
    static bool fingerprintsMatch(
        const QByteArray& expected,
        const QByteArray& observed);
};

#endif // PINNEDREQUESTPOLICY_H
