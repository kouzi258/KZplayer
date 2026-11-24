#include "androidcredentialcipher.h"
#include <QtGlobal>
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace {
constexpr auto Bridge = "com/qtmusic/mobile/CredentialCipher";
QByteArray invoke(const char* method, const QByteArray& input, const QString& context, QString* error)
{
#ifdef Q_OS_ANDROID
    const auto data = QJniObject::fromString(QString::fromLatin1(input.toBase64()));
    const auto purpose = QJniObject::fromString(context);
    const auto result = QJniObject::callStaticObjectMethod(
        Bridge, method, "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
        data.object<jstring>(), purpose.object<jstring>());
    QJniEnvironment env;
    const bool failed = env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent);
    if (!failed && result.isValid()) {
        const auto decoded = QByteArray::fromBase64Encoding(result.toString().toLatin1(),
                                                           QByteArray::AbortOnBase64DecodingErrors);
        if (decoded && !decoded.decoded.isEmpty()) return decoded.decoded;
    }
#else
    Q_UNUSED(method); Q_UNUSED(input); Q_UNUSED(context);
#endif
    if (error) *error = QStringLiteral("安全凭据不可用，请重新绑定服务器或登录账户");
    return {};
}
}

bool AndroidCredentialCipher::available()
{
#ifdef Q_OS_ANDROID
    const bool result = QJniObject::callStaticMethod<jboolean>(Bridge, "available", "()Z");
    QJniEnvironment env;
    const bool failed = env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent);
    return result && !failed;
#else
    return false;
#endif
}
QByteArray AndroidCredentialCipher::seal(const QByteArray& plain, const QString& context, QString* error)
{
    return invoke("seal", plain, context, error);
}
QByteArray AndroidCredentialCipher::open(const QByteArray& sealed, const QString& context, QString* error)
{
    return invoke("open", sealed, context, error);
}
