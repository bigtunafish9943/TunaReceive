import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Controls.Material 2.2

import AppModel 1.0
import ComputerManager 1.0
import SdlGamepadKeyNavigation 1.0
import StreamingPreferences 1.0
import Tuna 1.0

CenteredGridView {
    property string computerUuid
    property AppModel appModel : createModel()
    property bool showHiddenGames
    property bool showGames

    id: appGrid

    // The count makes it look again when the PC's list changes
    property bool hasDesktop: count >= 0 && appModel.getDesktopAppId() !== 0
    focus: true
    activeFocusOnTab: true
    topMargin: 20
    bottomMargin: 5
    cellWidth: 230; cellHeight: 297;

    // The PC's desktop in one press, the game being played there now, and what else a TunaStream PC offers
    header: Item {
        // From the games up, and back down to them
        function focusLast()
        {
            if (pcTools.visible) {
                pcTools.children[0].forceActiveFocus(Qt.TabFocus)
            }
            else {
                desktopButton.forceActiveFocus(Qt.TabFocus)
            }
        }
        function downFromCards()
        {
            if (pcTools.visible) {
                pcTools.children[0].forceActiveFocus(Qt.TabFocus)
            }
            else {
                focusGames()
            }
        }

        width: appGrid.width - appGrid.leftMargin - appGrid.rightMargin
        height: cards.height > 0 ? cards.height + (pcTools.visible ? pcTools.height : 0) + 14 : 0

        Row {
            id: cards
            property int shown: (desktopButton.visible ? 1 : 0) + (continueButton.visible ? 1 : 0)
            property int cardWidth: Math.min(520, (parent.width - 20 - spacing) / Math.max(1, shown))
            anchors.horizontalCenter: parent.horizontalCenter
            height: shown > 0 ? 88 : 0
            spacing: 16

            TunaCard {
                id: desktopButton
                visible: appGrid.hasDesktop
                width: cards.cardWidth
                title: qsTr("Stream my desktop")
                note: Tuna.desktopOwnScreen ? qsTr("On a screen of its own, sized for this PC") : qsTr("What's on the PC's own screen now")
                picture: "qrc:/res/desktop_windows-48px.svg"
                onClicked: streamDesktop(false)
                Keys.onRightPressed: if (continueButton.visible) continueButton.forceActiveFocus(Qt.TabFocus)
                Keys.onDownPressed: downFromCards()
                Keys.onUpPressed: desktopButton.nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocus)
            }

            TunaCard {
                id: continueButton
                visible: appModel.pc.playing !== "" && appGrid.hasDesktop && appModel.getRunningAppId() === 0
                width: cards.cardWidth
                title: qsTr("Continue %1").arg(appModel.pc.playing)
                note: qsTr("It's being played at the PC. It moves here without restarting.")
                picture: "qrc:/res/play_arrow_FILL1_wght700_GRAD200_opsz48.svg"
                onClicked: appModel.pc.continueHere()
                Keys.onLeftPressed: desktopButton.forceActiveFocus(Qt.TabFocus)
                Keys.onDownPressed: downFromCards()
                Keys.onUpPressed: desktopButton.nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocus)
            }
        }

        Row {
            id: pcTools
            visible: appModel.pc.tuna
            anchors.top: cards.bottom
            anchors.topMargin: 4
            anchors.horizontalCenter: parent.horizontalCenter

            Repeater {
                model: [qsTr("Your week"), qsTr("Test the connection"), qsTr("Put the PC to sleep"), qsTr("More")]
                Button {
                    id: tool
                    flat: true
                    text: modelData
                    font.capitalization: Font.MixedCase
                    background: Rectangle {
                        radius: 10
                        color: tool.down || tool.hovered || tool.activeFocus ? Tuna.deep : "transparent"
                        border.width: tool.activeFocus ? 2 : 0
                        border.color: Tuna.accent
                    }
                    onClicked: {
                        if (index === 0) {
                            appModel.pc.askWeek()
                        }
                        else if (index === 1) {
                            testingDialog.open()
                            appModel.pc.testConnection()
                        }
                        else if (index === 2) {
                            sleepDialog.open()
                        }
                        else {
                            moreMenu.initiator = this
                            moreMenu.popup(this, 0, height)
                        }
                    }
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocus)
                    Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocus)
                    Keys.onUpPressed: (desktopButton.visible ? desktopButton : pcTools.children[0].nextItemInFocusChain(false)).forceActiveFocus(Qt.TabFocus)
                    Keys.onDownPressed: focusGames()
                }
            }
        }
    }

    function focusGames()
    {
        appGrid.forceActiveFocus(Qt.TabFocus)
        if (appGrid.currentIndex < 0) {
            appGrid.currentIndex = 0
        }
    }

    upFromTop: hasDesktop || appModel.pc.tuna ? function() {
        currentIndex = -1
        headerItem.focusLast()
    } : null

    Timer {
        interval: 11000
        repeat: true
        triggeredOnStart: true
        running: appGrid.StackView.status === StackView.Active && appModel.pc.tuna
        onTriggered: appModel.pc.check()
    }

    Connections {
        target: appModel.pc
        function onContinueReady() { streamDesktop(true) }
        function onWeekReady(text) {
            pcDialog.text = text
            pcDialog.title = qsTr("Your last seven days")
            pcDialog.open()
        }
        function onTrophiesReady(text) {
            pcDialog.text = text
            pcDialog.title = qsTr("Trophies")
            pcDialog.open()
        }
        function onSpeedReady(mbps, pcSignal) {
            if (!testingDialog.visible) {
                return
            }
            testingDialog.close()

            // Leaves room for the Wi-Fi to dip, and no higher than this size and frame rate can make good use of
            var ceiling = 2 * StreamingPreferences.getDefaultBitrate(StreamingPreferences.width, StreamingPreferences.height,
                                                                     StreamingPreferences.fps, StreamingPreferences.enableYUV444) / 1000
            var fits = Math.max(5, Math.min(ceiling, Math.round(mbps * 0.4)))
            var now = Math.round(StreamingPreferences.bitrateKbps / 1000)
            var text = qsTr("The PC can send %1 Mbps to this one.").arg(mbps) + " "
            if (Math.abs(fits - now) <= 1) {
                pcDialog.title = qsTr("Connection test")
                pcDialog.text = text + qsTr("Your bitrate of %1 Mbps already fits it.").arg(now) + wifiNote(pcSignal)
                pcDialog.open()
                return
            }
            speedDialog.fits = fits
            speedDialog.text = text + (fits < now
                    ? qsTr("A bitrate of %1 Mbps (you have %2) leaves room for the connection to dip without the stream stuttering.").arg(fits).arg(now)
                    : qsTr("There's room for a sharper picture: %1 Mbps instead of %2.").arg(fits).arg(now)) + wifiNote(pcSignal) +
                    "\n\n" + qsTr("Use %1 Mbps?").arg(fits)
            speedDialog.open()
        }
        function wifiNote(pcSignal) {
            return pcSignal < 0 ? "" : "\n\n" + qsTr("The PC is on Wi-Fi itself (signal %1%), so every frame crosses the air twice. A network cable from the PC to the router would help more than any setting here.").arg(pcSignal)
        }
        function onSaid(text) {
            testingDialog.close()
            // Not over a stream that has begun in the meantime
            if (appGrid.StackView.status === StackView.Active) {
                pcDialog.title = ""
                pcDialog.text = text
                pcDialog.open()
            }
        }
    }

    NavigableMessageDialog {
        id: pcDialog
        standardButtons: Dialog.Ok
        imageSrc: "qrc:/res/fish.png"
    }

    NavigableMessageDialog {
        id: testingDialog
        text: qsTr("Measuring how fast the PC can send to this one. This takes a few seconds.")
        showSpinner: true
        standardButtons: Dialog.Cancel
    }

    NavigableMessageDialog {
        id: speedDialog
        property int fits
        title: qsTr("Connection test")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: {
            StreamingPreferences.autoAdjustBitrate = false
            StreamingPreferences.bitrateKbps = fits * 1000
            StreamingPreferences.save()
        }
    }

    NavigableMenu {
        id: moreMenu
        NavigableMenuItem {
            text: qsTr("Trophies")
            onTriggered: appModel.pc.askTrophies()
        }
        NavigableMenuItem {
            text: qsTr("Repair the PC's virtual screen")
            onTriggered: repairDialog.open()
        }
        NavigableMenuItem {
            text: qsTr("Send a log to the PC")
            onTriggered: appModel.pc.sendLog()
        }
    }

    NavigableMessageDialog {
        id: repairDialog
        text: qsTr("Set up the PC's virtual screen again? For when games start on the PC's own screen, or won't start at all. The PC's screens may flicker.")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: appModel.pc.repairScreen()
    }

    NavigableMessageDialog {
        id: sleepDialog
        text: qsTr("Put the PC to sleep? A game left running is kept as it is, and choosing the PC here wakes it again.")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: appModel.pc.sleep()
    }

    function streamDesktop(ownScreen)
    {
        if (appGrid.StackView.status !== StackView.Active) {
            return
        }

        var desktopId = appModel.getDesktopAppId()
        var runningId = appModel.getRunningAppId()
        if (runningId !== 0 && runningId !== desktopId) {
            quitAppDialog.appName = appModel.getRunningAppName()
            quitAppDialog.segueToStream = true
            quitAppDialog.nextAppName = appModel.getDesktopAppName()
            quitAppDialog.nextAppId = desktopId
            quitAppDialog.open()
            return
        }

        var component = Qt.createComponent("StreamSegue.qml")
        stackView.push(component, {
                           "appName": appModel.getDesktopAppName(),
                           "session": appModel.createDesktopSession(ownScreen),
                           "isResume": runningId === desktopId
                       })
    }

    Shortcut {
        sequence: "Ctrl+D"
        enabled: appGrid.StackView.status === StackView.Active && appGrid.hasDesktop
        onActivated: streamDesktop(false)
    }

    function computerLost()
    {
        // Go back to the PC view on PC loss
        stackView.pop()
    }

    Component.onCompleted: {
        // Don't show any highlighted item until interacting with them.
        // We do this here instead of onActivated to avoid losing the user's
        // selection when backing out of a different page of the app.
        currentIndex = -1
    }

    StackView.onActivated: {
        appModel.computerLost.connect(computerLost)

        // Highlight the first item if a gamepad is connected
        if (currentIndex === -1 && SdlGamepadKeyNavigation.getConnectedGamepads() > 0) {
            currentIndex = 0
        }

        if (!showGames && !showHiddenGames) {
            // Check if there's a direct launch app
            var directLaunchAppIndex = model.getDirectLaunchAppIndex();
            if (directLaunchAppIndex >= 0) {
                // Start the direct launch app if nothing else is running
                currentIndex = directLaunchAppIndex
                currentItem.launchOrResumeSelectedApp(false)

                // Set showGames so we will not loop when the stream ends
                showGames = true
            }
        }
    }

    StackView.onDeactivating: {
        appModel.computerLost.disconnect(computerLost)
    }

    function createModel()
    {
        var model = Qt.createQmlObject('import AppModel 1.0; AppModel {}', appGrid, '')
        model.initialize(ComputerManager, computerUuid, showHiddenGames)
        return model
    }

    model: appModel

    delegate: NavigableItemDelegate {
        width: 220; height: 287;
        grid: appGrid

        property alias appContextMenu: appContextMenuLoader.item
        property alias appNameText: appNameTextLoader.item

        // Dim the app if it's hidden
        opacity: model.hidden ? 0.4 : 1.0

        Image {
            // Nearly all of Nvidia's official box art does not match the dimensions of placeholder
            // images, however the one known exception is Overcooked. Therefore, we only execute
            // the GFE placeholder image size checks for app collector apps (manually added GFE
            // apps and non-Nvidia hosts like Sunshine), since officially supported GFE games
            // always have box art. Our own no_app_image.png fallback is always a placeholder.
            property bool isPlaceholder:
                (sourceSize.width === 200 && sourceSize.height === 266) || // Our no_app_image.png
                (model.appCollectorGame &&
                 ((sourceSize.width === 130 && sourceSize.height === 180) || // GFE 2.0 placeholder image
                  (sourceSize.width === 628 && sourceSize.height === 888)))  // GFE 3.0 placeholder image

            id: appIcon
            anchors.horizontalCenter: parent.horizontalCenter
            y: 10
            source: model.boxart

            onSourceSizeChanged: {
                width = 200
                height = 267
            }

            // Display a tooltip with the full name if it's truncated
            ToolTip.text: model.name
            ToolTip.delay: 1000
            ToolTip.timeout: 5000
            ToolTip.visible: (parent.hovered || parent.highlighted) && (!appNameText || appNameText.truncated)
        }

        Loader {
            active: model.running
            asynchronous: true
            anchors.fill: appIcon

            sourceComponent: Item {
                RoundButton {
                    // Don't steal focus from the toolbar buttons
                    focusPolicy: Qt.NoFocus

                    anchors.horizontalCenterOffset: appIcon.isPlaceholder ? -47 : 0
                    anchors.verticalCenterOffset: appIcon.isPlaceholder ? -75 : -60
                    anchors.centerIn: parent
                    implicitWidth: 85
                    implicitHeight: 85

                    icon.source: "qrc:/res/play_arrow_FILL1_wght700_GRAD200_opsz48.svg"
                    icon.width: 75
                    icon.height: 75

                    onClicked: {
                        launchOrResumeSelectedApp(true)
                    }

                    ToolTip.text: qsTr("Resume Game")
                    ToolTip.delay: 1000
                    ToolTip.timeout: 3000
                    ToolTip.visible: hovered

                    Material.background: "#D0808080"
                }

                RoundButton {
                    // Don't steal focus from the toolbar buttons
                    focusPolicy: Qt.NoFocus

                    anchors.horizontalCenterOffset: appIcon.isPlaceholder ? 47 : 0
                    anchors.verticalCenterOffset: appIcon.isPlaceholder ? -75 : 60
                    anchors.centerIn: parent
                    implicitWidth: 85
                    implicitHeight: 85

                    icon.source: "qrc:/res/stop_FILL1_wght700_GRAD200_opsz48.svg"
                    icon.width: 75
                    icon.height: 75

                    onClicked: {
                        doQuitGame()
                    }

                    ToolTip.text: qsTr("Quit Game")
                    ToolTip.delay: 1000
                    ToolTip.timeout: 3000
                    ToolTip.visible: hovered

                    Material.background: "#D0808080"
                }
            }
        }

        Loader {
            id: appNameTextLoader
            active: appIcon.isPlaceholder

            // This loader is not asynchronous to avoid noticeable differences
            // in the time in which the text loads for each game.

            width: appIcon.width
            height: model.running ? 175 : appIcon.height

            anchors.left: appIcon.left
            anchors.right: appIcon.right
            anchors.bottom: appIcon.bottom

            sourceComponent: Label {
                id: appNameText
                text: model.name
                textFormat: Text.PlainText
                font.pointSize: 22
                leftPadding: 20
                rightPadding: 20
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                elide: Text.ElideRight
            }
        }

        function launchOrResumeSelectedApp(quitExistingApp)
        {
            if (appGrid.StackView.status !== StackView.Active) {
                return
            }

            var runningId = appModel.getRunningAppId()
            if (runningId !== 0 && runningId !== model.appid) {
                if (quitExistingApp) {
                    quitAppDialog.appName = appModel.getRunningAppName()
                    quitAppDialog.segueToStream = true
                    quitAppDialog.nextAppName = model.name
                    quitAppDialog.nextAppId = model.appid
                    quitAppDialog.open()
                }

                return
            }

            var component = Qt.createComponent("StreamSegue.qml")
            stackView.push(component, {
                               "appName": model.name,
                               "session": appModel.createSessionForApp(model.appid),
                               "isResume": runningId === model.appid
                           })
        }

        onClicked: {
            // Only allow clicking on the box art for non-running games.
            // For running games, buttons will appear to resume or quit which
            // will handle starting the game and clicks on the box art will
            // be ignored.
            if (!model.running) {
                launchOrResumeSelectedApp(true)
            }
        }

        onPressAndHold: {
            // popup() ensures the menu appears under the mouse cursor
            if (appContextMenu.popup) {
                appContextMenu.popup()
            }
            else {
                // Qt 5.9 doesn't have popup()
                appContextMenu.open()
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton;
            onClicked: {
                parent.pressAndHold()
            }
        }

        Keys.onReturnPressed: {
            // Open the app context menu if activated via the gamepad or keyboard
            // for running games. If the game isn't running, the above onClicked
            // method will handle the launch.
            if (model.running) {
                // This will be keyboard/gamepad driven so use
                // open() instead of popup()
                appContextMenu.open()
            }
        }

        Keys.onEnterPressed: {
            // Open the app context menu if activated via the gamepad or keyboard
            // for running games. If the game isn't running, the above onClicked
            // method will handle the launch.
            if (model.running) {
                // This will be keyboard/gamepad driven so use
                // open() instead of popup()
                appContextMenu.open()
            }
        }

        Keys.onMenuPressed: {
            // This will be keyboard/gamepad driven so use open() instead of popup()
            appContextMenu.open()
        }

        function doQuitGame() {
            if (appGrid.StackView.status !== StackView.Active) {
                return
            }

            quitAppDialog.appName = appModel.getRunningAppName()
            quitAppDialog.segueToStream = false
            quitAppDialog.open()
        }

        Loader {
            id: appContextMenuLoader
            asynchronous: true
            sourceComponent: NavigableMenu {
                id: appContextMenu
                initiator: appContextMenuLoader.parent
                NavigableMenuItem {
                    text: model.running ? qsTr("Resume Game") : qsTr("Launch Game")
                    onTriggered: launchOrResumeSelectedApp(true)
                }
                NavigableMenuItem {
                    text: qsTr("Quit Game")
                    onTriggered: doQuitGame()
                    visible: model.running
                }
                NavigableMenuItem {
                    checkable: true
                    checked: model.directLaunch
                    text: qsTr("Direct Launch")
                    onTriggered: appModel.setAppDirectLaunch(model.index, !model.directLaunch)
                    enabled: !model.hidden

                    ToolTip.text: qsTr("Launch this app immediately when the host is selected, bypassing the app selection grid.")
                    ToolTip.delay: 1000
                    ToolTip.timeout: 3000
                    ToolTip.visible: hovered
                }
                NavigableMenuItem {
                    checkable: true
                    checked: model.hidden
                    text: qsTr("Hide Game")
                    onTriggered: appModel.setAppHidden(model.index, !model.hidden)
                    enabled: model.hidden || (!model.running && !model.directLaunch)

                    ToolTip.text: qsTr("Hide this game from the app grid. To access hidden games, right-click on the host and choose %1.").arg(qsTr("View All Apps"))
                    ToolTip.delay: 1000
                    ToolTip.timeout: 5000
                    ToolTip.visible: hovered
                }
            }
        }
    }

    Row {
        anchors.centerIn: parent
        spacing: 5
        visible: appGrid.count === 0

        Label {
            text: qsTr("This computer doesn't seem to have any applications or some applications are hidden")
            font.pointSize: 20
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
    }

    NavigableMessageDialog {
        id: quitAppDialog
        property string appName : ""
        property bool segueToStream : false
        property string nextAppName: ""
        property int nextAppId: 0
        text:qsTr("Are you sure you want to quit %1? Any unsaved progress will be lost.").arg(appName)
        standardButtons: Dialog.Yes | Dialog.No

        function quitApp() {
            var component = Qt.createComponent("QuitSegue.qml")
            var params = {"appName": appName, "quitRunningAppFn": function() { appModel.quitRunningApp() }}
            if (segueToStream) {
                var nextSession = appModel.createSessionForApp(nextAppId)
                if (nextSession !== null) {
                    // Store the session and app name if we're going to stream after
                    // successfully quitting the old app.
                    params.nextAppName = nextAppName
                    params.nextSession = nextSession
                }
                else {
                    params.nextAppName = null
                    params.nextSession = null
                }
            }
            else {
                params.nextAppName = null
                params.nextSession = null
            }

            stackView.push(component, params)
        }

        onAccepted: quitApp()
    }

    ScrollBar.vertical: ScrollBar {}
}
