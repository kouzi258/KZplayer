#include "cardexport.h"
#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>
#include <algorithm>

namespace
{
QByteArray header(quint32 bytes)
{
    QByteArray data;
    QDataStream s(&data, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("RIFF", 4);
    s << quint32(bytes + 36);
    s.writeRawData("WAVEfmt ", 8);
    s << quint32(16) << quint16(1) << quint16(1) << quint32(32000) << quint32(64000) << quint16(2)
      << quint16(16);
    s.writeRawData("data", 4);
    s << bytes;
    return data;
}
bool writeFile(const QString& path, const QByteArray& data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(data) == data.size() && f.flush();
}
QString bounded(QString s, int cap)
{
    s = s.simplified();
    while (s.toUtf8().size() > cap)
        s.chop(1);
    if (!s.isEmpty() && s.back().isHighSurrogate())
        s.chop(1);
    return s;
}
QByteArray glyphs(const QSet<ushort>& codes)
{
    auto list = codes.values();
    std::sort(list.begin(), list.end());
    QByteArray b;
    QDataStream out(&b, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    QImage tile(16, 16, QImage::Format_RGB32);
    QFont face;
    face.setPixelSize(15);
    for (auto c : list)
    {
        tile.fill(Qt::black);
        QPainter p(&tile);
        p.setFont(face);
        p.setPen(Qt::white);
        p.drawText(tile.rect(), Qt::AlignCenter | Qt::TextSingleLine, QString(QChar(c)));
        p.end();
        out << quint16(c);
        for (int y = 0; y < 16; y++)
        {
            quint16 mask = 0;
            for (int x = 0; x < 16; x++)
                if (qGray(tile.pixel(x, y)) >= 80)
                    mask |= quint16(0x8000 >> x);
            out << mask;
        }
    }
    return b;
}
} // namespace
CardExport::~CardExport()
{
    cancel();
}
void CardExport::stopDecoder()
{
    if (!m_decoder)
        return;
    disconnect(m_decoder, nullptr, this, nullptr);
    m_decoder->stop();
    m_decoder->deleteLater();
    m_decoder = nullptr;
}
void CardExport::cancel()
{
    stopDecoder();
    m_wav.close();
    m_folder.reset();
    m_i = 0;
    m_tracks.clear();
    m_index.clear();
    m_chars.clear();
}
void CardExport::fail(const QString& reason)
{
    cancel();
    emit done(false, reason);
}

void CardExport::addCharacters(const QString& text)
{
    for (QChar c : text)
        if (c.unicode() >= 128 && !c.isSurrogate())
            m_chars.insert(c.unicode());
}
void CardExport::start(const QString& root, const QString& name, const QList<Entry>& songs)
{
    if (busy())
        return;
    m_name = bounded(name, 60);
    m_base = QDir(root).filePath("QTMUSIC");
    if (root.isEmpty() || !QFileInfo(root).isDir() || songs.isEmpty() || songs.size() > 128 ||
        m_name.isEmpty())
        return fail(tr("请选择 1 到 128 首本地歌曲和可写目录。"));
    if (QFileInfo(m_base).isSymLink() || !QDir().mkpath(m_base))
        return fail(tr("无法创建 QTMUSIC 目录。"));
    m_folder = std::make_unique<QTemporaryDir>(QDir(m_base).filePath(".pending-XXXXXX"));
    if (!m_folder->isValid())
        return fail(tr("无法写入，请检查磁盘空间。"));
    m_tracks = songs;
    addCharacters(m_name);
    next();
}
void CardExport::next()
{
    if (!m_folder)
        return;
    if (m_i >= m_tracks.size())
    {
        if (m_chars.size() > 192 * 1024 / 34)
            return fail(tr("字库过大，请把歌单拆分后导出。"));
        if (!writeFile(m_folder->filePath("NAME.TXT"), m_name.toUtf8()) ||
            !writeFile(m_folder->filePath("INDEX.TXT"), m_index) ||
            !writeFile(m_folder->filePath("FONT.BIN"), glyphs(m_chars)))
            return fail(tr("歌单索引写入失败。"));
        const QString dest =
            QDir(m_base).filePath("P" + QUuid::createUuid().toString(QUuid::Id128).left(7).toUpper());
        if (!QDir().rename(m_folder->path(), dest))
            return fail(tr("发布歌单失败，原歌单已保留。"));
        m_folder->setAutoRemove(false);
        cancel();
        emit done(true, QDir::toNativeSeparators(dest));
        return;
    }
    const auto& song = m_tracks.at(m_i);
    const QFileInfo info(song.source.toLocalFile());
    if (!song.source.isLocalFile() || !song.source.host().isEmpty() || !info.isFile() ||
        !info.isReadable() || info.isSymLink())
        return fail(tr("曲目不可读取，请先下载到本地。"));
    const auto base = QString::number(m_i + 1).rightJustified(4, '0');
    const auto title = bounded(song.title.isEmpty() ? info.completeBaseName() : song.title, 108);
    const auto id = QCryptographicHash::hash(song.source.toEncoded(), QCryptographicHash::Sha256).toHex();
    m_index += base.toLatin1() + ".WAV\t" + id + '\t' + title.toUtf8() + '\n';
    addCharacters(title);
    QFileInfo lrc(song.lrc);
    if (!lrc.isFile())
        lrc = QFileInfo(info.absoluteDir(), info.completeBaseName() + ".lrc");
    if (lrc.suffix().compare("lrc", Qt::CaseInsensitive) == 0 && lrc.isReadable() && !lrc.isSymLink())
    {
        QFile f(lrc.absoluteFilePath());
        if (f.size() > 65535 || !f.open(QIODevice::ReadOnly))
            return fail(tr("歌词无法读取或超出 64 KiB。"));
        auto bytes = f.readAll();
        auto text = QString::fromUtf8(bytes);
        if (text.contains(QChar::ReplacementCharacter))
            text = QString::fromLocal8Bit(bytes);
        text.remove('\r');
        addCharacters(text);
        if (text.toUtf8().size() > 65535 || !writeFile(m_folder->filePath(base + ".LRC"), text.toUtf8()))
            return fail(tr("无法写入歌词。"));
    }
    m_wav.setFileName(m_folder->filePath(base + ".WAV"));
    if (!m_wav.open(QIODevice::WriteOnly | QIODevice::NewOnly) || m_wav.write(header(0)) != 44)
        return fail(tr("无法创建 WAV 文件。"));
    emit progress(m_i + 1, m_tracks.size(), title);
    m_decoder = new QAudioDecoder(this);
    QAudioFormat format;
    format.setSampleFormat(QAudioFormat::Int16);
    format.setChannelCount(1);
    format.setSampleRate(32000);
    connect(m_decoder, &QAudioDecoder::bufferReady, this, [this, format] {
        if (!m_decoder)
            return;
        const auto buffer = m_decoder->read();
        if (!buffer.isValid() || buffer.format() != format || m_wav.size() > 0x7fffffff ||
            m_wav.write(buffer.constData<char>(), buffer.byteCount()) != buffer.byteCount())
            fail(tr("音频转换失败或目标空间不足。"));
    });
    connect(m_decoder, &QAudioDecoder::finished, this, [this] {
        const auto n = m_wav.size() - 44;
        if (n <= 0 || !m_wav.seek(0) || m_wav.write(header(quint32(n))) != 44 || !m_wav.flush())
            return fail(tr("音频不完整，未导出歌单。"));
        m_wav.close();
        stopDecoder();
        ++m_i;
        QTimer::singleShot(0, this, &CardExport::next);
    });
    connect(m_decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this,
            [this](QAudioDecoder::Error) { fail(tr("解码失败，已取消本次导出。")); });
    m_decoder->setSource(song.source);
    if (m_decoder)
        m_decoder->setAudioFormat(format);
    if (m_decoder)
        m_decoder->start();
}
