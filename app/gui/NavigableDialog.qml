import QtQuick 2.0
import QtQuick.Controls 2.5

Dialog {
    modal: true
    // Darker behind it, rather than Material's light haze
    Overlay.modal: Rectangle { color: "#A0000814" }
    anchors.centerIn: Overlay.overlay

    onClosed: {
        // We must force focus back to the last item. If we don't,
        // gamepad and keyboard navigation will break after a
        // dialog appears.
        stackView.forceActiveFocus()
    }
}
