import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Zuuned

// Artists on the Zune HD without the pictures Zuuned has for them. The HD
// only asks for an artist's pictures when its artist entry is new, so each
// ticked artist gets a new entry at the next sync and its albums and songs
// move to it. The review only reads the Zune; nothing changes until a sync.
Popup {
    id: sheet

    // lower artist -> ticked; starts from the review's own suggestion
    property var ticks: ({})
    readonly property var rows: SyncEngine.hdRepairReview
    readonly property string reviewState: SyncEngine.hdRepairReviewState
    readonly property int tickedCount: {
        let n = 0
        for (const row of rows) if (row.planned && ticks[row.artist.toLowerCase()]) ++n
        return n
    }
    signal saved(int count, string error)

    onRowsChanged: {
        const next = {}
        for (const row of rows) next[row.artist.toLowerCase()] = !!row.selected
        ticks = next
    }
    function toggle(artist) {
        const next = Object.assign({}, ticks)
        next[artist.toLowerCase()] = !next[artist.toLowerCase()]
        ticks = next
    }
    function reasonText(reason) {
        return reason === "changed" ? "pictures changed in zuuned since the zune took them"
             : reason === "unconfirmed" ? "the zune may show older pictures for this artist"
             : "no pictures on the zune"
    }

    width: 520
    height: Math.min(600, contentCol.implicitHeight + Theme.spaceLg * 2)
    modal: true
    padding: 0
    closePolicy: Popup.CloseOnEscape
    onClosed: SyncEngine.closeHdArtistRepairReview()

    background: Rectangle {
        color: Theme.surfaceBg
        radius: Theme.radiusLg
        border.width: 1
        border.color: Theme.glassBorder
    }

    contentItem: ColumnLayout {
        id: contentCol
        spacing: Theme.spaceMd

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spaceLg
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            Text {
                text: "ARTIST PICTURES ON THE ZUNE HD"
                font.pixelSize: 11
                font.bold: true
                font.letterSpacing: 1.5
                color: Theme.pink
            }
            Item { Layout.fillWidth: true }
            Text {
                text: "✕"
                font.pixelSize: 14
                color: Theme.textSecondary
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -6
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sheet.close()
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            wrapMode: Text.WordWrap
            font.pixelSize: 12
            font.weight: Font.Light
            color: Theme.textSecondary
            text: "The Zune asks for an artist's pictures only when its artist entry is new. For each artist "
                  + "you tick, the next sync makes a new entry with the pictures and moves the artist's albums "
                  + "and songs to it. Nothing is deleted or sent again, and the Zune drops the old entry the "
                  + "next time it connects. Anything stored on the old entry itself, such as older pictures, "
                  + "goes with it."
        }

        Text {
            visible: sheet.reviewState === "reading"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            text: "reading the zune… (only reading: nothing changes)"
            font.pixelSize: 12
            color: Theme.textPrimary
        }

        Text {
            visible: sheet.reviewState === "error"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            wrapMode: Text.WordWrap
            text: SyncEngine.hdRepairReviewError
            font.pixelSize: 12
            color: Theme.orange
        }

        Text {
            visible: sheet.reviewState === "ready" && sheet.rows.length === 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            wrapMode: Text.WordWrap
            text: "Every artist on this zune that zuuned has pictures for already has them."
            font.pixelSize: 12
            color: Theme.textSecondary
        }

        ListView {
            id: list
            visible: sheet.reviewState === "ready" && sheet.rows.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spaceLg
            Layout.rightMargin: Theme.spaceLg
            implicitHeight: Math.min(contentHeight, 320)
            clip: true
            model: sheet.rows
            delegate: RowLayout {
                width: list.width
                spacing: Theme.spaceSm
                opacity: modelData.planned ? 1 : 0.6
                SpokenCheckBox {
                    enabled: modelData.planned
                    checked: modelData.planned && !!sheet.ticks[modelData.artist.toLowerCase()]
                    Accessible.name: "Give " + modelData.artist + " its pictures"
                    onClicked: sheet.toggle(modelData.artist)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Text {
                        Layout.fillWidth: true
                        text: modelData.artist
                        elide: Text.ElideRight
                        font.pixelSize: 13
                        color: Theme.textPrimary
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: modelData.planned
                              ? modelData.songs + (modelData.songs === 1 ? " song" : " songs") + " · "
                                + modelData.albums + (modelData.albums === 1 ? " album" : " albums")
                                + " move to the new entry · " + sheet.reasonText(modelData.reason)
                              : "can't be repaired now: " + modelData.message
                        font.pixelSize: 11
                        font.weight: Font.Light
                        color: modelData.planned ? Theme.textDim : Theme.orange
                    }
                }
            }
        }

        RowLayout {
            Layout.margins: Theme.spaceLg
            Layout.topMargin: 0
            spacing: Theme.spaceMd
            Item { Layout.fillWidth: true }
            Text {
                text: "cancel"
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
                visible: sheet.reviewState === "ready" && sheet.rows.length > 0
                Layout.preferredWidth: 220
                title: sheet.tickedCount === 0 ? "tick artists to repair"
                       : "repair " + sheet.tickedCount + (sheet.tickedCount === 1 ? " artist" : " artists") + " at next sync"
                kind: sheet.tickedCount > 0 ? "primary" : "neutral"
                onClicked: {
                    if (sheet.tickedCount === 0) return
                    const chosen = []
                    for (const row of sheet.rows)
                        if (row.planned && sheet.ticks[row.artist.toLowerCase()]) chosen.push(row.artist)
                    const result = SyncEngine.confirmHdArtistRepairs(chosen)
                    sheet.saved(result.saved || 0, result.error || "")
                    sheet.close()
                }
            }
        }
    }
}
