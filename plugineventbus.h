#ifndef PLUGINEVENTBUS_H
#define PLUGINEVENTBUS_H

#include "interface/IBaseEventBus.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <functional>

class BasicEventBus : public QObject, public IBaseEventBus
{
    Q_OBJECT

public:
    explicit BasicEventBus(QObject* parent = nullptr);

    bool publish(const QString& eventType, const QVariantMap& data = QVariantMap()) override;
    bool publish(const QString& eventType, const QVariantMap& data, PublishMode mode) override;
    void subscribe(const QString& eventType, const Subscription& val) override;
    void unsubscribe(const QString& eventType, QObject* receiver) override;
    void unsubscribe(const QString& eventType, const Subscription& val) override;
    void unsubscribeAll(QObject* receiver) override;
    int subscriberCount(const QString& eventType) const override;

private:
    static QByteArray normalizedSlotName(const char* slot);
    static bool sameSubscription(const Subscription& left, const Subscription& right);
    void removeSubscriptionsIf(const QString& eventType, const std::function<bool(const Subscription&)>& matcher);
    void pruneDeadSubscribers(const QString& eventType);

private:
    QHash<QString, QList<Subscription>> m_subscriptions;
    QSet<QObject*> m_trackedReceivers;
};

#endif // PLUGINEVENTBUS_H
