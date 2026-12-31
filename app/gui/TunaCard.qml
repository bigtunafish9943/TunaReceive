import QtQuick 2.9
import QtQuick.Controls 2.2

import Tuna 1.0

// A wide button with a title and a line under it
Button {
    id: card
    property string title
    property string note
    property string picture

    height: 88
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    background: Rectangle {
        radius: 16
        color: card.down || card.hovered || card.activeFocus ? Tuna.deep : Tuna.surface
        border.width: card.activeFocus ? 3 : 1
        border.color: card.activeFocus ? Tuna.accent : Tuna.surfaceBorder
    }

    contentItem: Row {
        leftPadding: 14
        spacing: 18

        Image {
            id: cardPicture
            anchors.verticalCenter: parent.verticalCenter
            source: card.picture
            sourceSize { width: 48; height: 48 }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - cardPicture.width - 46
            spacing: 2
            Label {
                width: parent.width
                text: card.title
                font.pointSize: 16
                font.weight: Font.DemiBold
                elide: Label.ElideRight
            }
            Label {
                width: parent.width
                text: card.note
                font.pointSize: 11
                color: Tuna.textSecondary
                elide: Label.ElideRight
            }
        }
    }
}
