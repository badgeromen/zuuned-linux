pragma Singleton
import QtQuick
// UpdateService (src/update/UpdateService.h) as QML: tests set the state and
// read back the calls the update prompts made.
QtObject {
    property bool supported: true
    property bool canInstall: true
    property string installNote: ""
    property string currentVersion: "0.2.0"
    property string consent: "ask"
    property bool autoInstall: false
    property string state: "idle"
    property string latestVersion: ""
    property string releaseNotes: ""
    property string releaseUrl: ""
    property double downloadSize: 0
    property double downloadedBytes: 0
    property double progress: 0
    property string error: ""
    property date lastChecked
    property bool offerPending: false
    property bool restartPending: false
    property string justUpdatedTo: ""
    property bool lastCheckManual: false

    property var calls: []
    signal checkFinished(bool manual)

    function record(name) { calls = calls.concat([name]) }
    function count(name) { return calls.filter(c => c === name).length }
    function reset() {
        supported = true; canInstall = true; installNote = ""; currentVersion = "0.2.0"
        consent = "ask"; autoInstall = false; state = "idle"; latestVersion = ""
        releaseNotes = ""; releaseUrl = ""; downloadSize = 0; downloadedBytes = 0; progress = 0
        error = ""; lastChecked = new Date(NaN); offerPending = false; restartPending = false
        justUpdatedTo = ""; lastCheckManual = false; calls = []
    }
    // An update found by a check, as the service publishes it.
    function offer(version) {
        latestVersion = version
        releaseNotes = "## What's new\n\n- Faster syncs\n- [Full notes](https://example.invalid/notes)"
        releaseUrl = "https://example.invalid/releases/" + version
        downloadSize = 88 * 1048576
        state = "available"
        offerPending = true
    }

    function checkNow() { record("checkNow") }
    function install() { record("install") }
    function cancel() { record("cancel") }
    // As the service: an answered offer is no longer pending.
    function dismissOffer() { record("dismissOffer"); offerPending = false }
    function skipVersion() { record("skipVersion"); offerPending = false }
    function requestRestart() { record("requestRestart"); return restartPending }
    function cancelRestart() { record("cancelRestart") }
    function acknowledgeJustUpdated() { record("acknowledgeJustUpdated"); justUpdatedTo = "" }
}
