#pragma once
#include <QAudioFormat>
#include <QByteArray>
#include <QString>

struct VoiceWav {
    QAudioFormat format;
    QByteArray pcm;
    static bool read(const QString& path, VoiceWav* output, QString* error);
};
