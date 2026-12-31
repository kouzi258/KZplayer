#pragma once
#include "interface/IMvLibraryService.h"
#include <QPointer>
#include <QWidget>
class QListWidget;
class QLabel;
class QLineEdit;
class QStackedLayout;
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
    void filter();
    void updateActions();
    void showHint(const QString& message);
    int selectedRow() const;
    void playSelected();
    void editSelected(bool create);
    QPointer<QObject> m_library;
    QMetaObject::Connection m_observation;
    QMetaObject::Connection m_disconnect;
    QList<MvVideo> m_videos;
    QListWidget* m_list;
    QLineEdit* m_search;
    QStackedLayout* m_pages;
    QLabel* m_empty;
    QLabel* m_hint;
    QPushButton* m_play;
    QPushButton* m_scan;
    QPushButton* m_cancel;
    QPushButton* m_edit;
    QPushButton* m_add;
    quint64 m_generation = 0;
    bool m_resolving = false;
    QString m_pendingId;
    QString m_resolvedTitle;
    QString m_summary;
    QString m_error;
};
