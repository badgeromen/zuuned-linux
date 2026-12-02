import QtQuick
import QtQuick.Layouts
import QtTest
import Zuuned

Item {
    id: host
    width: 360
    height: 500
    property var removedEntries: []
    property var removedGroups: []
    property int toggles: 0

    Component {
        id: rowFactory
        QueueEntryView {
            width: 188 // the queue inside a 220px panel with 16px side insets
            entryId: "episode-1"
            type: "video"
            title: "A Long Adventure Time Episode Name"
            artist: ""
            albumartist: ""
            album: ""
            filepath: ""
            status: "pending"
            statusNote: ""
            progress: 0
            posterPath: ""
            series: "Adventure Time"
            groupKey: "season-10"
            groupInfo: ({kind:"series", title:"Adventure Time", subtitle:"Season 10",
                         count:12, doneCount:0, failedCount:0, firstEntryId:"episode-1"})
            onToggleRequested: key => { host.toggles++; expanded = !expanded }
            onRemoveEntryRequested: id => host.removedEntries = host.removedEntries.concat([id])
            onRemoveGroupRequested: key => host.removedGroups = host.removedGroups.concat([key])
        }
    }
    Component {
        id: modelFactory
        ColumnLayout {
            width: 188
            Repeater {
                model: ListModel {
                    ListElement {
                        entryId: "real-role-entry"
                        type: "track"
                        title: "Song"
                        artist: "Singer"
                        albumartist: "Singer"
                        album: "Album"
                        filepath: ""
                        status: "pending"
                        statusNote: ""
                        progress: 0
                        posterPath: ""
                        series: ""
                        groupKey: "album-1"
                    }
                }
                delegate: QueueEntryView { objectName: "modelDelegate" }
            }
        }
    }

    TestCase {
        name: "QueueActions"
        when: windowShown
        function init() {
            host.removedEntries = []
            host.removedGroups = []
            host.toggles = 0
            mouseMove(host, 330, 450)
        }
        function create(properties) {
            const entry = createTemporaryObject(rowFactory, host, properties || {})
            verify(entry)
            wait(30)
            return entry
        }
        function test_collapsedGroupHasPersistentWideTargetAndStableLabels() {
            const entry = create()
            const button = findChild(entry, "queueRemoveGroup")
            const title = findChild(entry, "queueGroupTitle")
            const detail = findChild(entry, "queueGroupDetail")
            verify(button.visible)
            compare(button.width, 32)
            compare(button.height, 32)
            const titleWidth = title.width
            const titleX = title.x
            compare(detail.text, "Season 10 · 12 episodes")
            verify(detail.width > 65, "Season remains readable in a 220px panel")
            mouseMove(button, 2, 2)
            compare(title.width, titleWidth)
            compare(title.x, titleX)
            mouseClick(button, 2, 2)
            compare(host.removedGroups.length, 1)
            compare(host.removedGroups[0], "season-10")
            compare(host.removedEntries.length, 0)
            compare(host.toggles, 0)
            mouseMove(host, 330, 450)
            compare(button.visible, true)
            compare(title.width, titleWidth)
        }
        function test_artistCompletionStaysVisibleInCollapsedAndExpandedQueue() {
            const entry = create({type:"track", status:"artist-pending", statusNote:"Finishing artist sync",
                groupInfo:({kind:"album", title:"Album", subtitle:"Artist", count:8,
                    doneCount:0, failedCount:0, artistPendingCount:8, firstEntryId:"episode-1"})})
            const detail = findChild(entry, "queueGroupDetail")
            verify(detail.text.indexOf("finishing artist sync") >= 0)
            entry.expanded = true
            const note = findChild(entry, "queueEntryStatusNote")
            verify(note.visible)
            compare(note.text, "Finishing artist sync")
            entry.status = "artwork-warning"
            entry.statusNote = "Music sent; artwork incomplete"
            entry.groupInfo = {kind:"album", title:"Album", subtitle:"Artist", count:8,
                doneCount:0, failedCount:0, artworkWarningCount:8, firstEntryId:"episode-1"}
            verify(detail.text.indexOf("artwork incomplete") >= 0)
            verify(note.visible)
            compare(note.text, "Music sent; artwork incomplete")
        }
        function test_unsentRowsAfterAnEarlyStopAreNotFailures() {
            const entry = create({type:"track", status:"failed", statusNote:"not sent: the zune is full",
                groupInfo:({kind:"album", title:"Album", subtitle:"Artist", count:8,
                    doneCount:2, failedCount:6, notSentCount:6, firstEntryId:"episode-1"})})
            const detail = findChild(entry, "queueGroupDetail")
            compare(detail.text, "Artist · 6 not sent / 8")
            compare(detail.color, Theme.warning)
            entry.expanded = true
            const note = findChild(entry, "queueEntryStatusNote")
            verify(note.visible)
            compare(note.text, "not sent: the zune is full")
            compare(note.color, Theme.warning)
            entry.groupInfo = {kind:"album", title:"Album", subtitle:"Artist", count:8,
                doneCount:2, failedCount:6, notSentCount:5, firstEntryId:"episode-1"}
            compare(detail.text, "Artist · 1 failed / 8")
            compare(detail.color, Theme.pink)
            entry.statusNote = "Device refused the file"
            compare(note.color, Theme.activePink)
        }
        function test_expandedGroupRemovesIndividualAndGroupIndependently() {
            const entry = create()
            const header = findChild(entry, "queueGroupArea")
            mouseClick(header, 55, header.height / 2)
            compare(entry.expanded, true)
            compare(host.toggles, 1)
            wait(30)
            const button = findChild(entry, "queueRemoveEntry")
            verify(button)
            compare(button.width, 32)
            mouseMove(button, 30, 30)
            mouseClick(button, 30, 30)
            compare(host.removedEntries.length, 1)
            compare(host.removedEntries[0], "episode-1")
            compare(host.removedGroups.length, 0)
            const group = findChild(entry, "queueRemoveGroup")
            mouseClick(group, 16, 16)
            compare(host.removedGroups.length, 1)
            compare(host.toggles, 1)
        }
        function test_singleEntryHasPersistentTargetWithoutHeader() {
            const entry = create({groupInfo:null})
            compare(findChild(entry, "queueGroupHeader"), null)
            const button = findChild(entry, "queueRemoveEntry")
            verify(button.visible)
            const title = findChild(entry, "queueEntryTitle")
            const titleWidth = title.width
            mouseMove(button, 2, 2)
            mouseClick(button, 2, 2)
            compare(host.removedEntries.length, 1)
            compare(title.width, titleWidth)
        }
        function test_rightClickGroupDoesNotToggleAndRemovesWholeGroup() {
            const entry = create()
            const header = findChild(entry, "queueGroupArea")
            mouseClick(header, 55, header.height / 2, Qt.RightButton)
            const menu = findChild(entry, "queueRemoveMenu")
            tryCompare(menu, "opened", true)
            compare(host.toggles, 0)
            const action = findChild(menu, "queueMenuRemoveAction")
            compare(action.text, "Remove season from queue")
            mouseClick(action, action.width / 2, action.height / 2)
            compare(host.removedGroups.length, 1)
            compare(host.removedEntries.length, 0)
        }
        function test_rightClickEntryRemovesOnlyEntry() {
            const entry = create({expanded:true})
            const row = findChild(entry, "queueEntryArea")
            mouseClick(row, 55, row.height / 2, Qt.RightButton)
            const menu = findChild(entry, "queueRemoveMenu")
            tryCompare(menu, "opened", true)
            const action = findChild(menu, "queueMenuRemoveAction")
            compare(action.text, "Remove from queue")
            mouseClick(action, action.width / 2, action.height / 2)
            compare(host.removedEntries.length, 1)
            compare(host.removedGroups.length, 0)
        }
        function test_syncDisablesPersistentButtonsAndMenuAtActionTime() {
            const entry = create({expanded:true})
            const header = findChild(entry, "queueGroupArea")
            mouseClick(header, 55, header.height / 2, Qt.RightButton)
            const menu = findChild(entry, "queueRemoveMenu")
            tryCompare(menu, "opened", true)
            const action = findChild(menu, "queueMenuRemoveAction")
            entry.syncLocked = true
            compare(action.enabled, false)
            action.triggered() // queued action arriving after sync starts
            menu.close()
            tryCompare(menu, "opened", false)
            for (const name of ["queueRemoveGroup", "queueRemoveEntry"]) {
                const button = findChild(entry, name)
                verify(button.visible)
                compare(button.width, 32)
                compare(button.enabled, false)
                mouseClick(button, 16, 16)
                button.clicked() // guard also survives a delayed signal
            }
            compare(host.removedEntries.length, 0)
            compare(host.removedGroups.length, 0)
            compare(host.toggles, 0)
        }
        function test_inFlightMemberRemainsVisibleInCollapsedGroup() {
            const entry = create({entryId:"episode-2", status:"syncing", progress:0.5, syncLocked:true})
            compare(entry.headerShown, false)
            compare(entry.rowShown, true)
            const button = findChild(entry, "queueRemoveEntry")
            verify(button.visible)
            compare(button.enabled, false)
        }
        function test_nativeModelRolesPopulateExtractedDelegate() {
            const model = createTemporaryObject(modelFactory, host)
            verify(model)
            wait(30)
            const entry = findChild(model, "modelDelegate")
            verify(entry)
            compare(entry.entryId, "real-role-entry")
            compare(entry.title, "Song")
            verify(findChild(entry, "queueRemoveEntry"))
        }
        function test_pendingRemovalShowsEpisodeAndActionWithoutExpandingGroup() {
            const entry = create({type:"podcast-removal", entryId:"episode-2", status:"pending-removal",
                statusNote:"Remove from Zune after validation", syncLocked:true,
                groupInfo:({kind:"podcast-removals",title:"A podcast",subtitle:"remove from Zune",
                    count:2,doneCount:0,failedCount:0,firstEntryId:"episode-1"})})
            compare(entry.rowShown, true)
            verify(findChild(entry,"queueEntryTitle").visible)
            const note = findChild(entry,"queueEntryStatusNote")
            verify(findChild(entry,"queueEntryDetail").text.indexOf("Completed episode") === 0)
            verify(note.visible)
            compare(note.text,"Remove from Zune after validation")
            compare(findChild(entry,"queueRemoveEntry").enabled,false)
            entry.status = "removing"
            entry.statusNote = "Removing from Zune"
            compare(entry.entryInFlight,true)
            compare(note.text,"Removing from Zune")
        }
        function test_removalOutcomesRemainExplicitAndVisible() {
            const entry = create({type:"podcast-removal",groupInfo:null,status:"removed",
                statusNote:"Removed from Zune"})
            const note = findChild(entry,"queueEntryStatusNote")
            verify(note.visible)
            compare(note.text,"Removed from Zune")
            compare(entry.entryInFlight,false)
            entry.status = "not-removed"
            entry.statusNote = "Not removed (sync cancelled)"
            verify(note.visible)
            compare(note.text,"Not removed (sync cancelled)")
            entry.status = "removal-unconfirmed"
            entry.statusNote = "Removal not confirmed; refresh the Zune"
            verify(note.visible)
            compare(note.text,"Removal not confirmed; refresh the Zune")
        }
        function test_removalGroupReportsRemovedInsteadOfUploadCompletion() {
            const entry = create({type:"podcast-removal",status:"removed",statusNote:"Removed from Zune",
                groupInfo:({kind:"podcast-removals",title:"A podcast",subtitle:"remove from Zune",
                    count:2,doneCount:1,failedCount:0,firstEntryId:"episode-1"})})
            compare(findChild(entry,"queueGroupDetail").text,"1/2 removed from Zune")
            verify(findChild(entry,"queueEntryStatusNote").visible)
        }
    }
}
