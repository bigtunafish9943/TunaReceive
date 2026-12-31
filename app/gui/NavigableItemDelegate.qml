import QtQuick 2.0
import QtQuick.Controls 2.2

import Tuna 1.0

ItemDelegate {
    property GridView grid

    property bool framed: false
    highlighted: grid.activeFocus && grid.currentItem === this

    background: Rectangle {
        radius: 14
        color: highlighted || hovered || down ? Tuna.deep : framed ? Tuna.surface : "transparent"
        border.width: highlighted ? 3 : hovered || framed ? 1 : 0
        border.color: highlighted ? Tuna.accent : Tuna.surfaceBorder
        Behavior on color { ColorAnimation { duration: 90 } }
    }

    Keys.onLeftPressed: {
        grid.moveCurrentIndexLeft()
    }
    Keys.onRightPressed: {
        grid.moveCurrentIndexRight()
    }
    Keys.onDownPressed: {
        grid.moveCurrentIndexDown()
    }
    Keys.onUpPressed: {
        grid.moveCurrentIndexUp()

        // If we've reached the top of the grid, move focus to the toolbar
        if (grid.currentItem === this && grid.upFromTop) {
            grid.upFromTop()
        }
        else if (grid.currentItem === this) {
            nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocus)
        }
    }
    Keys.onReturnPressed: {
        clicked()
    }
    Keys.onEnterPressed: {
        clicked()
    }
}
