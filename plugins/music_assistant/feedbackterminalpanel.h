#pragma once

#include "interface/MusicCommandTypes.h"
#include <QWidget>

class MusicLineEdit;
class QComboBox;
class QPlainTextEdit;

class FeedbackTerminalPanel final : public QWidget
{
    Q_OBJECT
public:
    explicit FeedbackTerminalPanel(QWidget* parent = nullptr);
    void appendEvent(const MusicCommandEvent& event);
    void appendEvents(const QList<MusicCommandEvent>& events);
    void clearEvents();
private:
    void renderEvents();
    QList<MusicCommandEvent> m_events;
    MusicLineEdit* m_sequence;
    MusicLineEdit* m_request;
    QComboBox* m_phase;
    QComboBox* m_outcome;
    QPlainTextEdit* m_output;
};
