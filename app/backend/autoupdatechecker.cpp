#include "autoupdatechecker.h"

#include <QNetworkReply>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTextStream>

#include <utility>

AutoUpdateChecker::AutoUpdateChecker(QObject *parent) :
    QObject(parent)
{
    m_Nam = new QNetworkAccessManager(this);

    // Never communicate over HTTP
    m_Nam->setStrictTransportSecurityEnabled(true);

    // Allow HTTP redirects
    m_Nam->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);

    connect(m_Nam, &QNetworkAccessManager::finished,
            this, &AutoUpdateChecker::handleUpdateCheckRequestFinished);

    QString currentVersion(VERSION_STR);
    qDebug() << "Current version:" << currentVersion;
    m_CurrentVersion = QVersionNumber::fromString(currentVersion);

    // Should at least have a 1.0-style version number
    Q_ASSERT(m_CurrentVersion.segmentCount() > 1);
}

void AutoUpdateChecker::start()
{
    if (!m_Nam) {
        Q_ASSERT(m_Nam);
        return;
    }

#if defined(Q_OS_WIN32) || defined(Q_OS_DARWIN) || defined(STEAM_LINK) || defined(APP_IMAGE) // Only run update checker on platforms without auto-update
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0) && QT_VERSION < QT_VERSION_CHECK(5, 15, 1) && !defined(QT_NO_BEARERMANAGEMENT)
    // HACK: Set network accessibility to work around QTBUG-80947 (introduced in Qt 5.14.0 and fixed in Qt 5.15.1)
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    m_Nam->setNetworkAccessible(QNetworkAccessManager::Accessible);
    QT_WARNING_POP
#endif

    // We'll get a callback when this is finished
    QUrl url("https://api.github.com/repos/bigtunafish9943/TunaReceive-Windows/releases/latest");
    QNetworkRequest request(url);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
#else
    request.setAttribute(QNetworkRequest::HTTP2AllowedAttribute, true);
#endif
    m_Nam->get(request);
#endif
}

void AutoUpdateChecker::handleUpdateCheckRequestFinished(QNetworkReply* reply)
{
    Q_ASSERT(reply->isFinished());

    // Delete the QNetworkAccessManager to free resources and
    // prevent the bearer plugin from polling in the background.
    m_Nam->deleteLater();
    m_Nam = nullptr;

    if (reply->error() == QNetworkReply::NoError) {
        QTextStream stream(reply);

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        stream.setEncoding(QStringConverter::Utf8);
#else
        stream.setCodec("UTF-8");
#endif

        // Read all data and queue the reply for deletion
        QString jsonString = stream.readAll();
        reply->deleteLater();

        QJsonParseError error;
        QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonString.toUtf8(), &error);
        if (jsonDoc.isNull()) {
            qWarning() << "Update manifest malformed:" << error.errorString();
            return;
        }

        const QJsonObject release = jsonDoc.object();
        const QString latestVersion = release["tag_name"].toString().remove('v');
        const QString page = release["html_url"].toString();
        // Only this project's own page is ever opened
        if (latestVersion.isEmpty() || !page.startsWith("https://github.com/bigtunafish9943/")) {
            qWarning() << "Update answer had no release in it";
            return;
        }
        if (QVersionNumber::compare(m_CurrentVersion.normalized(),
                                    QVersionNumber::fromString(latestVersion).normalized()) < 0) {
            qInfo() << "Update available:" << latestVersion;
            if (!QFile::exists(QDir::currentPath() + "/portable.dat")) {
                for (const QJsonValue& asset : release["assets"].toArray()) {
                    const QString url = asset["browser_download_url"].toString();
                    const QString digest = asset["digest"].toString();
                    if (url.startsWith("https://github.com/bigtunafish9943/TunaReceive-Windows/releases/download/") &&
                            url.endsWith("-setup.exe") && digest.startsWith("sha256:")) {
                        m_SetupUrl = url;
                        m_SetupSha256 = QByteArray::fromHex(digest.mid(7).toLatin1());
                    }
                }
            }
            emit onUpdateAvailable(latestVersion, page);
        }
    }
    else {
        qWarning() << "Update checking failed with error:" << reply->error();
        reply->deleteLater();
    }
}

void AutoUpdateChecker::install()
{
    if (m_SetupUrl.isEmpty() || m_Setup != nullptr) {
        return;
    }
    auto* nam = new QNetworkAccessManager(this);
    nam->setStrictTransportSecurityEnabled(true);
    // GitHub hands downloads on to its file servers
    nam->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    m_Setup = nam->get(QNetworkRequest(QUrl(m_SetupUrl)));
    connect(m_Setup, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        if (total > 0) {
            emit installProgress(int(got * 100 / total));
        }
    });
    connect(m_Setup, &QNetworkReply::finished, this, &AutoUpdateChecker::setupArrived);
}

void AutoUpdateChecker::cancelInstall()
{
    if (m_Setup != nullptr) {
        QNetworkReply* reply = m_Setup;
        m_Setup = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->manager()->deleteLater();
    }
}

void AutoUpdateChecker::setupArrived()
{
    QNetworkReply* reply = m_Setup;
    m_Setup = nullptr;
    reply->manager()->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        emit installFailed(tr("The new version couldn't be downloaded: %1").arg(reply->errorString()));
        return;
    }
    const QByteArray setup = reply->readAll();
    if (m_SetupSha256.size() != 32 || QCryptographicHash::hash(setup, QCryptographicHash::Sha256) != m_SetupSha256) {
        emit installFailed(tr("What was downloaded isn't what GitHub has on record, so it wasn't started. Try again later."));
        return;
    }
    const QString path = QDir::temp().filePath("TunaReceive-setup.exe");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(setup) != setup.size()) {
        emit installFailed(tr("The new version couldn't be saved. Is the disk full?"));
        return;
    }
    file.close();
    if (!QProcess::startDetached(path, {})) {
        emit installFailed(tr("Windows didn't start the setup program."));
        return;
    }
    emit installStarted();
}
