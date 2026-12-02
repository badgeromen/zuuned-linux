import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Zuuned

// Settings → Health → Updates: the version you have, whether Zuuned looks
// for new ones (and installs them), a manual check and where an update is
// at. The offer itself lives in UpdateSheet; sheetRequested opens it.
ColumnLayout {
    id: root
    objectName: "updateSettings"
    spacing: Theme.spaceMd

    signal sheetRequested()
    // Opens the release page (tests replace it).
    property var openUrl: function(url) { Qt.openUrlExternally(url) }

    readonly property string phase: UpdateService.state
    readonly property bool busy: phase === "checking" || phase === "downloading" || phase === "verifying"
    readonly property bool checksOn: UpdateService.consent === "on"
    // Something the sheet can show: an offer, a download, "restart".
    readonly property bool sheetUseful: phase === "available" || phase === "ready"
                                        || phase === "downloading" || phase === "verifying"
    // Not an AppImage Zuuned may replace: the update is a download link.
    readonly property bool linkOnly: phase === "available" && !UpdateService.canInstall
                                     && UpdateService.releaseUrl !== ""

    function mb(bytes) { return (bytes / 1048576).toFixed(1) }
    function checkedLabel(when) {
        if (!when || isNaN(when.getTime())) return "never checked"
        const time = when.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (when.toDateString() === new Date().toDateString()) return "last checked today at " + time
        return "last checked " + when.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + " at " + time
    }
    function statusText() {
        const latest = "zuuned " + UpdateService.latestVersion
        switch (phase) {
        case "checking": return "checking…"
        case "upToDate": return "you're up to date"
        case "available": return latest + " is available"
        case "downloading":
            return "downloading " + latest + " · " + (UpdateService.downloadSize > 0
                ? mb(UpdateService.downloadedBytes) + " of " + mb(UpdateService.downloadSize) + " MB"
                : mb(UpdateService.downloadedBytes) + " MB")
        case "verifying": return "checking the download…"
        case "ready": return latest + " is ready · restart to use it"
        case "failed": return UpdateService.error || "the last check didn't work"
        default: return ""
        }
    }

    // Settings' toggle (SettingsPage's Sw) as a real button: keyboard and
    // screen readers can use it.
    component UpdateSwitch: AbstractButton {
        id: sw
        property bool on: false
        implicitWidth: Theme.switchWidth
        implicitHeight: Theme.switchHeight
        opacity: enabled ? 1 : Theme.disabledOpacity
        Accessible.role: Accessible.CheckBox
        Accessible.checkable: true
        Accessible.checked: on
        background: Rectangle {
            radius: height / 2
            color: sw.on ? Qt.alpha(Theme.pink, 0.35) : Theme.cardHover
            border.width: Theme.hairline
            border.color: sw.visualFocus ? Theme.focusRing
                          : sw.on ? Qt.alpha(Theme.pink, 0.5) : Theme.glassBorder
            Behavior on color { ColorAnimation { duration: Theme.motionFast } }
            Rectangle {
                width: Theme.switchKnob
                height: Theme.switchKnob
                radius: width / 2
                anchors.verticalCenter: parent.verticalCenter
                x: sw.on ? parent.width - width - Theme.switchInset : Theme.switchInset
                color: Theme.switchKnobColor
                Behavior on x { NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutQuad } }
            }
        }
        HoverHandler { cursorShape: sw.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
    // Settings' GlassButton look, as a real button.
    component UpdateButton: Button {
        id: button
        property bool primary: false
        padding: Theme.spaceSm
        leftPadding: Theme.spaceMd
        rightPadding: Theme.spaceMd
        font.pixelSize: Theme.customizeBodySize
        font.weight: Font.Light
        opacity: enabled ? 1 : Theme.disabledOpacity
        Accessible.name: text
        contentItem: Text {
            text: button.text
            font: button.font
            color: Theme.textPrimary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: Theme.radiusMd
            color: button.primary ? Qt.alpha(Theme.pink, button.hovered && button.enabled ? 0.22 : 0.14)
                 : button.hovered && button.enabled ? Theme.cardHover : Theme.glassBg
            border.width: Theme.hairline
            border.color: button.visualFocus ? Theme.focusRing
                          : button.primary ? Qt.alpha(Theme.pink, 0.55) : Theme.glassBorder
        }
        HoverHandler { cursorShape: button.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
    // A label and its caption, left of a control.
    component SettingLabel: ColumnLayout {
        id: setting
        property string label: ""
        property string caption: ""
        property color labelColor: Theme.textPrimary
        property color captionColor: Theme.textDim
        Layout.fillWidth: true
        spacing: Theme.spaceXxxs
        Text {
            Layout.fillWidth: true
            text: setting.label
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.spokenBody
            font.weight: Font.Light
            color: setting.labelColor
        }
        Text {
            Layout.fillWidth: true
            visible: setting.caption !== ""
            text: setting.caption
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.customizeCaptionSize
            font.weight: Font.Light
            color: setting.captionColor
        }
    }

    Text {
        objectName: "updateCurrentVersion"
        Layout.fillWidth: true
        text: "You have Zuuned " + (UpdateService.currentVersion || "(development build)") + "."
        font.pixelSize: Theme.customizeBodySize
        font.weight: Font.Light
        color: Theme.textSecondary
    }

    Text {
        objectName: "updateUnsupported"
        visible: !UpdateService.supported
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: "This build doesn't update itself. Official downloads from GitHub do."
        font.pixelSize: Theme.customizeCaptionSize
        font.weight: Font.Light
        color: Theme.textDim
    }

    ColumnLayout {
        visible: UpdateService.supported
        Layout.fillWidth: true
        spacing: Theme.spaceMd

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spaceMd
            SettingLabel {
                label: "Check for updates automatically"
                caption: "once a day zuuned asks GitHub whether a newer version is out. nothing about you or your library is sent."
            }
            UpdateSwitch {
                objectName: "updateChecksSwitch"
                Layout.alignment: Qt.AlignVCenter
                on: root.checksOn
                Accessible.name: "Check for updates automatically"
                onClicked: UpdateService.consent = root.checksOn ? "off" : "on"
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spaceMd
            SettingLabel {
                objectName: "updateInstallLabel"
                label: "Install updates automatically"
                caption: !UpdateService.canInstall ? UpdateService.installNote
                       : root.checksOn ? "new versions download and install by themselves and start when you restart zuuned."
                                       : "turn on automatic checks first."
                captionColor: UpdateService.canInstall ? Theme.textDim : Theme.warning
            }
            UpdateSwitch {
                objectName: "updateInstallSwitch"
                Layout.alignment: Qt.AlignVCenter
                enabled: root.checksOn && UpdateService.canInstall
                on: enabled && UpdateService.autoInstall
                Accessible.name: "Install updates automatically"
                onClicked: UpdateService.autoInstall = !UpdateService.autoInstall
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: Theme.hairline
            color: Theme.separator
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spaceMd
            SettingLabel {
                objectName: "updateStatus"
                readonly property string status: root.statusText()
                readonly property string checked: root.checkedLabel(UpdateService.lastChecked)
                label: status || checked
                caption: status ? checked : ""
                labelColor: root.phase === "failed" ? Theme.warning : Theme.textPrimary
            }
            UpdateButton {
                objectName: "updateCheckNow"
                Layout.alignment: Qt.AlignVCenter
                text: root.phase === "checking" ? "checking…" : "check now"
                enabled: !root.busy
                onClicked: UpdateService.checkNow()
            }
        }

        Rectangle {
            objectName: "updateSettingsProgress"
            visible: root.phase === "downloading" || root.phase === "verifying"
            Layout.fillWidth: true
            implicitHeight: Theme.spaceXs
            radius: Theme.spaceXs / 2
            color: Theme.cardHover
            Rectangle {
                height: parent.height
                radius: parent.radius
                width: parent.width * (root.phase === "verifying" ? 1
                       : Math.max(0, Math.min(1, UpdateService.progress)))
                color: Theme.pink
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.spaceSm
            visible: root.sheetUseful || root.linkOnly
            UpdateButton {
                objectName: "updateOpenSheet"
                visible: root.sheetUseful
                primary: root.phase === "available" || root.phase === "ready"
                text: root.phase === "ready" ? "restart to update…"
                    : root.phase === "available" ? "what's new…" : "show progress…"
                onClicked: root.sheetRequested()
            }
            UpdateButton {
                objectName: "updateSettingsDownloadPage"
                visible: root.linkOnly
                text: "download page ↗"
                onClicked: root.openUrl(UpdateService.releaseUrl)
            }
        }
    }
}
