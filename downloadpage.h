#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QWidget>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QLineEdit;
class QTimer;
class QProgressBar;

struct TransferRow
{
    QString id, title, path, state, detail;
    bool upload = false;
    qint64 bytes = 0, total = 0;
    double fraction = 0;
};

class DownloadPage final : public QWidget
{
    Q_OBJECT
public:
    explicit DownloadPage(QWidget* parent = nullptr);
    void setDownloadDirectory(const QString& directory);
    QString downloadDirectory() const { return m_directory; }
    void updateRow(const TransferRow& row);
    void removeRow(const QString& id);
    void resetUploads();
    void showNotice(const QString& message);
    void applySettings();

signals:
    void backRequested();
    void openDirectoryRequested(const QString& path);
    void actionRequested(const QString& id, bool upload, const QString& action);
    void uploadRequested(const QStringList& paths);
    void playlistRequested();
    void limitsChanged(int downloads, int uploads, int downloadKiB, int uploadKiB);

private:
    struct Entry
    {
        TransferRow data;
        QListWidgetItem* item = nullptr;
        qint64 sampled = 0, lastBytes = 0;
        double speed = 0;
    };
    void refresh();
    void paintEntry(Entry& entry);
    void runBatch(const QString& action);
    void settingsDialog();
    void selectFiles(bool directory);
    void request(const QString& id, const QString& action);
    bool matches(const TransferRow& row) const;

    QString m_directory;
    QHash<QString, Entry> m_rows;
    QElapsedTimer m_clock;
    QListWidget* m_list;
    QProgressBar* m_overall;
    QLabel *m_summary, *m_empty, *m_notice;
    QLineEdit* m_search;
    QTimer* m_refresh;
    QPushButton* m_folder;
    QList<QPushButton*> m_filters;
    int m_filter = 0;
    int m_downloads = 2, m_uploads = 2, m_downloadKiB = 0, m_uploadKiB = 0;
};
