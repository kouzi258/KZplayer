#pragma once

#include <QPointer>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class MusicLineEdit;
class MusicCommandClient;
class QScrollArea;
class QPushButton;
class IHostAssistantChat;

class PetChatPopup final : public QWidget
{
    Q_OBJECT
public:
    explicit PetChatPopup(QWidget* parent = nullptr);
    ~PetChatPopup() override;
    void setCapabilityObject(QObject* capability);
    void setAssistantCapabilityObject(QObject* capability);
    void openNear(const QRect& anchor);
    void shutdown();
    bool requestIdleHeartbeat();
    void cancelIdleHeartbeat();
    bool replyBusy() const { return m_chatBusy; }

signals:
    void replyArrived(const QString& text, const QString& emotion, bool bubble);
    void actionRequested(const QString& action, bool heartbeat);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void ensureClient();
    void closeClient();
    void submit();
    void refreshChat();
    void showReplyToast(const QString& text, const QString& emotion);
    void showStartupGreeting();
    void shakeAttention(QWidget* target);
    IHostAssistantChat* assistant() const;
    QPointer<QObject> m_capability;
    QPointer<QObject> m_assistantCapability;
    QMetaObject::Connection m_chatObservation;
    QMetaObject::Connection m_assistantDestruction;
    QScrollArea* m_conversation = nullptr;
    QPushButton* m_cancel = nullptr;
    QString m_lastReplyId;
    QByteArray m_renderedHistory;
    bool m_initialRefresh = true;
    bool m_chatBusy = false;
    QPointer<QWidget> m_replyToast;
    MusicCommandClient* m_client = nullptr;
    MusicLineEdit* m_input = nullptr;
    QLabel* m_feedback = nullptr;
    QPlainTextEdit* m_details = nullptr;
};
