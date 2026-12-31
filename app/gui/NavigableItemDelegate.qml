import QtQuick 2.0
import QtQuick.Controls 2.2

import Tuna 1.0

ItemDelegate {
    property GridView grid

    property bool framed: false

    // The first arrow key only shows where the keyboard is
    function beginHere()
    {
        if (grid.currentIndex >= 0) {
            return false
        }
        grid.currentIndex = 0
        return true
    }

    highlighted: grid.activeFocus && grid.currentItem === this

    background: Rectangle {
        radius: 14
        color: highlighted || hovered || down ? Tuna.deep : framed ? Tuna.surface : "transparent"
        border.width: highlighted ? 3 : hovered || framed ? 1 : 0
        border.color: highlighted ? Tuna.accent : Tuna.surfaceBorder
        Behavior on color { ColorAnimation { duration: 90 } }
    }

    Keys.onLeftPressed: {
        if (!beginHere()) grid.moveCurrentIndexLeft()
    }
    Keys.onRightPressed: {
        if (!beginHere()) grid.moveCurrentIndexRight()
    }
    Keys.onDownPressed: {
        if (!beginHere()) grid.moveCurrentIndexDown()
    }
    Keys.onUpPressed: {
        if (grid.currentIndex < 0) {
            grid.currentIndex = 0
        }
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
