#pragma once

#include <QObject>
#include <QSharedPointer>
#include <QString>

#include <atomic>
#include <functional>

class NvComputer;
class NvHTTP;

/**
 * What a TunaStream PC offers outside a stream: carrying on with the game being played there, the
 * week's play, files sent from it, and sleep. Every question is asked on a thread of its own, and
 * another kind of host is simply never asked.
 */
class PcLink : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool tuna READ tuna NOTIFY changed)
    /// The game being played at the PC right now, or empty
    Q_PROPERTY(QString playing READ playing NOTIFY changed)

public:
    explicit PcLink(QObject* parent) : QObject(parent) {}

    void setComputer(const QSharedPointer<NvComputer>& computer);

    bool tuna() const { return m_Tuna; }
    QString playing() const { return m_Playing; }

    /// Asks what's being played there, and fetches any files it has sent. Harmless to call often.
    Q_INVOKABLE void check();
    /// Tells the PC that the next stream carries on with its game; continueReady follows.
    Q_INVOKABLE void continueHere();
    Q_INVOKABLE void sleep();
    Q_INVOKABLE void askWeek();
    Q_INVOKABLE void askTrophies();
    Q_INVOKABLE void sendLog();
    /// How fast the PC can send to this one; speedReady follows, or said when it couldn't be measured.
    Q_INVOKABLE void testConnection();
    Q_INVOKABLE void repairScreen();

    /// The PC's address and state, as last heard.
    void update();

signals:
    void changed();
    void continueReady();
    void weekReady(const QString& text);
    void trophiesReady(const QString& text);
    /// @param pcSignal the PC's own Wi-Fi signal, 0 to 100, or -1 when it's on a cable
    void speedReady(int mbps, int pcSignal);
    void said(const QString& text);

private:
    /// Runs the question off the main thread, then the answer's part on it, if this is still here.
    void ask(std::function<std::function<void(PcLink*)>(NvHTTP&)> question);
    static QString week(const QByteArray& answer);
    static QString trophies(const QByteArray& answer);

    QSharedPointer<NvComputer> m_Computer;
    bool m_Tuna = false;
    QString m_Playing;
    QString m_PlayingId;
    bool m_Checking = false;
    qint64 m_LastCheck = 0;
};
