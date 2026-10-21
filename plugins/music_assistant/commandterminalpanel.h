#pragma once

#include <QWidget>

class MusicLineEdit;
class QPlainTextEdit;
class QPushButton;

class CommandTerminalPanel final : public QWidget
{
    Q_OBJECT
public:
    explicit CommandTerminalPanel(QWidget* parent = nullptr);
    void setAcceptingInput(bool accepting);
    void appendMessage(const QString& message);
signals:
    void commandSubmitted(const QString& text);
    void cancellationRequested();
private:
    MusicLineEdit* m_input;
    QPlainTextEdit* m_history;
    QPushButton* m_send;
    QPushButton* m_cancel;
};
