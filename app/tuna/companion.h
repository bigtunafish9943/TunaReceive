#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QThread>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

#include "adaptive.h"
#include "network.h"

class NvComputer;
class NvHTTP;

/**
 * Talks to TunaStream while a stream runs, on a thread of its own: how the stream is doing (every
 * five seconds), the bitrate it should send, and whatever is picked from the quick menu. A PC
 * without TunaStream answers "not found" and is then left alone.
 */
class Companion : public QObject
{
    Q_OBJECT

public:
    struct Stream {
        int width = 0;
        int height = 0;
        int fps = 60;
        int kbps = 0;
        QString codec;  // h264, hevc or av1
        int bits = 8;
    };

    struct Second {
        double lossPct = 0;
        double fps = 0;
        double slowPct = 0;
        double decodeMs = 0;
        double latencyMs = 0;
        int rtt = 0;
        int rttVariance = 0;
    };

    /// What it wants said on screen, and how long for. Called on its own thread.
    using Say = std::function<void(const QString& text, int ms)>;

    Companion(NvComputer* computer, bool adjustToNetwork, const Stream& stream, Say say);
    ~Companion() override;

    /// Ends its thread. Nothing is said, and no answer arrives, once this returns.
    void stop();

    // All of these return at once, from any thread. Answers arrive on its own thread.
    void second(const Second& figures);
    void setQuality(int kbps);
    void saveReplay();
    /// Saves it in Pictures here, and on the PC.
    void keepPicture(const QImage& picture, bool hdr, const QString& name);
    void sendClipboard(const QString& text);
    void fetchClipboard(std::function<void(const QString& text)> got);
    void invitePlayers(std::function<void(const QString& link)> got);
    void after(int ms, std::function<void()> then);

    void setCodec(const QString& codec, int bits);

    /// The PC's commands, in its own order. Empty until it has said.
    QStringList commands();

    /// How this PC reaches the other, read now and then.
    TunaNetwork network();
    /// Keeps the two clipboards the same: this PC's when the stream comes to the front, the other's when it goes.
    void shareClipboard(const QString& ours);
    void fetchClipboardQuietly(std::function<void(const QString& text)> got);

    int currentKbps() const { return m_CurrentKbps; }
    int settingKbps() const { return m_Stream.kbps; }
    /// False once the PC said it can't change the bitrate during a stream.
    bool canChangeQuality() const { return m_CanChangeQuality; }
    /// The PC's side, as last heard: its frame rate, its delay.
    QJsonObject pc();

private:
    void onThread(std::function<void()> work);
    QByteArray ask(const QString& path, const QString& query, const QByteArray* body = nullptr, int timeoutMs = 8000);
    void readCommands();
    void askForBitrate(int kbps);
    void report(const Second& figures);
    void hear(const QByteArray& answer);
    void playSound(const QString& name);

    QThread m_Thread;
    std::unique_ptr<NvHTTP> m_Http;
    Say m_Say;
    Stream m_Stream;
    QElapsedTimer m_Clock;
    AdaptiveQuality m_Quality;
    std::atomic<int> m_CurrentKbps;
    std::atomic<bool> m_CanChangeQuality {true};
    std::atomic<bool> m_Closing {false};

    // Only on its own thread
    bool m_PcListens = true;
    int m_RecentSeconds = 0;
    Second m_Recent;
    double m_FpsSum = 0;
    int m_Seconds = 0;
    int m_LossSeconds = 0;
    QVector<double> m_Late;  // the last 30 seconds
    qint64 m_LastReplayMs = -10000;
    QString m_SharedClipboard;  // what both have, as far as is known
    QString m_PcAddress;
    int m_Reports = 0;

    QMutex m_Lock;
    QStringList m_Commands;
    TunaNetwork m_Network;
    QJsonObject m_Pc;
};
