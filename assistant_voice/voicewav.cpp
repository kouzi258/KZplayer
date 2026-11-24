#include "voicewav.h"
#include <QFile>
#include <QtEndian>

bool VoiceWav::read(const QString& path, VoiceWav* output, QString* error)
{
    auto fail = [error](const QString& text) { if (error) *error = text; return false; };
    QFile file(path);
    if (!output || !file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024)
        return fail(QStringLiteral("无法读取语音文件，或文件超过 32 MiB。"));
    const QByteArray bytes = file.readAll();
    if (bytes.size() < 44 || bytes.first(4) != "RIFF" || bytes.mid(8, 4) != "WAVE")
        return fail(QStringLiteral("语音文件不是有效的 WAV。"));
    auto u32 = [&bytes](qsizetype at) { return qFromLittleEndian<quint32>(bytes.constData() + at); };
    auto u16 = [&bytes](qsizetype at) { return qFromLittleEndian<quint16>(bytes.constData() + at); };
    const quint64 end = quint64(u32(4)) + 8;
    if (end != quint64(bytes.size())) return fail(QStringLiteral("WAV 长度不完整。"));
    bool hasFormat = false;
    QByteArray pcm;
    for (quint64 at = 12; at + 8 <= end;) {
        const quint64 size = u32(qsizetype(at + 4));
        if (at + 8 + size + (size & 1) > end) return fail(QStringLiteral("WAV 数据块被截断。"));
        const QByteArray type = bytes.mid(qsizetype(at), 4);
        const qsizetype body = qsizetype(at + 8);
        if (type == "fmt ") {
            if (hasFormat || size < 16 || u16(body) != 1 || u16(body + 2) != 1 ||
                u32(body + 4) != 24000 || u32(body + 8) != 48000 ||
                u16(body + 12) != 2 || u16(body + 14) != 16)
                return fail(QStringLiteral("语音必须是 24 kHz 单声道 PCM16。"));
            hasFormat = true;
        } else if (type == "data") {
            if (!pcm.isEmpty() || size == 0 || size % 2 != 0)
                return fail(QStringLiteral("WAV 音频数据无效。"));
            pcm = bytes.mid(body, qsizetype(size));
        }
        at += 8 + size + (size & 1);
        if (at == end) break;
        if (at + 8 > end) return fail(QStringLiteral("WAV 尾部数据无效。"));
    }
    if (!hasFormat || pcm.isEmpty()) return fail(QStringLiteral("WAV 缺少音频格式或数据。"));
    output->format.setSampleRate(24000);
    output->format.setChannelCount(1);
    output->format.setSampleFormat(QAudioFormat::Int16);
    output->pcm = pcm;
    return true;
}
