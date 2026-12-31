#pragma once
#include "interface/IBaseEventBus.h"
#include "pluginvaluecopy.h"
#include <QPointer>
#include <QList>

class TestVoiceBus : public IBaseEventBus {
public:
    struct Event { QString type; QVariantMap payload; };
    struct Receiver { QString type; QPointer<QObject> object; QByteArray method; };
    QList<Event> events;
    QList<Receiver> receivers;
    bool publish(const QString& type, const QVariantMap& payload = {}) override { return publish(type, payload, PublishMode::Sync); }
    bool publish(const QString& type, const QVariantMap& payload, PublishMode) override {
        // Recorded event names are inspected even after the sender is unloaded.
        events.append({PluginValueCopy::string(type), PluginValueCopy::map(payload)});
        const auto snapshot = receivers;
        for (const auto& receiver : snapshot) if (receiver.type == type && receiver.object)
            QMetaObject::invokeMethod(receiver.object, receiver.method.constData(), Qt::DirectConnection,
                                      Q_ARG(QString, type), Q_ARG(QVariantMap, payload));
        return true;
    }
    void subscribe(const QString& type, const Subscription& value) override {
        QByteArray method(value.slot); if (method.startsWith('1') || method.startsWith('2')) method.remove(0, 1);
        method = method.left(method.indexOf('('));
        receivers.append({PluginValueCopy::string(type), value.receiver, method});
    }
    void unsubscribe(const QString& type, QObject* object) override {
        for (qsizetype i = receivers.size(); i > 0; --i)
            if (receivers[i - 1].type == type && receivers[i - 1].object == object) receivers.removeAt(i - 1);
    }
    void unsubscribe(const QString& type, const Subscription& value) override { unsubscribe(type, value.receiver); }
    void unsubscribeAll(QObject* object) override {
        for (qsizetype i = receivers.size(); i > 0; --i)
            if (receivers[i - 1].object == object) receivers.removeAt(i - 1);
    }
    int subscriberCount(const QString& type) const override {
        int result = 0; for (const auto& receiver : receivers) if (receiver.type == type && receiver.object) ++result;
        return result;
    }
};
