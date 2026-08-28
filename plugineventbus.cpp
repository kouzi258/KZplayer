#include "plugineventbus.h"

#include <QPointer>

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
    pruneDeadSubscribers(eventType);

    struct Delivery
    {
        QPointer<QObject> receiver;
        QByteArray slotName;
    };

    QList<Delivery> deliveries;
    const auto subscribers = m_subscriptions.value(eventType.trimmed());
    for (const Subscription& subscription : subscribers)
    {
        if (!subscription.receiver || !subscription.slot)
        {
            continue;
        }
        deliveries.append(Delivery{QPointer<QObject>(subscription.receiver), normalizedSlotName(subscription.slot)});
    }

    bool delivered = false;
    for (const Delivery& delivery : deliveries)
    {
        if (!delivery.receiver)
        {
            continue;
        }

        const Qt::ConnectionType connectionType = mode == PublishMode::Async
            ? Qt::QueuedConnection
            : Qt::DirectConnection;

        bool ok = QMetaObject::invokeMethod(delivery.receiver.data(),
                                            delivery.slotName.constData(),
                                            connectionType,
                                            Q_ARG(QString, eventType),
                                            Q_ARG(QVariantMap, data));
        if (!ok)
        {
            ok = QMetaObject::invokeMethod(delivery.receiver.data(),
                                           delivery.slotName.constData(),
                                           connectionType,
                                           Q_ARG(QVariantMap, data));
        }
        delivered = delivered || ok;
    }
    pruneDeadSubscribers(eventType);
    return delivered;
}

void BasicEventBus::subscribe(const QString& eventType, const Subscription& val)
{
    const QString normalizedEventType = eventType.trimmed();
    if (normalizedEventType.isEmpty() || !val.receiver || !val.slot)
    {
        return;
    }

    QList<Subscription>& subscribers = m_subscriptions[normalizedEventType];
    const auto duplicate = std::find_if(subscribers.cbegin(), subscribers.cend(), [&val](const Subscription& item) {
        return BasicEventBus::sameSubscription(item, val);
    });
    if (duplicate != subscribers.cend())
    {
        return;
    }

    subscribers.append(val);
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
    removeSubscriptionsIf(eventType, [receiver](const Subscription& item) {
        return item.receiver == receiver;
    });
}

void BasicEventBus::unsubscribe(const QString& eventType, const Subscription& val)
{
    removeSubscriptionsIf(eventType, [&val](const Subscription& item) {
        return BasicEventBus::sameSubscription(item, val);
    });
}

void BasicEventBus::unsubscribeAll(QObject* receiver)
{
    QStringList emptyEvents;
    for (auto it = m_subscriptions.begin(); it != m_subscriptions.end(); ++it)
    {
        auto& subscribers = it.value();
        subscribers.erase(std::remove_if(subscribers.begin(), subscribers.end(), [receiver](const Subscription& item) {
            return item.receiver == receiver;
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
    for (const Subscription& subscription : subscribers)
    {
        if (subscription.receiver && subscription.slot)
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

bool BasicEventBus::sameSubscription(const Subscription& left, const Subscription& right)
{
    return left.receiver == right.receiver
           && normalizedSlotName(left.slot) == normalizedSlotName(right.slot)
           && left.senderFilter == right.senderFilter
           && left.receiverId == right.receiverId;
}

void BasicEventBus::removeSubscriptionsIf(const QString& eventType,
                                          const std::function<bool(const Subscription&)>& matcher)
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

void BasicEventBus::pruneDeadSubscribers(const QString& eventType)
{
    removeSubscriptionsIf(eventType, [](const Subscription& item) {
        return !item.receiver || !item.slot;
    });
}
