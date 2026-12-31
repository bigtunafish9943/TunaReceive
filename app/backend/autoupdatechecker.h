#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QVersionNumber>

class AutoUpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit AutoUpdateChecker(QObject *parent = nullptr);

    Q_INVOKABLE void start();

    /// Whether the new version can be fetched and started from here. A portable copy gets the page instead.
    Q_INVOKABLE bool canInstall() const { return !m_SetupUrl.isEmpty(); }
    /// Fetches its setup program, checks it's the one GitHub has on record, and starts it.
    Q_INVOKABLE void install();
    Q_INVOKABLE void cancelInstall();

signals:
    void onUpdateAvailable(QString newVersion, QString url);
    void installProgress(int percent);
    void installStarted();
    void installFailed(QString text);

private slots:
    void handleUpdateCheckRequestFinished(QNetworkReply* reply);

private:
    void setupArrived();

    QString m_SetupUrl;
    QByteArray m_SetupSha256;
    QNetworkReply* m_Setup = nullptr;
    QVersionNumber m_CurrentVersion;
    QNetworkAccessManager* m_Nam;
};
