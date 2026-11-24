#pragma once

#include <QLineEdit>

// Shared single-line input. Keep Qt's native selection, clipboard, accessibility
// and input-method handling; only presentation and deliberate submission differ.
class MusicLineEdit final : public QLineEdit
{
    Q_OBJECT
public:
    explicit MusicLineEdit(QWidget* parent = nullptr);

signals:
    void submissionRequested(const QString& text);
    void escapePressed();

protected:
    void inputMethodEvent(QInputMethodEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    bool m_composing = false;
    bool m_compositionKey = false;
};
