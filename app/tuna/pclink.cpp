#include "pclink.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QPointer>
#include <QReadLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrlQuery>

#include <map>
#include <stdexcept>

#define CHECK_EVERY_MS 10000
#define MAX_TRIES 3
#define MAX_LOG_BYTES (1024 * 1024)

QString tunaLogFile();

namespace {

// A file that keeps failing is left alone after a few tries, until TunaReceive restarts
QMutex s_FilesLock;
std::map<QString, int> s_FileFailures;

QByteArray get(NvHTTP& http, const QString& path, const QUrlQuery& query = QUrlQuery(),
               const QByteArray* body = nullptr, int timeoutMs = 10000)
{
    QUrl url(http.m_BaseUrlHttps);
    url.setPath("/" + path);
    url.setQuery(query);
    return http.openConnectionToByteArray(url, body, body ? QStringLiteral("text/plain; charset=utf-8") : QString(),
                                          timeoutMs, NvHTTP::NVLL_NONE);
}

QJsonObject getJson(NvHTTP& http, const QString& path, const QUrlQuery& query = QUrlQuery(), const QByteArray* body = nullptr)
{
    return QJsonDocument::fromJson(get(http, path, query, body)).object();
}

bool isNotThere(const std::exception& e)
{
    const auto* reply = dynamic_cast<const QtNetworkReplyException*>(&e);
    return reply != nullptr && reply->getError() == QNetworkReply::ContentNotFoundError;
}

/// The name a file gets here: its own, without anything that could lead out of the folder, and
/// never over one that's already there.
QString placeFor(const QDir& folder, const QString& offered)
{
    QString name = QString(offered).replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f<>:\"/\\\\|?*]")), QStringLiteral("_")).trimmed();
    while (name.endsWith('.')) {
        name.chop(1);
    }
    static const QRegularExpression reserved(QStringLiteral("^(con|prn|aux|nul|com\\d|lpt\\d)(\\.|$)"), QRegularExpression::CaseInsensitiveOption);
    if (name.isEmpty() || reserved.match(name).hasMatch()) {
        name.prepend('_');
    }
    name = name.right(180);
    const QFileInfo info(name);
    const QString suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
    const QString base = suffix.isEmpty() ? name : name.left(name.size() - suffix.size());
    QString path = folder.filePath(name);
    for (int i = 2; QFile::exists(path); i++) {
        path = folder.filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(suffix));
    }
    return path;
}

/// Fetches whatever the PC has sent this device. Returns what to say about it, or nothing.
QString receiveFiles(NvHTTP& http, const QString& pc)
{
    const QJsonArray files = getJson(http, "tuna/files")["files"].toArray();
    QStringList arrived;
    QString problem;
    const QDir folder(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    for (const QJsonValue& value : files) {
        const QString id = value["id"].toString();
        const QString name = value["name"].toString("file");
        const QString key = pc + "/" + id;
        int tries;
        {
            QMutexLocker lock(&s_FilesLock);
            tries = s_FileFailures[key];
        }
        if (id.isEmpty() || tries >= MAX_TRIES) {
            continue;
        }

        const QString path = placeFor(folder, name);
        const QString partly = path + ".part";
        bool ok = false;
        try {
            folder.mkpath(".");
            QFile out(partly);
            if (!out.open(QIODevice::WriteOnly)) {
                throw std::runtime_error("Downloads can't be written to");
            }
            QUrl url(http.m_BaseUrlHttps);
            url.setPath("/tuna/file");
            QUrlQuery query;
            query.addQueryItem("id", id);
            url.setQuery(query);
            http.openConnectionToDevice(url, &out);
            ok = out.flush() && (!value["size"].isDouble() || out.size() == value["size"].toInteger());
            out.close();
            ok = ok && QFile::rename(partly, path);
            if (ok) {
                arrived.append(QFileInfo(path).fileName());
                QUrlQuery done;
                done.addQueryItem("id", id);
                get(http, "tuna/file/done", done);
            }
        } catch (const std::exception& e) {
            qWarning() << "Receiving" << name << ":" << e.what();
        }
        if (!ok) {
            QFile::remove(partly);
            QMutexLocker lock(&s_FilesLock);
            s_FileFailures[key] = tries + 1;
            problem = tries + 1 >= MAX_TRIES
                    ? PcLink::tr("%1 didn't arrive after several tries. Send it again from TunaStream on the PC.").arg(name)
                    : PcLink::tr("%1 didn't arrive. TunaReceive will try again in a moment.").arg(name);
        }
    }
    if (!arrived.isEmpty()) {
        return PcLink::tr("From the PC, in Downloads: %1").arg(arrived.join(", "));
    }
    return problem;
}

QString playTime(qint64 seconds)
{
    const qint64 minutes = qRound64(seconds / 60.0);
    return minutes < 60 ? PcLink::tr("%1 min").arg(minutes) : PcLink::tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

const std::map<QString, const char*>& milestoneNames()
{
    static const std::map<QString, const char*> names = {
        {"first_stream", QT_TRANSLATE_NOOP("PcLink", "First stream")},
        {"first_4k", QT_TRANSLATE_NOOP("PcLink", "First 4K stream")},
        {"marathon", QT_TRANSLATE_NOOP("PcLink", "A three-hour session")},
        {"smooth_10", QT_TRANSLATE_NOOP("PcLink", "Ten streams in a row without lost video")},
        {"smooth_hour", QT_TRANSLATE_NOOP("PcLink", "An hour without lost video")},
        {"full_rate_4k", QT_TRANSLATE_NOOP("PcLink", "Half an hour of 4K at full frame rate")},
        {"game_night", QT_TRANSLATE_NOOP("PcLink", "Game night: three or more playing at once")},
        {"phone_player", QT_TRANSLATE_NOOP("PcLink", "A friend joined with a phone")},
        {"night_owl", QT_TRANSLATE_NOOP("PcLink", "Night owl: still playing after 1 a.m.")},
        {"early_bird", QT_TRANSLATE_NOOP("PcLink", "Early bird: a game before 7 a.m.")},
        {"streak_3", QT_TRANSLATE_NOOP("PcLink", "Three days in a row")},
        {"streak_7", QT_TRANSLATE_NOOP("PcLink", "A whole week in a row")},
        {"variety_5", QT_TRANSLATE_NOOP("PcLink", "Five different games")},
        {"variety_10", QT_TRANSLATE_NOOP("PcLink", "Ten different games")},
    };
    return names;
}

QString milestone(const QString& id)
{
    if (id.startsWith("hours_")) {
        const QString hours = id.mid(6);
        return hours == "1" ? PcLink::tr("First hour played") : PcLink::tr("%1 hours played").arg(hours);
    }
    if (id.startsWith("streams_")) {
        return PcLink::tr("%1 streams").arg(id.mid(8));
    }
    const auto& names = milestoneNames();
    const auto it = names.find(id);
    return it != names.end() ? PcLink::tr(it->second) : id;
}

}

void PcLink::setComputer(const QSharedPointer<NvComputer>& computer)
{
    m_Computer = computer;
    update();
}

void PcLink::update()
{
    if (!m_Computer) {
        return;
    }
    bool tuna;
    {
        QReadLocker lock(&m_Computer->lock);
        tuna = !m_Computer->tunaTheme.isEmpty() && m_Computer->pairState == NvComputer::PS_PAIRED &&
                m_Computer->state == NvComputer::CS_ONLINE;
    }
    if (tuna != m_Tuna) {
        m_Tuna = tuna;
        if (!tuna) {
            m_Playing.clear();
        }
        emit changed();
    }
}

void PcLink::ask(std::function<std::function<void(PcLink*)>(NvHTTP&)> question)
{
    if (!m_Tuna) {
        return;
    }
    QPointer<PcLink> self(this);
    QThreadPool::globalInstance()->start([self, computer = m_Computer, question]() {
        NvHTTP http(computer.data());
        const std::function<void(PcLink*)> answer = question(http);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, answer]() {
            if (self && answer) {
                answer(self);
            }
        }, Qt::QueuedConnection);
    });
}

void PcLink::check()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_Tuna || m_Checking || now - m_LastCheck < CHECK_EVERY_MS) {
        return;
    }
    m_Checking = true;
    m_LastCheck = now;
    const QString pc = m_Computer->uuid;
    ask([pc](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString playing, id, news;
        try {
            const QJsonObject desk = getJson(http, "tuna/desk");
            if (desk["playing"].toBool()) {
                playing = desk["name"].toString();
                id = desk["id"].toString();
            }
        } catch (const std::exception&) {
            // An older TunaStream, or it's busy: nothing to offer
        }
        try {
            news = receiveFiles(http, pc);
        } catch (const std::exception&) {
        }
        return [playing, id, news](PcLink* self) {
            self->m_Checking = false;
            self->m_PlayingId = id;
            if (playing != self->m_Playing) {
                self->m_Playing = playing;
                emit self->changed();
            }
            if (!news.isEmpty()) {
                emit self->said(news);
            }
        };
    });
}

void PcLink::continueHere()
{
    const QString id = m_PlayingId;
    ask([id](NvHTTP& http) -> std::function<void(PcLink*)> {
        bool ok = false;
        try {
            QUrlQuery query;
            query.addQueryItem("id", id);
            ok = getJson(http, "tuna/desk/continue", query)["ok"].toBool();
        } catch (const std::exception& e) {
            qWarning() << "Continue here:" << e.what();
        }
        return [ok](PcLink* self) {
            if (ok) {
                emit self->continueReady();
            }
            else {
                emit self->said(tr("The PC couldn't hand the game over. It may have closed, or TunaStream there needs an update."));
            }
        };
    });
}

void PcLink::sleep()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString text = tr("The PC didn't go to sleep.");
        try {
            const QJsonObject out = getJson(http, "tuna/sleep");
            const QString error = out["reason"].toString();
            if (out["sleeping"].toBool()) {
                text = tr("The PC is going to sleep.");
            }
            else if (error == QLatin1String("not allowed")) {
                text = tr("This device isn't allowed to start games on this PC, so it can't put it to sleep either. Change that under Devices in TunaStream.");
            }
            else if (!error.isEmpty()) {
                text = tr("Someone else is streaming from this PC, so it stays awake.");
            }
        } catch (const std::exception& e) {
            if (isNotThere(e)) {
                text = tr("Update TunaStream on the PC to put it to sleep from here.");
            }
        }
        return [text](PcLink* self) { emit self->said(text); };
    });
}

void PcLink::askWeek()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString text;
        try {
            QUrlQuery query;
            query.addQueryItem("tz", QString::number(QDateTime::currentDateTime().offsetFromUtc() / 60));
            text = week(get(http, "tuna/recap", query));
        } catch (const std::exception& e) {
            text = isNotThere(e) ? tr("Your week needs a newer TunaStream on the PC.")
                                 : tr("Your week couldn't be fetched. Check the PC is on and try again.");
        }
        return [text](PcLink* self) { emit self->weekReady(text); };
    });
}

QString PcLink::week(const QByteArray& answer)
{
    const QJsonObject r = QJsonDocument::fromJson(answer).object();
    QString text;
    const qint64 total = r["seconds"].toInteger();
    if (total <= 0) {
        text = tr("Nothing played in the last seven days.");
    }
    else {
        text = tr("%1 played, in %2 streams.").arg(playTime(total)).arg(r["streams"].toInt());
        const QJsonArray top = r["topApps"].toArray();
        if (!top.isEmpty()) {
            text += "\n\n" + tr("Most played");
            for (int i = 0; i < top.size() && i < 5; i++) {
                const QString name = top[i]["app"].toString();
                text += QStringLiteral("\n%1. %2: %3").arg(i + 1).arg(name.isEmpty() ? tr("Desktop") : name,
                                                                     playTime(top[i]["seconds"].toInteger()));
            }
        }
        const int smooth = r["smoothPercent"].toInt(-1);
        if (smooth >= 0) {
            text += "\n\n" + tr("%1% of the minutes played were smooth.").arg(smooth);
        }
    }
    for (const QJsonValue& m : r["fpsReminders"].toArray()) {
        text += "\n\n" + tr("To fix: %1 ran at %2 fps last time, below %3. In the game, turn off V-Sync and turn on DLSS or FSR or frame generation.")
                .arg(m["app"].toString()).arg(qRound(m["fps"].toDouble())).arg(m["targetFps"].toInt(60));
    }
    QString recent;
    const qint64 weekAgo = QDateTime::currentSecsSinceEpoch() - 7 * 86400;
    for (const QJsonValue& m : r["milestones"].toArray()) {
        if (m["at"].toInteger() >= weekAgo) {
            recent += QStringLiteral("\n• ") + milestone(m["id"].toString());
        }
    }
    if (!recent.isEmpty()) {
        text += "\n\n" + tr("Milestones this week") + recent;
    }
    return text;
}

void PcLink::askTrophies()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString text;
        try {
            text = trophies(get(http, "tuna/recap"));
        } catch (const std::exception& e) {
            text = isNotThere(e) ? tr("Trophies need a newer TunaStream on the PC.")
                                 : tr("Your trophies couldn't be fetched. Check the PC is on and try again.");
        }
        return [text](PcLink* self) { emit self->trophiesReady(text); };
    });
}

QString PcLink::trophies(const QByteArray& answer)
{
    const QJsonArray earned = QJsonDocument::fromJson(answer).object()["milestones"].toArray();
    QString have, missing;
    QStringList ids;
    for (const QJsonValue& m : earned) {
        const QString id = m["id"].toString();
        ids.append(id);
        have += QStringLiteral("\n• %1  (%2)").arg(milestone(id),
                QLocale().toString(QDateTime::fromSecsSinceEpoch(m["at"].toInteger()).date(), QLocale::ShortFormat));
    }
    static const char* const all[] = {
        "first_stream", "first_4k", "hours_1", "hours_10", "hours_25", "hours_50", "hours_100", "hours_250",
        "hours_500", "hours_1000", "streams_10", "streams_50", "streams_100", "streams_500", "marathon",
        "smooth_hour", "smooth_10", "full_rate_4k", "game_night", "phone_player", "night_owl", "early_bird",
        "streak_3", "streak_7", "variety_5", "variety_10",
    };
    int toGet = 0;
    for (const char* id : all) {
        if (!ids.contains(QLatin1String(id))) {
            // The next few; all of them would be a very long list
            if (++toGet <= 6) {
                missing += QStringLiteral("\n• ") + milestone(QString::fromLatin1(id));
            }
        }
    }
    if (toGet > 6) {
        missing += QStringLiteral("\n") + tr("and %1 more").arg(toGet - 6);
    }
    QString text = have.isEmpty() ? tr("None yet. The first comes with your first stream.") : tr("Earned") + have;
    if (!missing.isEmpty()) {
        text += "\n\n" + tr("Still to earn") + missing;
    }
    return text;
}

void PcLink::sendLog()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString text = tr("The log couldn't be sent.");
        try {
            QFile file(tunaLogFile());
            if (file.open(QIODevice::ReadOnly)) {
                file.seek(qMax<qint64>(0, file.size() - MAX_LOG_BYTES));
                const QByteArray log = file.readAll();
                if (getJson(http, "tuna/log", QUrlQuery(), &log)["saved"].toBool()) {
                    text = tr("Sent. It's on TunaStream's Troubleshooting page, under Logs from TVs.");
                }
            }
            else {
                text = tr("There's no log to send.");
            }
        } catch (const std::exception& e) {
            if (isNotThere(e)) {
                text = tr("Sending logs needs a newer TunaStream on the PC.");
            }
        }
        return [text](PcLink* self) { emit self->said(text); };
    });
}

void PcLink::testConnection()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString problem = tr("TunaReceive couldn't reach the PC. Check that it's on and TunaStream is running, then try again.");
        try {
            const auto fetch = [&http](int bytes) {
                QUrlQuery query;
                query.addQueryItem("bytes", QString::number(bytes));
                return get(http, "tuna/speedtest", query, nullptr, 40000).size();
            };
            // The first gets the connection going, and isn't counted
            fetch(4 * 1024 * 1024);
            QElapsedTimer timer;
            timer.start();
            const qint64 bytes = fetch(32 * 1024 * 1024);
            const int mbps = int(bytes * 8 / 1000 / qMax<qint64>(1, timer.elapsed()));
            int signal = -1;
            try {
                const QJsonObject link = getJson(http, "tuna/network");
                if (link["known"].toBool() && link["wifi"].toBool()) {
                    signal = qMax(0, link["signal"].toInt());
                }
            } catch (const std::exception&) {
                // An older TunaStream, or one that can't tell
            }
            if (mbps > 0) {
                return [mbps, signal](PcLink* self) { emit self->speedReady(mbps, signal); };
            }
        } catch (const std::exception& e) {
            const auto* reply = dynamic_cast<const QtNetworkReplyException*>(&e);
            if (isNotThere(e)) {
                problem = tr("The PC needs a newer TunaStream for this test.");
            }
            else if (reply != nullptr && reply->getError() == QNetworkReply::ServiceUnavailableError) {
                problem = tr("A stream is running on the PC. End it, then try again.");
            }
        }
        return [problem](PcLink* self) { emit self->said(problem); };
    });
}

void PcLink::repairScreen()
{
    ask([](NvHTTP& http) -> std::function<void(PcLink*)> {
        QString text = tr("The repair couldn't be started.");
        try {
            const QJsonObject out = getJson(http, "tuna/vdisplay/repair");
            if (out["started"].toBool()) {
                text = tr("The PC is setting its virtual screen up again. Give it a minute, then start a game.");
            }
            else if (!out["error"].toString().isEmpty()) {
                text = out["error"].toString();
            }
        } catch (const std::exception& e) {
            if (isNotThere(e)) {
                text = tr("This needs a newer TunaStream on the PC.");
            }
        }
        return [text](PcLink* self) { emit self->said(text); };
    });
}
