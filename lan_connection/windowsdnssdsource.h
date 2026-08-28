#ifndef WINDOWSDNSSDSOURCE_H
#define WINDOWSDNSSDSOURCE_H

#include "landiscoverysource.h"

class WindowsDnsSdSource final
    : public LanDiscoverySource
{
    Q_OBJECT

public:
    explicit WindowsDnsSdSource(QObject* parent = nullptr);
    ~WindowsDnsSdSource() override;

    void start() override;
    void stop() override;

private:
    class Impl;
    Impl* d = nullptr;
};

#endif // WINDOWSDNSSDSOURCE_H
