#ifndef RECBOX_H
#define RECBOX_H

#include <QJsonArray>
#include <QWidget>

class QHBoxLayout;
class QVBoxLayout;
class ThemedIconButton;

class RecBox : public QWidget
{
    Q_OBJECT

public:
    explicit RecBox(QWidget* parent = nullptr);
    ~RecBox() override;

    void initRecBoxUi(QJsonArray data, int rowCount);

signals:
    void keywordRequested(const QString& keyword);

private:
    void showNextPage();
    void showPreviousPage();
    void createRecBoxItems();
    void clearItems(QHBoxLayout* layout);

private:
    ThemedIconButton* m_previousButton;
    ThemedIconButton* m_nextButton;
    QWidget* m_secondRow;
    QHBoxLayout* m_firstRowLayout;
    QHBoxLayout* m_secondRowLayout;
    int m_rowCount = 1;
    int m_columnCapacity = 4;
    int m_currentPage = 0;
    int m_pageCount = 0;
    QJsonArray m_items;
};

#endif // RECBOX_H
