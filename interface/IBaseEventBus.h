
#ifndef IBASEEVENTBUS_H
#define IBASEEVENTBUS_H

#include <QObject>
#include <QString>
#include <QVariantMap>


class IBaseEventBus
{
public:

    enum class PublishMode {
        Auto,       
        Sync,       
        Async       
    };

    struct Subscription {
        QObject* receiver;      
        const char* slot;       
        QString senderFilter;   
        QString receiverId;     

        Subscription() : receiver(nullptr), slot(nullptr) {}
        Subscription(QObject* r, const char* s) : receiver(r), slot(s) {}
    };

    virtual ~IBaseEventBus() = default;

    virtual bool publish(const QString& eventType,
                        const QVariantMap& data = QVariantMap()) = 0;

    virtual bool publish(const QString& eventType,
                        const QVariantMap& data,
                        PublishMode mode) = 0;

    virtual void subscribe(const QString& eventType, 
                          const Subscription& val) = 0;

    virtual void unsubscribe(const QString& eventType, 
                            QObject* receiver) = 0;

    virtual void unsubscribe(const QString& eventType,
                            const Subscription& val) = 0;

    virtual void unsubscribeAll(QObject* receiver) = 0;

    virtual int subscriberCount(const QString& eventType) const = 0;
};

#endif // IBASEEVENTBUS_H
