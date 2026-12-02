import QtQuick

// Stand-in for the native SongListModel (src/library/SongListModel.h).
// MusicPage uses it only for the app's own LocalTrackModel (tracks.indexed);
// these tests' library stubs take the JavaScript path instead.
QtObject {
    property var source: null
    property string search: ""
    property string sortField: "title"
    property bool sortAscending: true
    property string letter: ""
    readonly property int count: 0
    readonly property var availableLetters: []
    function items() { return [] }
    function get(row) { return undefined }
}
