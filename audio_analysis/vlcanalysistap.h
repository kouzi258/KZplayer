#ifndef VLCANALYSISTAP_H
#define VLCANALYSISTAP_H

#include <QObject>
#include <QUrl>

#include <memory>

namespace AudioAnalysis
{
class PcmFrameQueue;

class VlcAnalysisTap : public QObject
{
    Q_OBJECT

public:
    explicit VlcAnalysisTap(PcmFrameQueue* queue,
                            QObject* parent = nullptr);
    ~VlcAnalysisTap() override;

    virtual bool open(quint64 sessionId,
                      const QUrl& mediaUrl,
                      qint64 positionMs);
    virtual bool play();
    virtual void pause();
    virtual void seek(qint64 positionMs);
    virtual void close();

    virtual bool isOpen() const;
    virtual quint64 sessionId() const;
    virtual qint64 positionMs() const;

signals:
    void unavailable(quint64 sessionId,
                     const QString& reason);

private:
    class Impl;
    std::unique_ptr<Impl> d;
};
}

#endif // VLCANALYSISTAP_H
