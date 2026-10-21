#pragma once
#include <QWidget>

// A theme-aware, plain-text message surface. No model HTML, URLs or style sheets.
class PetChatBubble final : public QWidget
{
  public:
    PetChatBubble(const QString &text, const QString &emotion, bool fromUser,
                  QWidget *parent = nullptr);

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    bool m_fromUser;
};
