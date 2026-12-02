import QtQuick
import QtTest
import Zuuned

// The production DevicePanel queue tab over the real queue models.
Item {
    id: host
    width: 260
    height: 720

    DevicePanel {
        id: panel
        anchors.fill: parent
        selectedPanelTab: "queue"
    }

    TestCase {
        name: "QueuePanel"
        when: windowShown

        function init() {
            SyncEngine.isSyncing = false
            SyncEngine.removedGroups = []
            SyncEngine.removedEntries = []
            panel.expandedQueueGroups = ({})
            queueFixture.clear()
            wait(20)
        }
        function list() {
            const view = findChild(panel, "queueList")
            verify(view)
            return view
        }
        // Delegates the list actually created (on screen plus its cache).
        function built(view) {
            let n = 0
            for (const child of view.contentItem.children)
                if (child.entryId !== undefined) n++
            return n
        }
        function firstRow(view) {
            for (const child of view.contentItem.children)
                if (child.entryId !== undefined && child.visible && child.y >= 0
                    && child.groupInfo && child.groupInfo.firstEntryId === child.entryId
                    && child.y < 400) return child
            return null
        }

        function test_5000SongsBuildOnlyTheVisibleRows() {
            queueFixture.fill(5000, 400)
            const view = list()
            tryCompare(view, "count", 400)
            wait(50)
            compare(panel.queueCount, 5000)
            verify(built(view) < 60, "built " + built(view) + " delegates for 5000 entries")
            view.positionViewAtEnd()
            wait(50)
            verify(built(view) < 60, "scrolling to the end keeps the delegate count bounded")
        }

        function test_headerClickExpandsAndCollapsesItsAlbum() {
            queueFixture.fill(26, 2)
            const view = list()
            tryCompare(view, "count", 2)
            wait(30)
            const area = findChild(view, "queueGroupArea")
            verify(area)
            mouseClick(area)
            tryCompare(view, "count", 14)
            mouseClick(area)
            tryCompare(view, "count", 2)
        }

        function test_inFlightRowShowsInsideACollapsedAlbum() {
            queueFixture.fill(26, 2)
            const view = list()
            tryCompare(view, "count", 2)
            queueFixture.setStatus(3, "syncing")
            tryCompare(view, "count", 3)
            queueFixture.setStatus(3, "verified")
            tryCompare(view, "count", 2)
            wait(20)
            const detail = findChild(view, "queueGroupDetail")
            verify(detail.text.indexOf("1/13 done") >= 0, detail.text)
        }

        function test_removeControlsReachTheEngine() {
            queueFixture.fill(26, 2)
            const view = list()
            tryCompare(view, "count", 2)
            wait(30)
            const button = findChild(view, "queueRemoveGroup")
            verify(button)
            SyncEngine.isSyncing = true
            mouseClick(button, 2, 2)
            compare(SyncEngine.removedGroups.length, 0)
            SyncEngine.isSyncing = false
            wait(20)
            mouseClick(button, 2, 2)
            compare(SyncEngine.removedGroups.length, 1)
            tryCompare(view, "count", 1)
            compare(panel.queueCount, 13)
        }

        function test_rowsKeepThePanelInsets() {
            queueFixture.fill(26, 2)
            const view = list()
            tryCompare(view, "count", 2)
            wait(30)
            const row = firstRow(view)
            verify(row)
            // The same insets as the tab's former column: list edge + spaceLg.
            compare(row.mapToItem(panel, 0, 0).x, view.mapToItem(panel, 0, 0).x + Theme.spaceLg)
            compare(row.width, view.width - Theme.spaceLg * 2)
            compare(view.mapToItem(panel, 0, 0).x, Theme.spaceMd)
        }

        function test_anEarlyStopExplainsTheRowsLeftQueued() {
            queueFixture.fill(26, 2)
            const view = list()
            tryCompare(view, "count", 2)
            const line = findChild(view.headerItem, "queueLastSync")
            verify(line)
            SyncEngine.lastSync = {when: Date.now() / 1000, tracks: 10, failed: 16}
            compare(line.visible, false)
            SyncEngine.lastSync = {when: Date.now() / 1000, tracks: 10, failed: 16,
                                   stoppedEarly: "the zune is full"}
            tryCompare(line, "visible", true)
            verify(line.text.indexOf("sending stopped: the zune is full") >= 0, line.text)
            verify(line.text.indexOf("16 left in the queue") >= 0, line.text)
            compare(line.color, Theme.warning)
            SyncEngine.lastSync = ({})
        }

        function test_emptyQueueSaysSo() {
            const view = list()
            compare(view.count, 0)
            compare(panel.queueCount, 0)
            const empty = findChild(view.headerItem, "queueEmptyNote")
            verify(empty && empty.visible)
            queueFixture.fill(3, 1)
            tryCompare(empty, "visible", false)
            compare(panel.queueCount, 3)
        }
    }
}
