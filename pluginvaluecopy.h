#pragma once

#include <QVariant>

// QStringLiteral, QByteArrayLiteral and fromRawData() can point into an
// unloadable plugin. Own the standard settings and event values we retain.
// Types with custom lifetimes still belong to their defining module.
namespace PluginValueCopy
{
inline QString string(const QString& value)
{
    return QStringView(value).toString();
}

inline QStringList strings(QStringList list)
{
    for (auto& item : list) item = string(item);
    return list;
}

inline QVariant variant(const QVariant& value);

template<class Map>
Map map(const Map& source)
{
    Map result;
    for (auto it = source.cbegin(); it != source.cend(); ++it)
        result.insert(string(it.key()), variant(it.value()));
    return result;
}

inline QVariant variant(const QVariant& value)
{
    switch (value.typeId())
    {
    case QMetaType::QString: return string(value.toString());
    case QMetaType::QByteArray: {
        auto bytes = value.toByteArray();
        if (!bytes.isNull()) bytes.detach();
        return bytes;
    }
    case QMetaType::QStringList: return strings(value.toStringList());
    case QMetaType::QVariantMap: return map(value.toMap());
    case QMetaType::QVariantHash: return map(value.toHash());
    case QMetaType::QVariantList: {
        auto list = value.toList();
        for (auto& item : list) item = variant(item);
        return list;
    }
    default: return value;
    }
}
}
