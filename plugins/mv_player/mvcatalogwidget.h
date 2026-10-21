#pragma once
#include "interface/IMvLibraryService.h"
#include <QPointer>
#include <QWidget>
class QListWidget;
class QLabel;
class QPushButton;
class MvCatalogWidget final : public QWidget {
    Q_OBJECT
public:
    explicit MvCatalogWidget(QWidget* parent = nullptr);
    ~MvCatalogWidget() override;
    void setLibrary(QObject* capability);
signals:
    void sourceRequested(const QUrl&);
private:
    IMvLibraryService* library() const;
    void refresh();
    void playSelected();
    void editSelected(bool create);
    QPointer<QObject> m_library;
    QMetaObject::Connection m_observation;
    QList<MvVideo> m_videos;
    QListWidget* m_list;
    QLabel* m_hint;
    QPushButton* m_edit;
    QPushButton* m_add;
};
