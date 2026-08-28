#include "recbox.h"

#include "recboxitem.h"
#include "themediconbutton.h"

#include <QHBoxLayout>
#include <QJsonObject>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

RecBox::RecBox(QWidget* parent)
    : QWidget(parent)
    , m_previousButton(new ThemedIconButton(this))
    , m_nextButton(new ThemedIconButton(this))
    , m_secondRow(new QWidget(this))
    , m_firstRowLayout(new QHBoxLayout)
    , m_secondRowLayout(new QHBoxLayout(m_secondRow))
{
    m_previousButton->setIconStem(QStringLiteral("up_page"));
    m_previousButton->setToolTip(QStringLiteral("上一组"));
    m_previousButton->setFixedSize(34, 34);
    m_previousButton->setFlat(true);
    m_nextButton->setIconStem(QStringLiteral("down_page"));
    m_nextButton->setToolTip(QStringLiteral("下一组"));
    m_nextButton->setFixedSize(34, 34);
    m_nextButton->setFlat(true);

    m_firstRowLayout->setContentsMargins(0, 0, 0, 0);
    m_firstRowLayout->setSpacing(12);
    m_secondRowLayout->setContentsMargins(0, 0, 0, 0);
    m_secondRowLayout->setSpacing(12);

    auto* rows = new QVBoxLayout;
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(12);
    rows->addLayout(m_firstRowLayout);
    rows->addWidget(m_secondRow);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);
    root->addWidget(m_previousButton);
    root->addLayout(rows, 1);
    root->addWidget(m_nextButton);

    m_secondRow->hide();

    connect(m_previousButton,
            &QPushButton::clicked,
            this,
            &RecBox::showPreviousPage);
    connect(m_nextButton,
            &QPushButton::clicked,
            this,
            &RecBox::showNextPage);
}

RecBox::~RecBox() = default;

void RecBox::initRecBoxUi(QJsonArray data, int rowCount)
{
    m_rowCount = rowCount == 2 ? 2 : 1;
    m_columnCapacity = m_rowCount == 2 ? 8 : 4;
    m_items = std::move(data);
    m_currentPage = 0;
    m_pageCount = qMax(1, (m_items.size() + m_columnCapacity - 1) / m_columnCapacity);
    m_secondRow->setVisible(m_rowCount == 2);
    createRecBoxItems();
}

void RecBox::showNextPage()
{
    m_currentPage = (m_currentPage + 1) % m_pageCount;
    createRecBoxItems();
}

void RecBox::showPreviousPage()
{
    m_currentPage = (m_currentPage + m_pageCount - 1) % m_pageCount;
    createRecBoxItems();
}

void RecBox::createRecBoxItems()
{
    clearItems(m_firstRowLayout);
    clearItems(m_secondRowLayout);

    const int begin = m_currentPage * m_columnCapacity;
    const int end = qMin(begin + m_columnCapacity, m_items.size());
    const int firstRowCount = m_rowCount == 2 ? m_columnCapacity / 2 : m_columnCapacity;
    for (int index = begin; index < end; ++index)
    {
        const QJsonObject object = m_items.at(index).toObject();
        auto* item = new RecBoxItem(this);
        item->setRecText(object.value(QStringLiteral("text")).toString());
        item->setRecImage(object.value(QStringLiteral("path")).toString());
        connect(item,
                &RecBoxItem::keywordRequested,
                this,
                &RecBox::keywordRequested);

        const int pageOffset = index - begin;
        if (m_rowCount == 2 && pageOffset >= firstRowCount)
        {
            m_secondRowLayout->addWidget(item, 1);
        }
        else
        {
            m_firstRowLayout->addWidget(item, 1);
        }
    }

    while (m_firstRowLayout->count() < firstRowCount)
    {
        m_firstRowLayout->addStretch(1);
    }
    if (m_rowCount == 2)
    {
        while (m_secondRowLayout->count() < firstRowCount)
        {
            m_secondRowLayout->addStretch(1);
        }
    }
}

void RecBox::clearItems(QHBoxLayout* layout)
{
    while (layout && layout->count() > 0)
    {
        QLayoutItem* item = layout->takeAt(0);
        if (QWidget* widget = item->widget())
        {
            widget->deleteLater();
        }
        delete item;
    }
}
