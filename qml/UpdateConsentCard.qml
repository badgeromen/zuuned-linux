import QtQuick
import QtQuick.Layouts
import Zuuned

// Asks once whether Zuuned may look for updates. Not modal: it waits in a
// corner until the user answers (or hides it for this session with ✕) and
// is asked again at the next start until they do. Builds without an update
// feed never ask. Nothing is checked before the answer is "on".
Rectangle {
    id: card
    objectName: "updateConsentCard"

    // Onboarding or the splash is up: wait, then give the app a moment.
    property bool blocked: false
    property int delay: Theme.updateCardDelay
    property bool hiddenForSession: false
    signal notification(string message)

    readonly property bool eligible: UpdateService.supported && UpdateService.consent === "ask"
                                     && !hiddenForSession
    readonly property bool shown: eligible && !blocked && waited.done

    function answer(value) {
        UpdateService.consent = value
        notification(value === "on" ? "zuuned will check for updates once a day"
                                    : "update checks off · you can turn them on in settings → health")
    }

    implicitWidth: Theme.updateCardWidth
    implicitHeight: column.implicitHeight + Theme.spaceLg * 2
    width: implicitWidth
    height: implicitHeight
    radius: Theme.radiusLg
    color: Theme.surfaceBg
    border.width: Theme.hairline
    border.color: Theme.borderLight
    opacity: shown ? 1 : 0
    visible: opacity > 0
    enabled: shown
    Behavior on opacity { NumberAnimation { duration: Theme.motionBase } }
    Accessible.role: Accessible.Dialog
    Accessible.name: "Check for updates?"

    // Counts from the moment nothing else is in the way.
    Timer {
        id: waited
        property bool done: false
        interval: card.delay
        running: card.eligible && !card.blocked && !done
        onTriggered: done = true
    }
    // Clicks on the card never fall through to the page under it.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.spaceLg
        spacing: Theme.spaceSm

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: "UPDATES"
                font.pixelSize: Theme.customizeCaptionSize
                font.bold: true
                font.letterSpacing: 1.5
                color: Theme.pink
            }
            Item { Layout.fillWidth: true }
            Text {
                objectName: "updateConsentHide"
                text: "✕"
                font.pixelSize: Theme.spokenBody
                color: hideArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                Accessible.role: Accessible.Button
                Accessible.name: "Ask me later"
                MouseArea {
                    id: hideArea
                    anchors.fill: parent
                    anchors.margins: -Theme.spaceXs
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.hiddenForSession = true
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: "Check for updates?"
            font.pixelSize: Theme.spokenBody
            color: Theme.textPrimary
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "Zuuned can ask GitHub once a day whether a newer version is out. It sends nothing "
                  + "about you or your library, and nothing is installed until you say so."
            font.pixelSize: Theme.customizeBodySize
            font.weight: Font.Light
            color: Theme.textSecondary
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "You can change this any time in Settings → Health."
            font.pixelSize: Theme.customizeCaptionSize
            font.weight: Font.Light
            color: Theme.textDim
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spaceXs
            spacing: Theme.spaceMd
            Item { Layout.fillWidth: true }
            Text {
                objectName: "updateConsentOff"
                text: "not now"
                font.pixelSize: Theme.customizeBodySize
                color: offArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                Accessible.role: Accessible.Button
                Accessible.name: text
                MouseArea {
                    id: offArea
                    anchors.fill: parent
                    anchors.margins: -Theme.spaceXs
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.answer("off")
                }
            }
            DetailActionButton {
                objectName: "updateConsentOn"
                Layout.fillWidth: false
                Layout.preferredWidth: Theme.updateActionWidth
                title: "check for updates"
                kind: "primary"
                Accessible.role: Accessible.Button
                Accessible.name: title
                onClicked: card.answer("on")
            }
        }
    }
}
