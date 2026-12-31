#include "lingxilink.h"
#include <QJsonDocument>
#include <QSerialPortInfo>
#include <QScopedValueRollback>
#include <utility>

LingxiLink::LingxiLink(QIODevice* stream) : m_stream(stream ? *stream : m_port)
{
    m_tick.setInterval(125);
    connect(&m_tick, &QTimer::timeout, this, &LingxiLink::tick);
    m_deadline.setSingleShot(true);
    m_deadline.setTimerType(Qt::PreciseTimer);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        m_statusSent.invalidate();
        finishAsync({{"error", "timeout"}});
    });
    connect(&m_stream, &QIODevice::aboutToClose, this, &LingxiLink::resetBoard);
    connect(&m_stream, &QIODevice::readyRead, this, [this] { acceptBytes(m_stream.readAll()); });
    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
        if (e == QSerialPort::ResourceError || e == QSerialPort::ReadError || e == QSerialPort::WriteError)
            QTimer::singleShot(0, this, [this] {
                if (m_port.error() != QSerialPort::NoError)
                    disconnectBoard();
            });
    });
}
QStringList LingxiLink::candidates() const
{
    QStringList list;
    if (&m_stream != &m_port)
        return list;
    for (const auto& info : QSerialPortInfo::availablePorts())
    {
        // Board U1 is CH340K. Never send commands to the PWLINK2 debug port.
        if (info.vendorIdentifier() == 0x1a86 &&
            (info.productIdentifier() == 0x7522 || info.productIdentifier() == 0x7523))
            list << info.portName();
    }
    return list;
}
void LingxiLink::start()
{
    if (m_started)
        return;
    m_started = true;
    if (m_stream.isOpen())
        m_contact.start();
    m_tick.start();
    tick();
}
void LingxiLink::choosePort(const QString& name)
{
    stop();
    m_portPreference = name;
    start();
}
void LingxiLink::stop()
{
    m_started = false;
    m_tick.stop();
    if (online() && !busy())
    {
        telemetry("BYE");
        if (m_stream.bytesToWrite())
            m_stream.waitForBytesWritten(80);
    }
    disconnectBoard();
}
void LingxiLink::disconnectBoard()
{
    if (m_stream.isOpen())
        m_stream.close(); // aboutToClose clears all in-flight work.
    else
        resetBoard();
}
void LingxiLink::resetBoard()
{
    const bool notify = m_identified || !m_state.isEmpty();
    m_identified = false;
    m_rx.clear();
    m_drop = false;
    m_state = {};
    m_poll = 0;
    m_answer = {};
    m_syncSent.invalidate();
    m_statusSent.invalidate();
    m_itemSeq = 0;
    m_itemSource.clear();
    m_itemSent.invalidate();
    finishAsync({{"error", "offline"}});
    if (notify)
        emit linkChanged();
}
int LingxiLink::sequence()
{
    m_serial = m_serial >= 999999 ? 1 : m_serial + 1;
    return m_serial;
}
bool LingxiLink::enqueue(const QByteArray& data)
{
    if (!online() || data.size() > 370 || data.contains('\n') || data.contains('\r') ||
        data.contains('\0') || m_stream.bytesToWrite() > 800)
        return false;
    const auto frame = data + '\n';
    return m_stream.write(frame) == frame.size();
}
void LingxiLink::telemetry(const QByteArray& command)
{
    if (m_stream.bytesToWrite() < 240)
        enqueue("LX 0 " + command);
}
void LingxiLink::requestItem(int index)
{
    if (!online() || busy() || index < 1 || index > 512 || (m_itemSeq && m_itemSent.elapsed() < 800))
        return;
    const auto seq = sequence();
    if (!enqueue("LX " + QByteArray::number(seq) + " ITEM " + QByteArray::number(index)))
        return;
    m_itemSource = m_state.value("source").toString();
    m_itemSeq = seq;
    m_itemSent.start();
}
void LingxiLink::tick()
{
    if (!m_started)
        return;
    if (!m_stream.isOpen())
    {
        if (&m_stream != &m_port || (m_contact.isValid() && m_contact.elapsed() < 1800))
            return;
        m_contact.start();
        const auto ports = candidates();
        if (m_portPreference.isEmpty() && ports.size() != 1)
            return;
        const auto name = m_portPreference.isEmpty() ? ports.first() : m_portPreference;
        if (!ports.contains(name))
            return;
        m_port.setPortName(name);
        m_port.setBaudRate(115200);
        m_port.setReadBufferSize(8192);
        if (!m_port.open(QIODevice::ReadWrite))
            return;
        m_port.setDataTerminalReady(false);
        m_port.setRequestToSend(false);
        m_contact.start();
        return;
    }
    if (!busy() && m_contact.elapsed() > (m_identified ? 3400 : 2650))
    {
        disconnectBoard();
        return;
    }
    if (!m_identified)
        return;
    if (!m_syncSent.isValid() || m_syncSent.elapsed() >= 525)
    {
        emit heartbeat();
        m_syncSent.start();
    }
    // Keep the firmware's 3.2 s heartbeat alive during a slow multi-step handoff.
    if (!busy() && (!m_statusSent.isValid() || m_statusSent.elapsed() >= 950))
    {
        m_poll = sequence();
        enqueue("LX " + QByteArray::number(m_poll) + " STATUS");
        m_statusSent.start();
    }
}
void LingxiLink::acceptBytes(const QByteArray& bytes)
{
    for (char ch : bytes)
    {
        if (ch == '\r')
            continue;
        if (ch == '\n')
        {
            const auto line = m_rx;
            m_rx.clear();
            if (!m_drop && !line.isEmpty())
                parse(line);
            m_drop = false;
        }
        else if (!m_drop)
        {
            if (m_rx.size() >= 1536)
            {
                m_rx.clear();
                m_drop = true;
            }
            else
                m_rx += ch;
        }
    }
}
void LingxiLink::parse(const QByteArray& frame)
{
    if (!m_started || !m_stream.isOpen())
        return;
    if (!m_identified)
    {
        if (frame != "LXB1 QtMusic.Lingxi 1")
            return;
        m_identified = true;
        m_contact.start();
        emit linkChanged();
        tick();
        return;
    }
    if (frame.startsWith("K1 ") && m_state.value("mode") == "pc")
    {
        auto parts = frame.split(' ');
        if (parts.size() == 2 && (parts[1] == "prev" || parts[1] == "next" || parts[1] == "toggle" ||
                                  parts[1] == "mode" || parts[1] == "rewind" || parts[1] == "forward"))
            emit keyPressed(QString::fromLatin1(parts[1]), 0);
        if (parts.size() == 3 && parts[1] == "volume")
        {
            bool ok = false;
            const int v = parts[2].toInt(&ok);
            if (ok && v >= 0 && v <= 100)
                emit keyPressed(QStringLiteral("volume"), v);
        }
        return;
    }
    if (!frame.startsWith('{'))
        return;
    const auto obj = QJsonDocument::fromJson(frame).object();
    const int n = obj.value("seq").toInt(-1);
    if (obj.value("device") != "LX1" || !obj.value("ok").isBool() || n <= 0)
        return;
    if (n == m_itemSeq)
    {
        m_itemSeq = 0;
        m_contact.start();
        if (obj.value("ok").toBool() && obj.contains("id"))
            emit itemReady(obj, m_itemSource);
        return;
    }
    if (n != m_waiting && n != m_poll)
        return;
    m_contact.start();
    if (n == m_waiting && !m_reply)
        m_answer = obj;
    if (n == m_poll)
        m_poll = 0;
    if (obj.contains("mode") && obj.contains("track") && obj.contains("volume"))
    {
        m_state = obj;
        emit statusChanged();
    }
    if (n == m_waiting)
        finishAsync(obj);
}
bool LingxiLink::sendRequest(const QByteArray& command)
{
    // A status poll sent before this command cannot describe its result.
    m_poll = 0;
    return enqueue("LX " + QByteArray::number(m_waiting) + ' ' + command);
}
void LingxiLink::requestAsync(const QByteArray& command, Reply done, int timeout)
{
    if (!done)
        return;
    if (!online())
        return done({{"error", "offline"}});
    if (busy())
        return done({{"error", "busy"}});
    m_waiting = sequence();
    m_reply = std::move(done);
    m_deadline.start(timeout);
    if (!sendRequest(command))
        finishAsync({{"error", "busy"}});
}
void LingxiLink::cancelRequest()
{
    m_statusSent.invalidate();
    finishAsync({{"error", "cancelled"}});
}
void LingxiLink::finishAsync(const QJsonObject& result)
{
    if (!m_reply)
        return;
    m_deadline.stop();
    m_waiting = 0;
    // Release the slot before the callback starts the next handoff step.
    auto done = std::exchange(m_reply, {});
    done(result);
}
QJsonObject LingxiLink::request(const QByteArray& command, int timeout)
{
    if (!online())
        return {{"error", "offline"}};
    if (busy())
        return {{"error", "busy"}};
    QScopedValueRollback<int> guard(m_waiting, sequence());
    m_answer = {};
    if (!sendRequest(command))
        return {{"error", "busy"}};
    QElapsedTimer time;
    time.start();
    // Windows can have a heartbeat pending when a button is clicked. Drive
    // overlapped writes to completion before blocking for the numbered ACK.
    while (online() && m_stream.bytesToWrite() && time.elapsed() < timeout)
    {
        if (!m_stream.waitForBytesWritten(qMax(1, timeout - int(time.elapsed()))))
            break;
    }
    while (online() && m_answer.isEmpty() && time.elapsed() < timeout)
    {
        const int wait = qBound(1, timeout - int(time.elapsed()), 20);
        m_stream.waitForReadyRead(wait);
        if (m_stream.bytesAvailable())
            acceptBytes(m_stream.readAll());
    }
    if (qEnvironmentVariableIsSet("QTMUSIC_LINGXI_TRACE"))
        qInfo() << "Board" << command.split(' ').first() << m_waiting << time.elapsed()
                << m_answer.value("ok").toBool() << m_answer.value("error").toString()
                << m_answer.value("mode").toString() << m_stream.bytesToWrite();
    return m_answer.isEmpty() ? QJsonObject{{"error", "timeout"}} : m_answer;
}
