#include "mobilelistmodel.h"
#include <utility>

int MobileListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}
QVariant MobileListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()
        || role != Qt::UserRole + 1) return {};
    return m_rows.at(index.row());
}
QHash<int, QByteArray> MobileListModel::roleNames() const
{
    return {{Qt::UserRole + 1, "entry"}};
}
void MobileListModel::replace(QList<QVariantMap> rows)
{
    if (m_rows == rows) return;
    bool sameOrder = m_rows.size() == rows.size();
    for (qsizetype index = 0; sameOrder && index < rows.size(); ++index)
        sameOrder = m_rows.at(index).value("id") == rows.at(index).value("id");
    if (sameOrder) {
        for (qsizetype row = 0; row < rows.size(); ++row) {
            if (m_rows.at(row) == rows.at(row)) continue;
            m_rows[row] = std::move(rows[row]);
            const auto changed = index(static_cast<int>(row), 0);
            emit dataChanged(changed, changed, {Qt::UserRole + 1});
        }
        return;
    }
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
}
