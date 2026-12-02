import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Zuuned

// A newer Zuuned: the offer, the download, "restart to use it" and failures,
// all following UpdateService.state. Opens by itself when an update is
// offered and once per session when one is ready; Settings opens it too.
// It also carries the update notices (manual checks, "updated to …").
Popup {
    id: sheet
    objectName: "updateSheet"

    // Onboarding or the splash is up: hold everything until it is gone.
    property bool blocked: false
    // Zuuned is using the Zune: never restart in the middle of that.
    property bool deviceBusy: false
    // Opens release pages and note links (tests replace it).
    property var openUrl: function(url) { Qt.openUrlExternally(url) }
    signal notification(string message)
    // UpdateService agreed to start the new version: close the window.
    signal restartRequested()

    readonly property string phase: UpdateService.state
    readonly property string mode: {
        switch (phase) {
        case "available": return "offer"
        case "downloading": case "verifying": return "progress"
        case "ready": return "ready"
        case "failed": return "failed"
        // A check that runs while an offer is open keeps the offer up.
        case "checking": return UpdateService.latestVersion !== "" ? "offer" : ""
        default: return ""
        }
    }
    property string lastMode: ""
    // The offer and the ready notice open by themselves once per version.
    property string offeredVersion: ""
    property string readyVersion: ""

    // One look after the service's changes have all landed (one change()
    // moves several properties; acknowledging inside a change handler would
    // loop).
    readonly property bool offerWanted: UpdateService.offerPending
    readonly property bool readyWanted: UpdateService.restartPending
    readonly property string updatedTo: UpdateService.justUpdatedTo
    readonly property string latest: UpdateService.latestVersion
    onOfferWantedChanged: Qt.callLater(consider)
    onLatestChanged: Qt.callLater(consider)
    onReadyWantedChanged: Qt.callLater(consider)
    onUpdatedToChanged: Qt.callLater(consider)
    onBlockedChanged: Qt.callLater(consider)
    Component.onCompleted: Qt.callLater(consider)

    function mb(bytes) { return (bytes / 1048576).toFixed(1) }
    // Markdown links take the application palette's link color, unreadable
    // on this background: web links (Markdown, <autolinks> and bare URLs)
    // become escaped anchors in the theme's pink instead.
    function notesMarkdown(markdown) {
        const escape = text => text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                                   .replace(/>/g, "&gt;").replace(/"/g, "&quot;")
        const anchor = (url, label) => '<a href="' + escape(url) + '" style="color:' + Theme.pink + '">'
                                       + escape(label) + "</a>"
        return markdown.replace(
            /\[([^\]\n]+)\]\((https?:\/\/[^\s()<>"]+)\)|<(https?:\/\/[^\s<>"]+)>|(https?:\/\/[^\s<>"()\[\]]+)/g,
            (all, label, url, autolink, bare) => {
                if (url) return anchor(url, label)
                if (autolink) return anchor(autolink, autolink)
                const trail = bare.match(/[.,;:!?']*$/)[0]
                const link = bare.slice(0, bare.length - trail.length)
                return anchor(link, link) + trail
            })
    }
    function versionName() { return "Zuuned " + UpdateService.latestVersion }

    // Settings asked for it, or a check the user started found something.
    function show() {
        if (mode === "" || opened) return
        if (mode === "offer") offeredVersion = UpdateService.latestVersion
        open()
    }
    function consider() {
        if (blocked) return
        const updated = UpdateService.justUpdatedTo
        if (updated !== "") {
            UpdateService.acknowledgeJustUpdated()
            notification("updated to zuuned " + updated)
        }
        if (opened || !UpdateService.supported) return
        if (UpdateService.restartPending && readyVersion !== UpdateService.latestVersion) {
            open()
        } else if (UpdateService.offerPending && offeredVersion !== UpdateService.latestVersion) {
            offeredVersion = UpdateService.latestVersion
            open()
        }
    }
    function noteReady() {
        if (opened && mode === "ready") readyVersion = UpdateService.latestVersion
    }
    onModeChanged: {
        if (mode !== "") lastMode = mode
        else if (opened) close()
        noteReady()
    }
    onOpened: {
        lastMode = mode
        noteReady()
    }
    // Closing an offer without an answer is "later".
    onClosed: if (lastMode === "offer" && UpdateService.offerPending) UpdateService.dismissOffer()

    Connections {
        target: UpdateService
        function onCheckFinished(manual) {
            if (!manual) return
            if (UpdateService.state === "upToDate")
                sheet.notification("zuuned is up to date")
            else if (UpdateService.state === "failed")
                sheet.notification(UpdateService.error || "couldn't check for updates")
            else if (UpdateService.state === "available" && !sheet.blocked)
                sheet.show()
        }
    }

    anchors.centerIn: Overlay.overlay
    width: Theme.updateSheetWidth
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: Theme.surfaceBg
        radius: Theme.radiusLg
        border.width: Theme.hairline
        border.color: Theme.glassBorder
    }

    // A quiet text action ("later", "close"), as in the quit guard.
    component SheetLink: Text {
        id: link
        signal activated()
        font.pixelSize: Theme.customizeBodySize
        color: linkArea.containsMouse && enabled ? Theme.textPrimary : Theme.textSecondary
        opacity: enabled ? 1 : Theme.disabledOpacity
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea {
            id: linkArea
            anchors.fill: parent
            anchors.margins: -Theme.spaceXs
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: link.activated()
        }
    }
    component SheetAction: DetailActionButton {
        Layout.fillWidth: false
        Layout.preferredWidth: Theme.updateActionWidth
        kind: "primary"
        opacity: enabled ? 1 : Theme.disabledOpacity
        Accessible.role: Accessible.Button
        Accessible.name: title
    }

    contentItem: ColumnLayout {
        spacing: Theme.spaceMd

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spaceLg
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            Text {
                objectName: "updateSheetHeading"
                text: sheet.mode === "progress" ? "UPDATING ZUUNED"
                    : sheet.mode === "ready" ? "UPDATE READY"
                    : sheet.mode === "failed" ? "UPDATE FAILED"
                    : "UPDATE AVAILABLE"
                font.pixelSize: Theme.customizeCaptionSize
                font.bold: true
                font.letterSpacing: 1.5
                color: sheet.mode === "failed" ? Theme.warning : Theme.pink
            }
            Item { Layout.fillWidth: true }
            SheetLink {
                objectName: "updateSheetClose"
                text: "✕"
                font.pixelSize: Theme.spokenBody
                Accessible.name: "Close"
                onActivated: sheet.close()
            }
        }

        // ── Offer ──
        ColumnLayout {
            visible: sheet.mode === "offer"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            spacing: Theme.spaceSm

            Text {
                objectName: "updateOfferTitle"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: sheet.versionName() + " is out"
                font.family: Theme.displayFamily
                font.pixelSize: Theme.customizeHeadingSize
                color: Theme.textPrimary
            }
            Text {
                objectName: "updateOfferDetail"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "You have " + UpdateService.currentVersion
                      + (UpdateService.downloadSize > 0
                         ? " · " + sheet.mb(UpdateService.downloadSize) + " MB download" : "")
                font.pixelSize: Theme.customizeBodySize
                font.weight: Font.Light
                color: Theme.textSecondary
            }
            // The release notes: Markdown without images or HTML, bounded.
            Rectangle {
                visible: UpdateService.releaseNotes !== ""
                Layout.fillWidth: true
                Layout.topMargin: Theme.spaceXs
                implicitHeight: Math.min(Theme.updateNotesHeight,
                                         notes.implicitHeight + Theme.spaceMd * 2)
                radius: Theme.radiusMd
                color: Theme.glassBg
                border.width: Theme.hairline
                border.color: Theme.glassBorder
                Flickable {
                    id: notesScroll
                    objectName: "updateNotesScroll"
                    anchors.fill: parent
                    anchors.margins: Theme.spaceMd
                    contentWidth: width
                    contentHeight: notes.implicitHeight
                    clip: true
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ZuneScrollBar {}
                    Text {
                        id: notes
                        objectName: "updateNotes"
                        width: notesScroll.width - Theme.spaceMd
                        text: sheet.notesMarkdown(UpdateService.releaseNotes)
                        textFormat: Text.MarkdownText
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.customizeBodySize
                        font.weight: Font.Light
                        color: Theme.textMid
                        // Web links only; anything else in the notes stays text.
                        onLinkActivated: link => {
                            if (/^https?:\/\//i.test(link)) sheet.openUrl(link)
                        }
                        HoverHandler {
                            cursorShape: notes.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                        }
                    }
                }
            }
            SpokenCheckBox {
                id: autoBox
                objectName: "updateAutoInstall"
                visible: UpdateService.canInstall && UpdateService.consent === "on"
                Layout.fillWidth: true
                leftPadding: 0
                text: "install updates automatically from now on"
                checked: UpdateService.autoInstall
                onToggled: {
                    UpdateService.autoInstall = checked
                    checked = Qt.binding(() => UpdateService.autoInstall)
                }
                contentItem: Text {
                    leftPadding: autoBox.indicator.width + autoBox.spacing
                    text: autoBox.text
                    font.pixelSize: Theme.customizeBodySize
                    font.weight: Font.Light
                    color: Theme.textSecondary
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.WordWrap
                }
            }
            Text {
                objectName: "updateInstallNote"
                visible: !UpdateService.canInstall && text !== ""
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: UpdateService.installNote
                font.pixelSize: Theme.customizeCaptionSize
                font.weight: Font.Light
                color: Theme.textDim
            }
        }

        // ── Downloading / verifying ──
        ColumnLayout {
            visible: sheet.mode === "progress"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            spacing: Theme.spaceSm

            Text {
                objectName: "updateProgressTitle"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: sheet.phase === "verifying" ? "checking the download…"
                                                  : "downloading " + sheet.versionName().toLowerCase() + "…"
                font.pixelSize: Theme.spokenBody
                color: Theme.textPrimary
            }
            Rectangle {
                objectName: "updateProgressBar"
                Layout.fillWidth: true
                implicitHeight: Theme.spaceXs
                radius: Theme.spaceXs / 2
                color: Theme.cardHover
                Rectangle {
                    height: parent.height
                    radius: parent.radius
                    width: parent.width * (sheet.phase === "verifying" ? 1
                           : Math.max(0, Math.min(1, UpdateService.progress)))
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: Theme.pink }
                        GradientStop { position: 1.0; color: Theme.activePink }
                    }
                    Behavior on width { NumberAnimation { duration: Theme.motionFast } }
                }
            }
            Text {
                objectName: "updateProgressText"
                Layout.fillWidth: true
                text: UpdateService.downloadSize > 0
                      ? sheet.mb(UpdateService.downloadedBytes) + " of " + sheet.mb(UpdateService.downloadSize) + " MB"
                      : sheet.mb(UpdateService.downloadedBytes) + " MB"
                font.pixelSize: Theme.customizeCaptionSize
                font.weight: Font.Light
                color: Theme.textDim
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "You can close this. Zuuned keeps working while it downloads."
                font.pixelSize: Theme.customizeCaptionSize
                font.weight: Font.Light
                color: Theme.textDim
            }
        }

        // ── Ready ──
        ColumnLayout {
            visible: sheet.mode === "ready"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            spacing: Theme.spaceSm

            Text {
                objectName: "updateReadyTitle"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: sheet.versionName() + " is ready — restart to use it"
                font.pixelSize: Theme.spokenBody
                color: Theme.textPrimary
            }
            Text {
                objectName: "updateRestartWait"
                visible: sheet.deviceBusy
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Zuuned is using the Zune. You can restart once it's done."
                font.pixelSize: Theme.customizeCaptionSize
                font.weight: Font.Light
                color: Theme.warning
            }
        }

        // ── Failed ──
        ColumnLayout {
            visible: sheet.mode === "failed"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            spacing: Theme.spaceSm

            Text {
                objectName: "updateError"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: UpdateService.error || "The update didn't work."
                font.pixelSize: Theme.customizeBodySize
                color: Theme.warning
            }
        }

        // ── Actions ──
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.spaceLg
            Layout.topMargin: Theme.spaceXs
            spacing: Theme.spaceMd

            SheetLink {
                objectName: "updateSkip"
                visible: sheet.mode === "offer"
                enabled: UpdateService.state === "available"
                text: "skip this version"
                onActivated: {
                    UpdateService.skipVersion()
                    sheet.close()
                }
            }
            Item { Layout.fillWidth: true }
            SheetLink {
                objectName: "updateLater"
                visible: sheet.mode === "offer" || sheet.mode === "ready"
                text: "later"
                onActivated: {
                    if (sheet.mode === "offer") UpdateService.dismissOffer()
                    sheet.close()
                }
            }
            SheetLink {
                objectName: "updateDismiss"
                visible: sheet.mode === "failed"
                text: "close"
                onActivated: sheet.close()
            }
            SheetAction {
                objectName: "updateInstall"
                visible: sheet.mode === "offer" && UpdateService.canInstall
                enabled: UpdateService.state === "available"
                title: "install"
                onClicked: UpdateService.install()
            }
            SheetAction {
                objectName: "updateDownloadPage"
                visible: sheet.mode === "offer" && !UpdateService.canInstall
                title: "download page ↗"
                onClicked: {
                    sheet.openUrl(UpdateService.releaseUrl)
                    sheet.close()
                }
            }
            SheetAction {
                objectName: "updateCancel"
                visible: sheet.mode === "progress"
                enabled: sheet.phase === "downloading"
                kind: "neutral"
                title: "cancel"
                onClicked: UpdateService.cancel()
            }
            SheetAction {
                objectName: "updateRestart"
                visible: sheet.mode === "ready"
                enabled: !sheet.deviceBusy
                title: "restart now"
                onClicked: {
                    if (!UpdateService.requestRestart()) return
                    sheet.close()
                    sheet.restartRequested()
                }
            }
            SheetAction {
                objectName: "updateRetry"
                visible: sheet.mode === "failed"
                title: "try again"
                onClicked: {
                    if (UpdateService.canInstall && UpdateService.latestVersion !== "") UpdateService.install()
                    else UpdateService.checkNow()
                }
            }
        }
    }
}
