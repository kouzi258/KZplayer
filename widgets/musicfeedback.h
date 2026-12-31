#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <functional>

class QDialog;
class QLabel;
class QPushButton;
class QWidget;
class QTimer;
class MusicProgress;

namespace MusicFeedback {

enum class Tone { Success, Info, Warning, Error };

// Transient, non-modal feedback stays inside the host window.
void notify(QWidget* owner, const QString& title, const QString& detail = {},
            Tone tone = Tone::Success);

// Decisions and errors remain visible until the user responds.
void information(QWidget* owner, const QString& title, const QString& detail);
void warning(QWidget* owner, const QString& title, const QString& detail);
void critical(QWidget* owner, const QString& title, const QString& detail);
bool confirm(QWidget* owner, const QString& title, const QString& detail,
             const QString& action, bool destructive = false);
QString text(QWidget* owner, const QString& title, const QString& caption,
             const QString& initial = {}, bool* accepted = nullptr, bool multiline = false);
QString choose(QWidget* owner, const QString& title, const QString& caption,
               const QStringList& choices, bool* accepted);

// Lives for a single import. Small jobs finish before the delayed panel opens.
class ImportStatus final : public QObject
{
public:
    ImportStatus(QWidget* owner, std::function<bool()> requestCancel);
    ~ImportStatus() override;
    void updateProgress(int done, int total);
    void finish();

private:
    QPointer<QDialog> m_dialog;
    QTimer* m_delay;
    QLabel* m_status;
    MusicProgress* m_bar;
    QPushButton* m_cancel;
    bool m_cancelling = false;
    bool m_finished = false;
};
}
