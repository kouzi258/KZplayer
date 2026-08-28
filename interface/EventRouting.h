#ifndef EVENTROUTING_H
#define EVENTROUTING_H

#include <QString>
#include <QVariantMap>
#include <QStringList>
#include <QUuid>

namespace EventRouting {

    const QString FIELD_RESULT_EVENT   = "_route.result";
    const QString FIELD_REQUEST_ID     = "_route.requestId";
    const QString FIELD_SENDER_ID      = "_route.senderId";
    const QString FIELD_TARGET_IDS     = "_route.targetIds";       // 结果事件用，总线据此过滤
    const QString FIELD_RESULT_TARGETS = "_route.resultTargetIds"; // 请求事件用，告诉 Handler 结果发给谁

    inline QString resolveResultEvent(const QVariantMap& requestData,
                                      const QString& defaultResultEvent)
    {
        return requestData.value(FIELD_RESULT_EVENT, defaultResultEvent).toString();
    }

    inline QString makeResultEvent(const QString& baseResultEvent)
    {
        return baseResultEvent + "." + QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    inline QVariantMap buildRoutedData(const QVariantMap& originalData,
                                       const QString& resultEvent)
    {
        QVariantMap data = originalData;
        data[FIELD_RESULT_EVENT] = resultEvent;
        data[FIELD_REQUEST_ID] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        return data;
    }

    inline QVariantMap buildRoutedData(const QVariantMap& originalData,
                                       const QString& resultEvent,
                                       const QString& senderId)
    {
        QVariantMap data = buildRoutedData(originalData, resultEvent);
        if (!senderId.isEmpty()) {
            data[FIELD_SENDER_ID] = senderId;
        }
        return data;
    }

    inline void injectSenderId(QVariantMap& data, const QString& senderId)
    {
        if (!senderId.isEmpty()) {
            data[FIELD_SENDER_ID] = senderId;
        }
    }

    inline void emitTo(QVariantMap& data, const QStringList& targetIds)
    {
        if (!targetIds.isEmpty()) {
            data[FIELD_TARGET_IDS] = targetIds;
        }
    }

    inline void propagateRouteFields(const QVariantMap& requestData,
                                     QVariantMap& resultData)
    {
        if (requestData.contains(FIELD_SENDER_ID)) {
            resultData[FIELD_SENDER_ID] = requestData[FIELD_SENDER_ID];
        }
        if (requestData.contains(FIELD_REQUEST_ID)) {
            resultData[FIELD_REQUEST_ID] = requestData[FIELD_REQUEST_ID];
        }
        // 将请求中的 resultTargetIds 转为结果中的 targetIds（方向切换）
        if (requestData.contains(FIELD_RESULT_TARGETS)) {
            resultData[FIELD_TARGET_IDS] = requestData[FIELD_RESULT_TARGETS];
        }
    }
}

#endif
