pragma Singleton
import QtQuick
QtObject {
    property var artPaths: ({})
    property int artRevision: 0
    onArtPathsChanged: artRevision++
    function albumArtUrl(artist, album) { return artPaths[artKey(artist, album)] || "" }
    function artUrlForKey(key) { return artPaths[key] || "" }
    property int localTrackIdentityRevision: 0
    function artKey(artist, album) { return (artist + "\u0001" + album).toLowerCase() }
    function requestArt(artist, album, filepath) {}
    function musicIdentityPeers(track) { return [] }
    signal libraryChanged()
    signal photosChanged()
}
