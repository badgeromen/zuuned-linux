import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Zuuned

// Asked when the window closes while Zuuned is using the Zune. Quitting
// mid-transfer cuts the file off on the wire, and a half-written song can
// crash the Zune when it plays, so closing waits for the device to be free.
Popup {
    id: sheet

    property bool syncing: false
    property bool waiting: false   // closes by itself once the Zune is free

    signal closeWhenIdle()
    signal keepOpen()

    width: 440
    modal: true
    padding: 0
    closePolicy: Popup.CloseOnEscape
    onClosed: if (!waiting) keepOpen()

    background: Rectangle {
        color: Theme.surfaceBg
        radius: Theme.radiusLg
        border.width: 1
        border.color: Theme.glassBorder
    }

    contentItem: ColumnLayout {
        spacing: Theme.spaceMd

        Text {
            Layout.topMargin: Theme.spaceLg
            Layout.leftMargin: Theme.spaceLg
            text: "ZUNE IN USE"
            font.pixelSize: 11
            font.bold: true
            font.letterSpacing: 1.5
            color: Theme.pink
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            wrapMode: Text.WordWrap
            font.pixelSize: 13
            color: Theme.textSecondary
            text: sheet.waiting
                  ? (sheet.syncing ? "Stopping the sync. Zuuned closes as soon as the current file is safe."
                                   : "Zuuned closes as soon as it is done with the Zune.")
                  : sheet.syncing
                    ? "A sync is still running. Closing now would cut off the file being sent, and a half-written song can crash the Zune when it plays."
                    : "Zuuned is still using the Zune. Closing now could cut that off."
        }

        RowLayout {
            Layout.margins: Theme.spaceLg
            Layout.topMargin: 0
            spacing: Theme.spaceMd
            Item { Layout.fillWidth: true }
            Text {
                visible: !sheet.waiting
                text: "keep open"
                font.pixelSize: 13
                color: Theme.textSecondary
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -6
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sheet.close()
                }
            }
            DetailActionButton {
                visible: !sheet.waiting
                Layout.preferredWidth: 180
                title: sheet.syncing ? "stop sync and close" : "close when done"
                kind: "primary"
                onClicked: sheet.closeWhenIdle()
            }
        }
    }
}
