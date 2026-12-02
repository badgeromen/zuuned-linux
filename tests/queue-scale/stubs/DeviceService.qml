pragma Singleton
import QtQuick
// A connected Zune as far as the panel reads it. Nothing reaches USB.
QtObject {
    property bool devicePresent: true
    property bool connected: true
    property bool busy: false
    property bool awaitingDisconnect: false
    property bool udevRuleOk: true
    property string udevInstallCommand: ""
    property string status: "Connected"
    property string name: "Fixture Zune"
    property string model: "Zune"
    property string modelName: "Zune HD"
    property string deviceSerial: "fixture"
    property int deviceFamily: 6
    property int battery: 80
    property double capacityGB: 32
    property double freeGB: 20
    property double musicGB: 10
    property double videoGB: 1
    property double photoGB: 0.5
    property int trackCount: 0
    property int albumRepairHint: 0
    property bool purging: false
    property int purgeCurrent: 0
    property int purgeTotal: 0
    property bool pulling: false
    property int pullCurrent: 0
    property int pullTotal: 0
    property var artPaths: ({})
    property var photosList: []
    property var videosList: []
    property int musicIdentityRevision: 0
    signal stateChanged()
    function requestArt(id) {}
    function breach() {}
    function eject() {}
    function installUdevRule() {}
    function renameDevice(name) {}
}
