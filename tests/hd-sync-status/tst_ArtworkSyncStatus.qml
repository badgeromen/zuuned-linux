import QtQuick
import QtTest
import Zuuned

TestCase {
    id: testCase
    name: "ArtworkSyncStatus"
    width: 400
    height: 500
    visible: true
    when: windowShown
    Component { id: component; ArtworkSyncStatus { width: 180 } }
    property var panel
    function init() {
        failOnWarning(/.*(Binding loop|TypeError|ReferenceError|Unable to assign).*/)
        panel = createTemporaryObject(component, testCase)
        verify(panel !== null)
    }
    function test_states_data() {
        return [
            {tag:"preparing", expected:"Preparing artist pictures"},
            {tag:"checking", expected:"Checking artist artwork"},
            {tag:"indexing", expected:"Updating the Zune's artist index"},
            {tag:"connecting", expected:"Connecting to HD artwork service"},
            {tag:"organizing", expected:"Organizing artist and albums"},
            {tag:"waiting", expected:"Waiting for the Zune to request artwork"},
            {tag:"receiving", expected:"Sending artist artwork"},
            {tag:"biography", expected:"Waiting for the Zune to receive the biography"},
            {tag:"finishing", expected:"Images received. Waiting for the Zune to finish"},
            {tag:"cancelling", expected:"Cancelling artwork sync safely"}
        ]
    }
    function test_states(row) {
        panel.status = {stage:row.tag, artist:"Avenged Sevenfold", received:row.tag==="finishing"?8:0, total:8}
        compare(panel.message, row.expected)
        verify(panel.visible)
        wait(20)
        const label = findChild(panel,"artworkStage")
        verify(label.height >= label.contentHeight, "Waiting text must remain fully visible")
        verify(label.width <= panel.width)
        compare(findChild(panel,"artworkCount").text, panel.received + " of 8 images received")
        panel.status = ({})
        verify(!panel.visible, "Idle status disappears")
    }
    function test_longArtistAndNoRequests() {
        panel.status = {stage:"waiting",artist:"A very long artist name without a short alternative",received:0,total:8}
        wait(20)
        const artist = findChild(panel,"artworkArtist")
        verify(artist.lineCount <= 2)
        verify(panel.implicitHeight < 220, "Status must leave room for queue and cancel")
        compare(findChild(panel,"artworkCount").text,"0 of 8 images received")
        panel.status = {stage:"preparing"}
        verify(!findChild(panel,"artworkCount").visible)
        verify(!findChild(panel,"artworkArtist").visible)
    }
}
