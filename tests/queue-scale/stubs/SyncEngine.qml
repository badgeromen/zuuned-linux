pragma Singleton
import QtQuick
// The panel's view of the sync engine; the queue itself is the real model.
QtObject {
    property var queue: queueFixture.model
    property bool isSyncing: false
    property int currentIndex: 0
    property int totalCount: 0
    property string currentName: ""
    property real overallProgress: 0
    property var artworkProgress: ({})
    property string syncPhase: ""
    property string interruptedSend: ""
    property string interruptedRecoveryStatus: ""
    property bool queueDeviceMismatch: false
    property string queueBuiltFor: ""
    property var lastSync: ({})
    property int hdRepairMissing: 0
    property int hdRepairOutdated: 0
    property int hdPicturesWaiting: 0
    property int hdRepairWaiting: 0
    property var removedGroups: []
    property var removedEntries: []
    signal queueItemsAdded(int count)
    function removeGroup(key) { removedGroups = removedGroups.concat([key]); queue.removeGroup(key) }
    function removeEntry(id) { removedEntries = removedEntries.concat([id]); queueFixture.removeEntry(id) }
    function startSync() {}
    function cancelSync() {}
    function dismissInterruptedSend() {}
    function purgeInterruptedSend() { return 0 }
    function reviewHdArtistRepairs() {}
    property var photos: []
    property var music: []
    function addPhotos(items) { return {added: 0, rejected: 0} }
    function addTracks(items) { return {added: 0, rejected: 0} }
}
