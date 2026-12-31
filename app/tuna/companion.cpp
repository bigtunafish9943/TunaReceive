#include "companion.h"
#include "draw.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include <cmath>

#ifdef Q_OS_WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#define REPORT_EVERY_SECONDS 5

namespace {
/// The PC doesn't know this request: it isn't TunaStream, or an older one.
struct NotThere {};

// The same message can come again in the next stream
std::atomic<qint64> s_LastMessageId {0};
}

Companion::Companion(NvComputer* computer, bool adjustToNetwork, const Stream& stream, Say say) :
    m_Http(new NvHTTP(computer)),
    m_Say(std::move(say)),
    m_Stream(stream),
    m_Quality(stream.kbps, stream.fps, adjustToNetwork),
    m_CurrentKbps(stream.kbps)
{
    m_Clock.start();
    m_Thread.setObjectName("TunaStream");
    m_Http->moveToThread(&m_Thread);
    moveToThread(&m_Thread);
    m_Thread.start();
    m_PcAddress = m_Http->address().address();
    onThread([this]() {
        readCommands();
        const TunaNetwork network = TunaNetwork::read(m_PcAddress);
        QMutexLocker lock(&m_Lock);
        m_Network = network;
    });
}

Companion::~Companion()
{
    stop();
}

void Companion::stop()
{
    // Ends a request that's under way too, as its wait is an event loop on that thread
    m_Closing = true;
    m_Thread.quit();
    m_Thread.wait();
}

void Companion::onThread(std::function<void()> work)
{
    QMetaObject::invokeMethod(this, [this, work = std::move(work)]() {
        if (!m_Closing) {
            work();
        }
    }, Qt::QueuedConnection);
}

QByteArray Companion::ask(const QString& path, const QString& query, const QByteArray* body, int timeoutMs)
{
    QUrl url(m_Http->m_BaseUrlHttps);
    url.setPath("/" + path);
    if (!query.isEmpty()) {
        url.setQuery(query, QUrl::StrictMode);
    }
    try {
        return m_Http->openConnectionToByteArray(url, body, body ? QStringLiteral("text/plain; charset=utf-8") : QString(),
                                                 timeoutMs, NvHTTP::NVLL_NONE);
    } catch (const QtNetworkReplyException& e) {
        if (e.getError() == QNetworkReply::ContentNotFoundError) {
            throw NotThere();
        }
        throw;
    }
}

void Companion::readCommands()
{
    try {
        const QString info = QString::fromUtf8(ask("serverinfo", QString()));
        QStringList names;
        QXmlStreamReader xml(info);
        while (!xml.atEnd()) {
            if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("ServerCommand")) {
                names.append(xml.readElementText());
            }
        }
        QMutexLocker lock(&m_Lock);
        m_Commands = names;
    } catch (const NotThere&) {
    } catch (const std::exception& e) {
        qWarning() << "PC commands:" << e.what();
    }
}

QStringList Companion::commands()
{
    QMutexLocker lock(&m_Lock);
    return m_Commands;
}

TunaNetwork Companion::network()
{
    QMutexLocker lock(&m_Lock);
    return m_Network;
}

QJsonObject Companion::pc()
{
    QMutexLocker lock(&m_Lock);
    return m_Pc;
}

void Companion::setCodec(const QString& codec, int bits)
{
    onThread([this, codec, bits]() {
        m_Stream.codec = codec;
        m_Stream.bits = bits;
    });
}

void Companion::second(const Second& figures)
{
    onThread([this, figures]() {
        const int kbps = m_Quality.health(figures.lossPct, figures.fps, figures.slowPct, m_Clock.elapsed());
        if (kbps > 0) {
            askForBitrate(kbps);
        }
        report(figures);
    });
}

void Companion::setQuality(int kbps)
{
    onThread([this, kbps]() {
        const int wanted = m_Quality.choose(kbps, m_Clock.elapsed());
        if (wanted > 0) {
            askForBitrate(wanted);
        }
        if (m_CanChangeQuality) {
            m_Say(tr("Picture quality: %1 Mbps").arg(qRound(kbps / 1000.0)), 2500);
        }
        else {
            m_Say(tr("This PC can't change the picture quality during a stream"), 4000);
        }
    });
}

void Companion::askForBitrate(int kbps)
{
    qInfo() << "Asking the PC for" << kbps << "kbps";
    m_CurrentKbps = kbps;
    try {
        ask("tuna/bitrate", "kbps=" + QString::number(kbps));
    } catch (const NotThere&) {
        qInfo() << "This PC can't change the bitrate during a stream";
        m_Quality.disable();
        m_CanChangeQuality = false;
        m_CurrentKbps = m_Stream.kbps;
    } catch (const std::exception& e) {
        qWarning() << "Bitrate:" << e.what();
    }
}

void Companion::report(const Second& figures)
{
    if (figures.fps > 0) {
        m_FpsSum += figures.fps;
        m_Seconds++;
    }
    if (figures.lossPct > 0) {
        m_LossSeconds++;
    }
    m_Late.append(figures.slowPct);
    if (m_Late.size() > 30) {
        m_Late.removeFirst();
    }

    if (!m_PcListens) {
        return;
    }
    m_RecentSeconds++;
    m_Recent.lossPct += figures.lossPct;
    m_Recent.slowPct += figures.slowPct;
    m_Recent.fps += figures.fps;
    m_Recent.decodeMs += figures.decodeMs;
    m_Recent.latencyMs += figures.latencyMs;
    if (m_RecentSeconds < REPORT_EVERY_SECONDS) {
        return;
    }

    double late = 0;
    for (double pct : m_Late) {
        late += pct;
    }
    const auto average = [this](double sum, int digits) { return QString::number(sum / m_RecentSeconds, 'f', digits); };
    if (++m_Reports % 6 == 0) {
        const TunaNetwork network = TunaNetwork::read(m_PcAddress);
        QMutexLocker lock(&m_Lock);
        m_Network = network;
    }
    const TunaNetwork net = network();
    QString link;
    if (!net.kind.isEmpty()) {
        link = "&net=" + net.kind + "&link=" + QString::number(net.linkMbps);
        if (net.signal >= 0) {
            link += "&signal=" + QString::number(net.signal);
        }
    }
    const QString query = "loss=" + average(m_Recent.lossPct, 2) +
            "&slow=" + average(m_Recent.slowPct, 1) +
            "&fps=" + average(m_Recent.fps, 1) +
            "&decode=" + average(m_Recent.decodeMs, 2) +
            "&latency=" + QString::number(qRound(m_Recent.latencyMs / m_RecentSeconds)) +
            "&kbps=" + QString::number(m_CurrentKbps) +
            "&setting=" + QString::number(m_Stream.kbps) +
            "&avgfps=" + QString::number(m_Seconds > 0 ? m_FpsSum / m_Seconds : 0, 'f', 1) +
            "&late30=" + QString::number(late / m_Late.size(), 'f', 2) +
            "&lossec=" + QString::number(m_LossSeconds) +
            "&scale=100" +
            "&codec=" + m_Stream.codec +
            "&bits=" + QString::number(m_Stream.bits) +
            "&rtt=" + QString::number(figures.rtt) +
            "&rttvar=" + QString::number(figures.rttVariance) + link;
    m_RecentSeconds = 0;
    m_Recent = Second();

    try {
        hear(ask("tuna/report", query));
    } catch (const NotThere&) {
        m_PcListens = false;
    } catch (const std::exception&) {
        // A missed report doesn't matter; the next one comes in five seconds
    }
}

void Companion::hear(const QByteArray& answer)
{
    const QJsonObject json = QJsonDocument::fromJson(answer).object();
    if (json["pc"].isObject()) {
        QMutexLocker lock(&m_Lock);
        m_Pc = json["pc"].toObject();
    }
    const QJsonArray messages = json["messages"].toArray();
    for (const QJsonValue& value : messages) {
        const QJsonObject message = value.toObject();
        const qint64 id = message["id"].toInteger();
        // Shown once each, even if the PC sends one again
        if (id != 0 && id <= s_LastMessageId) {
            continue;
        }
        s_LastMessageId = qMax(s_LastMessageId.load(), id);
        const QString text = message["text"].toString().trimmed().left(300);
        if (!text.isEmpty()) {
            m_Say(text, 7000);
        }
        const QString sound = message["sound"].toString();
        if (!sound.isEmpty()) {
            playSound(sound);
        }
    }
}

void Companion::playSound(const QString& name)
{
#ifdef Q_OS_WIN32
    try {
        QUrlQuery query;
        query.addQueryItem("name", name);
        const QByteArray bytes = ask("tuna/sound", query.toString(QUrl::FullyEncoded), nullptr, 15000);
        // Windows plays WAV and MP3 by itself, from a file
        mciSendStringW(L"close tunasound", nullptr, 0, nullptr);
        const QString path = QDir::toNativeSeparators(QDir::temp().filePath(
                bytes.startsWith("RIFF") ? "TunaReceive-sound.wav" : "TunaReceive-sound.mp3"));
        QFile file(path);
        if (bytes.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
            return;
        }
        file.close();
        const QString open = QStringLiteral("open \"%1\" type mpegvideo alias tunasound").arg(path);
        if (mciSendStringW(reinterpret_cast<const wchar_t*>(open.utf16()), nullptr, 0, nullptr) == 0) {
            mciSendStringW(L"play tunasound", nullptr, 0, nullptr);
        }
    } catch (const NotThere&) {
    } catch (const std::exception& e) {
        qWarning() << "Sound:" << e.what();
    }
#else
    Q_UNUSED(name)
#endif
}

void Companion::shareClipboard(const QString& ours)
{
    onThread([this, ours]() {
        if (ours.isEmpty() || ours == m_SharedClipboard) {
            return;
        }
        try {
            const QByteArray body = ours.toUtf8();
            ask("actions/clipboard", "type=text", &body);
            m_SharedClipboard = ours;
        } catch (const NotThere&) {
        } catch (const std::exception& e) {
            qWarning() << "Clipboard:" << e.what();
        }
    });
}

void Companion::fetchClipboardQuietly(std::function<void(const QString&)> got)
{
    onThread([this, got]() {
        try {
            const QString text = QString::fromUtf8(ask("actions/clipboard", "type=text"));
            if (!text.isEmpty() && text != m_SharedClipboard) {
                m_SharedClipboard = text;
                got(text);
            }
        } catch (const NotThere&) {
        } catch (const std::exception& e) {
            qWarning() << "Clipboard:" << e.what();
        }
    });
}

void Companion::saveReplay()
{
    onThread([this]() {
        const qint64 now = m_Clock.elapsed();
        if (now - m_LastReplayMs < 3000) {
            return;
        }
        m_LastReplayMs = now;
        m_Say(tr("Saving the last moments on the PC…"), 20000);
        QString said = tr("The replay couldn't be saved");
        try {
            const QJsonObject out = QJsonDocument::fromJson(ask("tuna/replay", QString(), nullptr, 60000)).object();
            if (out["saved"].toBool()) {
                said = tr("Replay saved on the PC");
            }
            else if (out["reason"].toString() == QLatin1String("off")) {
                said = tr("Replays are off. Turn them on in TunaStream's settings on the PC.");
            }
        } catch (const NotThere&) {
            said = tr("Replays need TunaStream on the PC, up to date");
        } catch (const std::exception& e) {
            qWarning() << "Replay:" << e.what();
        }
        m_Say(said, 4000);
    });
}

void Companion::keepPicture(const QImage& picture, bool hdr, const QString& name)
{
    onThread([this, picture, hdr, name]() {
        const QImage image = hdr ? TunaDraw::fromHdr10(picture) : picture.convertToFormat(QImage::Format_RGB32);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        QString kind = "jpg";
        if (!image.save(&buffer, "JPG", 95)) {
            // Without the part of Qt that writes JPEG
            bytes.clear();
            buffer.seek(0);
            kind = "png";
            image.save(&buffer, "PNG");
        }
        buffer.close();

        bool here = false;
        QDir folder(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        if (!bytes.isEmpty() && folder.mkpath("TunaReceive") && folder.cd("TunaReceive")) {
            QString title = QString(name).replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f<>:\"/\\\\|?*]")), " ").trimmed().left(100);
            if (title.isEmpty()) {
                title = "Stream";
            }
            QFile file(folder.filePath(title + " " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm.ss") + "." + kind));
            here = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        }
        bool there = false;
        try {
            there = !bytes.isEmpty() && QJsonDocument::fromJson(ask("tuna/screenshot", QString(), &bytes, 30000)).object()["saved"].toBool();
        } catch (const NotThere&) {
        } catch (const std::exception& e) {
            qWarning() << "Screenshot:" << e.what();
        }
        m_Say(here && there ? tr("Screenshot saved here and on the PC") :
              here ? tr("Screenshot saved in Pictures, TunaReceive") :
              there ? tr("Screenshot saved on the PC") : tr("The screenshot couldn't be saved"), 3000);
    });
}

void Companion::sendClipboard(const QString& text)
{
    onThread([this, text]() {
        try {
            const QByteArray body = text.toUtf8();
            ask("actions/clipboard", "type=text", &body);
            m_Say(tr("Copied to the PC's clipboard"), 2500);
        } catch (const NotThere&) {
            m_Say(tr("This PC can't share its clipboard"), 4000);
        } catch (const std::exception& e) {
            qWarning() << "Clipboard:" << e.what();
            m_Say(tr("The PC didn't take the clipboard. Check this device's permissions in TunaStream."), 5000);
        }
    });
}

void Companion::fetchClipboard(std::function<void(const QString&)> got)
{
    onThread([this, got]() {
        try {
            const QString text = QString::fromUtf8(ask("actions/clipboard", "type=text"));
            if (text.isEmpty()) {
                m_Say(tr("There's no text on the PC's clipboard"), 3000);
                return;
            }
            got(text);
            m_Say(tr("The PC's clipboard is on this PC now"), 2500);
        } catch (const NotThere&) {
            m_Say(tr("This PC can't share its clipboard"), 4000);
        } catch (const std::exception& e) {
            qWarning() << "Clipboard:" << e.what();
            m_Say(tr("The PC didn't share its clipboard. Check this device's permissions in TunaStream."), 5000);
        }
    });
}

void Companion::invitePlayers(std::function<void(const QString&)> got)
{
    onThread([this, got]() {
        QString said = tr("The invitation couldn't be made");
        try {
            const QJsonObject out = QJsonDocument::fromJson(ask("tuna/pad/invite", QString())).object();
            const QString link = out["url"].toString();
            if (!link.isEmpty()) {
                got(link);
                return;
            }
            if (out["error"].toString() == QLatin1String("not allowed")) {
                said = tr("This device isn't allowed to do that. Its permissions are in TunaStream on the PC.");
            }
        } catch (const NotThere&) {
            said = tr("Inviting players needs TunaStream on the PC, up to date");
        } catch (const std::exception& e) {
            qWarning() << "Invite players:" << e.what();
        }
        m_Say(said, 5000);
    });
}

void Companion::after(int ms, std::function<void()> then)
{
    onThread([this, ms, then]() {
        QTimer::singleShot(ms, this, then);
    });
}
