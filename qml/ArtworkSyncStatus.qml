import QtQuick
import QtQuick.Layouts

// Live phase of ordinary music sync, not a separately queued artwork job.
ColumnLayout {
    id: root
    property var status: ({})
    readonly property string stage: status.stage || ""
    readonly property string artist: status.artist || ""
    readonly property int received: status.received || 0
    readonly property int total: status.total || 0
    readonly property string message: {
        switch (stage) {
        case "preparing": return "Preparing artist pictures"
        case "checking": return "Checking artist artwork"
        case "indexing": return "Updating the Zune's artist index"
        case "repairing": return "Giving artists new entries for their pictures"
        case "connecting": return "Connecting to HD artwork service"
        case "organizing": return "Organizing artist and albums"
        case "waiting": return "Waiting for the Zune to request artwork"
        case "receiving": return "Sending artist artwork"
        case "biography": return "Waiting for the Zune to receive the biography"
        case "finishing": return "Images received. Waiting for the Zune to finish"
        case "cancelling": return "Cancelling artwork sync safely"
        default: return ""
        }
    }
    visible: stage !== ""
    spacing: Theme.spaceXs

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spaceXs
        Rectangle {
            implicitWidth: Theme.spaceXs
            implicitHeight: Theme.spaceXs
            radius: width / 2
            color: Theme.pink
            SequentialAnimation on opacity {
                running: root.visible
                loops: Animation.Infinite
                NumberAnimation { to: Theme.disabledOpacity; duration: Theme.motionDramatic }
                NumberAnimation { to: 1; duration: Theme.motionDramatic }
            }
        }
        Text {
            Layout.fillWidth: true
            text: "artist artwork"
            font.pixelSize: Theme.customizeCaptionSize
            color: Theme.pink
        }
    }
    Text {
        objectName: "artworkArtist"
        Layout.fillWidth: true
        visible: root.artist !== ""
        text: root.artist
        font.pixelSize: Theme.customizeBodySize
        color: Theme.textPrimary
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }
    Text {
        objectName: "artworkStage"
        Layout.fillWidth: true
        text: root.message
        font.pixelSize: Theme.customizeCaptionSize
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }
    Text {
        objectName: "artworkCount"
        Layout.fillWidth: true
        visible: root.total > 0
        text: root.received + " of " + root.total + " images received"
        font.pixelSize: Theme.customizeCaptionSize
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }
}
