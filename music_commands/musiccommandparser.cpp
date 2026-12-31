#include "musiccommandparser.h"
#include "musiccommandcatalog.h"
#include <QJsonDocument>
#include <QRegularExpression>
bool parseCommandLine(const QString& text, MusicCommandRequest* request, QString* error, const QJsonArray& catalog)
{
    if (error) error->clear();
    if (request) *request = {};
    const auto fail = [error](const QString& code) {
        if (error) *error = musicCommandErrorText(code);
        return false;
    };
    if (!request) return fail(QStringLiteral("INVALID_REQUEST"));
    if (text.toUtf8().size() > 8192) return fail(QStringLiteral("INPUT_TOO_LARGE"));
    if (text.contains('\n') || text.contains('\r')) return fail(QStringLiteral("INVALID_SYNTAX"));
    static const QRegularExpression syntax(QStringLiteral("^/([a-z][a-z0-9.]*)(?:\\s+(.*))?$"));
    const auto match = syntax.match(text.trimmed());
    if (!match.hasMatch()) return fail(QStringLiteral("INVALID_SYNTAX"));
    QJsonObject arguments;
    if (!match.captured(2).isEmpty()) {
        const QJsonDocument document = QJsonDocument::fromJson(match.captured(2).toUtf8());
        if (!document.isObject()) return fail(QStringLiteral("INVALID_SYNTAX"));
        arguments = document.object();
    }
    const QString code = validateMusicCommand(match.captured(1), arguments, catalog);
    if (!code.isEmpty()) return fail(code);
    request->command = match.captured(1);
    request->arguments = arguments;
    return true;
}
