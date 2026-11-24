#pragma once

#include <QAbstractListModel>
#include <QVariantMap>

// Read-only presentation rows. Never put credentials or authenticated URLs here.
class MobileListModel final : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit MobileListModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QList<QVariantMap> rows);
private:
    QList<QVariantMap> m_rows;
};
