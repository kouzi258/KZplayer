#pragma once
#include "music_commands/musiccommandcatalog.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

// A plugin may advertise exact, device-scoped commands in its existing tool
// catalog. Every clause has to match completely, with a unique, validated
// argument set. This never grants a general command or arbitrary serial access.
namespace DirectPluginPlan
{
inline int number(const QString& s)
{
    bool ok = false;
    auto n = s.toInt(&ok);
    if (ok)
        return n;
    QString text = s;
    text.replace(u'两', u'二');
    const QString digits = QStringLiteral("零一二三四五六七八九");
    if (text.size() == 1 && digits.contains(text.front()))
        return digits.indexOf(text.front());
    // 一百二 is ambiguous. Require 一百零二 or 一百二十. A leading zero
    // is allowed for the minutes in e.g. 八点零五分.
    int hundreds = 0;
    if (text.size() >= 2 && text.at(1) == u'百') {
        const int digit = digits.indexOf(text.front());
        if (digit < 1) return -1;
        hundreds = 100 * digit;
        text.remove(0, 2);
        if (text.isEmpty()) return hundreds;
    }
    if (text.size() == 2 && text.front() == u'零' && digits.contains(text.back()))
        return hundreds + digits.indexOf(text.back());
    static const QRegularExpression tens(QStringLiteral("^([一二三四五六七八九]?)十([一二三四五六七八九]?)$"));
    const auto match = tens.match(text);
    if (!match.hasMatch()) return -1;
    const int ten = match.captured(1).isEmpty() ? 1 : digits.indexOf(match.captured(1));
    const int unit = match.captured(2).isEmpty() ? 0 : digits.indexOf(match.captured(2));
    return hundreds + 10 * ten + unit;
}
inline bool available(const QJsonArray& catalog)
{
    for (const auto& v : catalog)
    {
        const auto tool = v.toObject();
        if (tool.contains("generation") && !tool.value("localTargets").toArray().isEmpty())
            return true;
    }
    return false;
}
inline QJsonArray match(QString text, const QJsonArray& catalog)
{
    if (text.size() > 220 || text.contains('@') || text.contains('\n') || !available(catalog))
        return {};
    text.remove(QRegularExpression("\\s+"));
    text.remove(QRegularExpression(QStringLiteral("^(?:你好[,，]?)?(?:小汐[,，]?)?(?:请(?:你)?|帮我)?")));
    text.remove(QRegularExpression(QStringLiteral("[。！!.]+$")));
    auto clauses =
        text.split(QRegularExpression(QStringLiteral("[,，。；;]|然后|接着再")), Qt::SkipEmptyParts);
    if (clauses.isEmpty() || clauses.size() > 6)
        return {};
    QString provider;
    QStringList aliases;
    for (const auto& v : catalog)
    {
        const auto t = v.toObject();
        const auto id = t.value("provider").toString();
        if (id.isEmpty() || !t.contains("generation"))
            continue;
        QStringList targets;
        for (auto key : t.value("localTargets").toArray())
        {
            const auto name = key.toString();
            if (name.size() >= 2 && name.size() <= 24)
                targets << name;
        }
        for (const auto& alias : targets)
            if (clauses.first().contains(alias))
            {
                if (!provider.isEmpty() && provider != id)
                    return {};
                provider = id;
                aliases = targets;
                break;
            }
    }
    if (provider.isEmpty())
        return {};
    std::sort(aliases.begin(), aliases.end(),
              [](const QString& a, const QString& b) { return a.size() > b.size(); });
    QJsonArray result;
    QSet<QString> seen;
    for (QString clause : clauses)
    {
        for (const auto& alias : aliases)
            clause.replace(alias, "@");
        if (clause.contains(
                QRegularExpression(QStringLiteral("不要|别|不用|不想|不要|不能|是否|假如|如果|能否"))))
            return {};
        QJsonObject selected;
        for (const auto& v : catalog)
        {
            const auto tool = v.toObject();
            if (tool.value("provider") != provider || !tool.contains("generation"))
                continue;
            const QString name = tool.value("name").toString();
            if (!name.startsWith("plugin."))
                continue;
            for (const auto& r : tool.value("direct").toArray())
            {
                auto rule = r.toObject();
                auto pattern = rule.value("match").toString();
                if (pattern.isEmpty() || pattern.size() > 480)
                    continue;
                QRegularExpression re(QRegularExpression::anchoredPattern(pattern),
                                      QRegularExpression::CaseInsensitiveOption);
                auto m = re.match(clause);
                if (!m.hasMatch())
                    continue;
                auto args = rule.value("arguments").toObject();
                const auto key = rule.value("integer").toString();
                if (!key.isEmpty())
                {
                    const int n = number(m.captured(1));
                    if (n < 0)
                        return {};
                    args.insert(key, n);
                }
                const auto label = rule.value("text").toString();
                if (!label.isEmpty())
                {
                    const auto title = m.captured(1).trimmed();
                    if (title.isEmpty())
                        return {};
                    args.insert(label, title);
                }
                if (!validateMusicCommand(name, args, {tool}).isEmpty())
                    return {};
                QJsonObject call{{"name", name}, {"args", args}, {"generation", tool.value("generation")}};
                if (!selected.isEmpty() && selected != call)
                    return {};
                selected = call;
            }
        }
        const auto name = selected.value("name").toString();
        if (name.isEmpty() || seen.contains(name))
            return {};
        result.append(selected);
        seen.insert(name);
    }
    return result;
}
} // namespace DirectPluginPlan
