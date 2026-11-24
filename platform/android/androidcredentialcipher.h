#pragma once

#include <QByteArray>
#include <QString>

// Data stays in the app's private directory; the wrapping key stays in Android Keystore.
// No plaintext fallback is permitted when JNI, the key, or authentication fails.
namespace AndroidCredentialCipher {
bool available();
QByteArray seal(const QByteArray& plain, const QString& context, QString* error);
QByteArray open(const QByteArray& sealed, const QString& context, QString* error);
}
