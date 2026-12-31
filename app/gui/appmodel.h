#pragma once

#include "backend/boxartmanager.h"
#include "backend/computermanager.h"
#include "streaming/session.h"
#include "tuna/pclink.h"

#include <QAbstractListModel>
#include <QVector>

class AppModel : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(PcLink* pc READ pc CONSTANT)

    enum Roles
    {
        NameRole = Qt::UserRole,
        RunningRole,
        BoxArtRole,
        HiddenRole,
        AppIdRole,
        DirectLaunchRole,
        AppCollectorGameRole,
    };

public:
    explicit AppModel(QObject *parent = nullptr);

    PcLink* pc() { return m_Pc; }

    // Must be called before any QAbstractListModel functions
    Q_INVOKABLE void initialize(ComputerManager* computerManager, QString computerUuid, bool showHiddenGames);

    Q_INVOKABLE Session* createSessionForApp(int appId);

    /// The PC's desktop, as a stream; its id is 0 when the PC doesn't offer one.
    /// @param ownScreen on a screen of its own, whatever Settings says
    Q_INVOKABLE Session* createDesktopSession(bool ownScreen = false);
    Q_INVOKABLE int getDesktopAppId();
    Q_INVOKABLE QString getDesktopAppName();

    Q_INVOKABLE int getDirectLaunchAppIndex();

    Q_INVOKABLE int getRunningAppId();

    Q_INVOKABLE QString getRunningAppName();

    Q_INVOKABLE void quitRunningApp();

    Q_INVOKABLE void setAppHidden(int appIndex, bool hidden);

    Q_INVOKABLE void setAppDirectLaunch(int appIndex, bool directLaunch);

    QVariant data(const QModelIndex &index, int role) const override;

    int rowCount(const QModelIndex &parent) const override;

    virtual QHash<int, QByteArray> roleNames() const override;

private slots:
    void handleComputerStateChanged(QSharedPointer<NvComputer> computer);

    void handleBoxArtLoaded(QSharedPointer<NvComputer> computer, NvApp app, QUrl image);

signals:
    void computerLost();

private:
    void updateAppList(QVector<NvApp> newList);

    QVector<NvApp> getVisibleApps(const QVector<NvApp>& appList);

    bool isAppCurrentlyVisible(const NvApp& app);

    QSharedPointer<NvComputer> m_Computer;
    BoxArtManager m_BoxArtManager;
    ComputerManager* m_ComputerManager;
    PcLink* m_Pc;
    QVector<NvApp> m_VisibleApps, m_AllApps;
    int m_CurrentGameId;
    bool m_ShowHiddenGames;
};
