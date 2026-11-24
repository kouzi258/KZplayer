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
    void cancelResolution(bool all = false);
    int pendingOperationCount() const { return m_resolving ? 1 : 0; }
    QString resolvedTitle() const { return m_resolvedTitle; }
signals:
    void sourceRequested(const QUrl&);
    void resolutionChanged();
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
    quint64 m_generation = 0;
    bool m_resolving = false;
    QString m_resolvedTitle;
};
