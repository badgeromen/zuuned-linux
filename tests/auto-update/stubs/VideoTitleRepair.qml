import QtQuick
// The device video title repair (C++): Main.qml only needs the type.
QtObject {
    property var library
    property var device
    property var sync
    property bool busy: false
    signal finished(int updated, int failed, int skipped)
}
