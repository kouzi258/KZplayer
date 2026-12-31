#pragma once
#include <QObject>
#include <QFile>
#include <QTemporaryDir>
#include <QSet>
#include <QUrl>
#include <memory>
class QAudioDecoder;

// Export to a new directory. A callback never publishes half a playlist.
class CardExport final : public QObject
{
    Q_OBJECT
  public:
    struct Entry
    {
        QUrl source;
        QString title;
        QString lrc;
    };
    explicit CardExport(QObject* parent = nullptr) : QObject(parent) {}
    ~CardExport() override;
    void start(const QString& root, const QString& name, const QList<Entry>& songs);
    bool busy() const { return bool(m_folder); }
    void cancel();
  signals:
    void progress(int index, int total, const QString& title);
    void done(bool ok, const QString& result);

  private:
    void fail(const QString& message);
    void next();
    void addCharacters(const QString& text);
    void stopDecoder();
    QString m_base, m_name;
    QByteArray m_index;
    QList<Entry> m_tracks;
    int m_i = 0;
    std::unique_ptr<QTemporaryDir> m_folder;
    QSet<ushort> m_chars;
    QAudioDecoder* m_decoder = nullptr;
    QFile m_wav;
};
