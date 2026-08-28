#ifndef VLCANALYSISTAP_H
#define VLCANALYSISTAP_H

#include <QObject>
#include <QUrl>

#include <memory>

namespace AudioAnalysis
{
class PcmFrameQueue;

class VlcAnalysisTap final : public QObject
{
    Q_OBJECT

public:
    explicit VlcAnalysisTap(PcmFrameQueue* queue,
                            QObject* parent = nullptr);
    ~VlcAnalysisTap() override;

    bool open(quint64 sessionId,
              const QUrl& mediaUrl,
              qint64 positionMs);
    bool play();
    void pause();
    void seek(qint64 positionMs);
    void close();

    bool isOpen() const;
    quint64 sessionId() const;
    qint64 positionMs() const;

signals:
    void unavailable(quint64 sessionId,
                     const QString& reason);

private:
    class Impl;
    std::unique_ptr<Impl> d;
};
}

#endif // VLCANALYSISTAP_H
