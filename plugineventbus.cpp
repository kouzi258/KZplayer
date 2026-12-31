#include "plugineventbus.h"
#include "pluginvaluecopy.h"

#include <algorithm>

BasicEventBus::BasicEventBus(QObject* parent)
    : QObject(parent)
{
}

bool BasicEventBus::publish(const QString& eventType, const QVariantMap& data)
{
    return publish(eventType, data, PublishMode::Auto);
}

bool BasicEventBus::publish(const QString& eventType, const QVariantMap& data, PublishMode mode)
{
    // The list is implicitly shared. Callbacks may unsubscribe or destroy
    // another receiver while we deliver this snapshot.
    const auto deliveries = m_subscriptions.value(eventType.trimmed());
    if (deliveries.isEmpty()) return false;
    const bool queued = mode == PublishMode::Async;
    const auto deliveredType = queued ? PluginValueCopy::string(eventType) : eventType;
    const auto deliveredData = queued ? PluginValueCopy::map(data) : data;
    const auto connectionType = queued ? Qt::QueuedConnection : Qt::DirectConnection;
    bool delivered = false;
    for (const Subscriber& delivery : deliveries)
    {
        if (!delivery.receiver)
        {
            continue;
        }

        bool ok = QMetaObject::invokeMethod(delivery.receiver.data(),
                                            delivery.slotName.constData(),
                                            connectionType,
                                            Q_ARG(QString, deliveredType),
                                            Q_ARG(QVariantMap, deliveredData));
        if (!ok)
        {
            ok = QMetaObject::invokeMethod(delivery.receiver.data(),
                                           delivery.slotName.constData(),
                                           connectionType,
                                           Q_ARG(QVariantMap, deliveredData));
        }
        delivered = delivered || ok;
    }
    return delivered;
}

void BasicEventBus::subscribe(const QString& eventType, const Subscription& val)
{
    // A shared topic can outlive the first subscribing DLL. Never retain
    // pointers to its literal strings or SLOT() macro storage.
    const QString normalizedEventType = QStringView(eventType).trimmed().toString();
    if (normalizedEventType.isEmpty() || !val.receiver || !val.slot)
    {
        return;
    }

    const auto slotName = normalizedSlotName(val.slot);
    if (slotName.isEmpty()) return;
    auto& subscribers = m_subscriptions[normalizedEventType];
    const auto duplicate = std::find_if(subscribers.cbegin(), subscribers.cend(), [&val](const Subscriber& item) {
        return BasicEventBus::sameSubscription(item, val);
    });
    if (duplicate != subscribers.cend())
    {
        return;
    }

    subscribers.append(Subscriber{val.receiver, slotName,
                                 PluginValueCopy::string(val.senderFilter),
                                 PluginValueCopy::string(val.receiverId)});
    if (!m_trackedReceivers.contains(val.receiver))
    {
        m_trackedReceivers.insert(val.receiver);
        QObject::connect(val.receiver, &QObject::destroyed, this, [this, receiver = val.receiver](QObject*) {
            m_trackedReceivers.remove(receiver);
            unsubscribeAll(receiver);
        });
    }
}

void BasicEventBus::unsubscribe(const QString& eventType, QObject* receiver)
{
    removeSubscriptionsIf(eventType, [receiver](const Subscriber& item) {
        return item.receiver == receiver;
    });
}

void BasicEventBus::unsubscribe(const QString& eventType, const Subscription& val)
{
    removeSubscriptionsIf(eventType, [&val](const Subscriber& item) {
        return BasicEventBus::sameSubscription(item, val);
    });
}

void BasicEventBus::unsubscribeAll(QObject* receiver)
{
    QStringList emptyEvents;
    for (auto it = m_subscriptions.begin(); it != m_subscriptions.end(); ++it)
    {
        auto& subscribers = it.value();
        subscribers.erase(std::remove_if(subscribers.begin(), subscribers.end(), [receiver](const Subscriber& item) {
            return !item.receiver || item.receiver == receiver;
        }), subscribers.end());
        if (subscribers.isEmpty())
        {
            emptyEvents.append(it.key());
        }
    }
    for (const QString& eventType : emptyEvents)
    {
        m_subscriptions.remove(eventType);
    }
}

int BasicEventBus::subscriberCount(const QString& eventType) const
{
    int count = 0;
    const auto subscribers = m_subscriptions.value(eventType.trimmed());
    for (const Subscriber& subscription : subscribers)
    {
        if (subscription.receiver)
        {
            ++count;
        }
    }
    return count;
}

QByteArray BasicEventBus::normalizedSlotName(const char* slot)
{
    QByteArray name(slot ? slot : "");
    if (!name.isEmpty() && (name.at(0) == '0' || name.at(0) == '1' || name.at(0) == '2'))
    {
        name.remove(0, 1);
    }
    const int parenIndex = name.indexOf('(');
    if (parenIndex >= 0)
    {
        name.truncate(parenIndex);
    }
    return name;
}

bool BasicEventBus::sameSubscription(const Subscriber& left, const Subscription& right)
{
    return left.receiver == right.receiver
           && left.slotName == normalizedSlotName(right.slot)
           && left.senderFilter == right.senderFilter
           && left.receiverId == right.receiverId;
}

void BasicEventBus::removeSubscriptionsIf(const QString& eventType,
                                          const std::function<bool(const Subscriber&)>& matcher)
{
    const QString normalizedEventType = eventType.trimmed();
    if (normalizedEventType.isEmpty() || !m_subscriptions.contains(normalizedEventType))
    {
        return;
    }

    auto& subscribers = m_subscriptions[normalizedEventType];
    subscribers.erase(std::remove_if(subscribers.begin(), subscribers.end(), matcher), subscribers.end());
    if (subscribers.isEmpty())
    {
        m_subscriptions.remove(normalizedEventType);
    }
}
