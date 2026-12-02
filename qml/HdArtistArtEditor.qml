import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import Qt5Compat.GraphicalEffects

// This component edits a draft only. The shared Customize Apply owns saving.
ScrollView {
    id: editor
    objectName: "hdArtistArtEditor"
    property var draft: ({background:"", thumbnail:"", gallery:[], biography:"", expectedRevision:""})
    property var discovered: ({})
    property string discoveryStatus: "idle"
    property string discoveredRole: "background"
    property bool busy: false
    property int contextVersion: 0
    property int pickerVersion: -1
    property string pickRole: "background"
    signal edited(var next)
    signal findImages()
    clip: true
    contentWidth: availableWidth
    onVisibleChanged: if (!visible) { pickerVersion = -1; picker.close() }
    onContextVersionChanged: { pickerVersion = -1; picker.close(); discoveredRole = "background" }
    function fileUrl(path) {
        return path ? "file://" + path.split("/").map(encodeURIComponent).join("/") : ""
    }
    readonly property var discoveredAssets: [discovered.background || ({}), discovered.thumbnail || ({})].concat(discovered.gallery || [])
    readonly property var discoveredPictures: {
        const pictures = [], seen = ({})
        for (const asset of discoveredAssets) {
            if (!asset.original) continue
            const key = asset.sourceHash || asset.original
            if (seen[key]) continue
            seen[key] = true
            pictures.push({source: fileUrl(asset.original), preview: fileUrl(asset.original)})
        }
        return pictures
    }
    readonly property string discoveryMessage: {
        switch (discoveryStatus) {
        case "discovering":
        case "lookingUp": return "Finding artist pictures…"
        case "ready":
            if (discovered.fallbackSource === "libraryArtistImage") {
                if (discovered.discoveryStatus === "needsMatch")
                    return "Using your library artist picture. Match this artist in Identity to find more pictures."
                if (discovered.discoveryStatus === "providerUnavailable")
                    return "Using your library artist picture while the artwork provider is unavailable."
                return "Using your library artist picture. No additional pictures were available."
            }
            if (discovered.fallbackSource === "albumCover") {
                const album = discovered.albumCoverAlbum ? "the cover of " + discovered.albumCoverAlbum : "an album cover"
                if (discovered.discoveryStatus === "needsMatch")
                    return "Using " + album + ". Match this artist in Identity to find artist pictures."
                return "Using " + album + ". No artist pictures were found online."
            }
            return discoveredPictures.length + " pictures found. Choose a role, then a picture."
        case "needsMatch": return "This artist needs a match. Choose the artist in Identity, apply, then find pictures."
        case "noArtwork": return "No artist pictures found. You can still choose your own images."
        case "providerUnavailable": return "The artwork provider is unavailable. Try finding pictures again later."
        case "disabled": return "Automatic discovery is off for this artist. Find pictures to browse without changing that setting."
        case "placeholder": return "Songs without an artist tag share this name, so the Zune HD gets no artist pictures for it. Tag the songs with their artist first."
        default: return "Find artist pictures, or bring your own."
        }
    }
    function samePicture(a, b) {
        if (a === b) return true
        let ah = "", bh = ""
        for (const asset of discoveredAssets) {
            if (fileUrl(asset.original) === a) ah = asset.sourceHash || ""
            if (fileUrl(asset.original) === b) bh = asset.sourceHash || ""
        }
        return ah !== "" && ah === bh
    }
    function pictureSelected(source) {
        if (discoveredRole === "gallery")
            return (draft.gallery || []).some(url => samePicture(url, source))
        return samePicture(draft[discoveredRole] || (discoveredRole === "thumbnail" ? draft.background || "" : ""), source)
    }
    function selectPicture(source) {
        if (busy) return
        if (discoveredRole !== "gallery") { change(discoveredRole, source); return }
        const next = (draft.gallery || []).slice()
        const index = next.findIndex(url => samePicture(url, source))
        if (index >= 0) next.splice(index, 1)
        else if (next.length < 6) next.push(source)
        else return
        change("gallery", next)
    }
    function useDiscoveredSet() {
        if (busy || !discovered.background) return
        edited(Object.assign({}, draft, {
            background: fileUrl(discovered.background.original),
            thumbnail: fileUrl((discovered.thumbnail || {}).original),
            gallery: (discovered.gallery || []).map(asset => fileUrl(asset.original))
        }))
    }
    function change(key, value) {
        if (!busy) edited(Object.assign({}, draft, {[key]: value}))
    }
    function choose(role) {
        if (busy) return
        pickRole = role; pickerVersion = contextVersion; picker.open()
    }
    function addGallery(urls) {
        const next = (draft.gallery || []).slice()
        for (const url of urls) {
            const path = String(url)
            if (path.startsWith("file:") && next.indexOf(path) < 0 && next.length < 6) next.push(path)
        }
        change("gallery", next)
    }
    function moveGallery(index, direction) {
        const next = (draft.gallery || []).slice()
        const target = index + direction
        if (target < 0 || target >= next.length) return
        const item = next.splice(index, 1)[0]; next.splice(target, 0, item)
        change("gallery", next)
    }
    function removeGallery(index) {
        const next = (draft.gallery || []).slice(); next.splice(index, 1); change("gallery", next)
    }
    function clearDraft() {
        if (busy) return
        edited({background:"", thumbnail:"", gallery:[], biography:"", expectedRevision:draft.expectedRevision || ""})
    }
    component Action: Button {
        id: action
        property bool selected: false
        font.pixelSize: Theme.customizeCaptionSize
        padding: Theme.spaceSm
        contentItem: Text {
            text: action.text; font: action.font
            color: !action.enabled ? Theme.textSubtle : action.hovered || action.selected ? Theme.activePink : Theme.textSecondary
            horizontalAlignment: Text.AlignHCenter
        }
        background: Rectangle {
            color: Theme.transparent
            radius: Theme.radiusSm
            border.width: action.activeFocus ? 1 : 0
            border.color: Theme.activePink
        }
    }
    component Caption: Text {
        font.pixelSize: Theme.customizeCaptionSize
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }
    component Preview: Image {
        id: preview
        // Use raw source pixels here, never the desktop print-effect pipeline.
        autoTransform: true
        asynchronous: true
        sourceSize.width: Theme.customizeThumbSize * 2
        sourceSize.height: Theme.customizeThumbSize * 2
        layer.enabled: true
        layer.effect: OpacityMask {
            maskSource: Rectangle {
                width: preview.width; height: preview.height
                radius: Theme.radiusMd
            }
        }
    }
    ColumnLayout {
        width: editor.availableWidth
        spacing: Theme.spaceLg
        Caption {
            Layout.fillWidth: true
            text: "Review the pictures found for this artist and choose what goes on your HD. Apply saves your choices."
        }
        Caption {
            Layout.fillWidth: true
            color: Theme.warning
            text: "To refresh an artist already on the HD, remove that artist from the device and sync their music again with these pictures."
        }
        RowLayout {
            Layout.fillWidth: true
            Caption { Layout.fillWidth: true; text: "discovered pictures" }
            Action {
                objectName: "hdFindImages"
                text: "find pictures"
                enabled: !editor.busy && editor.discoveryStatus !== "lookingUp" && editor.discoveryStatus !== "discovering"
                onClicked: editor.findImages()
            }
        }
        Caption {
            objectName: "hdDiscoveryStatus"
            Layout.fillWidth: true
            text: editor.discoveryMessage
        }
        Flow {
            visible: editor.discoveredPictures.length > 0
            Layout.fillWidth: true
            spacing: Theme.spaceSm
            Repeater {
                model: [{role:"background",label:"now playing"}, {role:"thumbnail",label:"thumbnail"}, {role:"gallery",label:"gallery"}]
                Action {
                    required property var modelData
                    text: modelData.label
                    selected: editor.discoveredRole === modelData.role
                    enabled: !editor.busy
                    onClicked: editor.discoveredRole = modelData.role
                }
            }
        }
        ListView {
            id: discoveredStrip
            objectName: "hdDiscoveredPictures"
            visible: editor.discoveredPictures.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.customizeThumbSize + Theme.spaceMd
            orientation: ListView.Horizontal
            spacing: Theme.spaceSm
            clip: true
            model: editor.discoveredPictures
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ItemDelegate {
                id: foundPicture
                required property var modelData
                required property int index
                objectName: "hdDiscoveredPicture" + index
                width: Theme.customizeThumbSize
                height: Theme.customizeThumbSize
                padding: Theme.spaceXs
                enabled: !editor.busy
                Accessible.name: "Use artist picture " + (index + 1) + " for " + editor.discoveredRole
                contentItem: Preview { source: foundPicture.modelData.preview; fillMode: Image.PreserveAspectFit }
                background: Rectangle {
                    color: Theme.artworkPlaceholder
                    radius: Theme.radiusMd
                    border.width: editor.pictureSelected(foundPicture.modelData.source) || foundPicture.activeFocus ? 2 : 0
                    border.color: Theme.activePink
                }
                onClicked: editor.selectPicture(modelData.source)
            }
        }
        Action {
            visible: editor.discoveredPictures.length > 0
            text: "use discovered set"
            enabled: !editor.busy
            onClicked: editor.useDiscoveredSet()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spaceLg
            Repeater {
                model: [{role:"background", label:"now playing", ratio:1}, {role:"thumbnail",label:"artist thumbnail",ratio:4/3}]
                ColumnLayout {
                    id: roleColumn
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.spaceSm
                    Caption { text: roleColumn.modelData.label }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.customizeThumbSize
                        color: Theme.artworkPlaceholder
                        radius: Theme.radiusMd
                        Preview {
                            anchors.centerIn: parent
                            width: Math.min(parent.width, parent.height * roleColumn.modelData.ratio)
                            height: width / roleColumn.modelData.ratio
                            source: editor.draft[roleColumn.modelData.role] || (roleColumn.modelData.role === "thumbnail" ? editor.draft.background || "" : "")
                            fillMode: Image.PreserveAspectCrop
                            clip: true
                        }
                        DropArea {
                            anchors.fill: parent
                            onEntered: drag => { drag.accepted = !editor.busy && drag.hasUrls && drag.urls.length === 1 && String(drag.urls[0]).startsWith("file:") }
                            onDropped: drop => {
                                if (!editor.busy && drop.hasUrls && drop.urls.length === 1 && String(drop.urls[0]).startsWith("file:")) {
                                    editor.change(roleColumn.modelData.role, String(drop.urls[0])); drop.acceptProposedAction()
                                }
                            }
                        }
                    }
                    Action {
                        text: "choose image…"; enabled: !editor.busy
                        onClicked: editor.choose(roleColumn.modelData.role)
                    }
                    Action {
                        visible: roleColumn.modelData.role === "thumbnail" && !!editor.draft.thumbnail
                        text: "use background"; enabled: !editor.busy
                        onClicked: editor.change("thumbnail", "")
                    }
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            text: "Background and thumbnail use a centered crop. Gallery images keep their proportions. Your desktop portrait stays separate."
        }
        RowLayout {
            Caption { Layout.fillWidth: true; text: "artist gallery · " + (editor.draft.gallery || []).length + " / 6" }
            Action { text: "+ images"; enabled: !editor.busy && (editor.draft.gallery || []).length < 6; onClicked: editor.choose("gallery") }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Theme.spaceSm
            Repeater {
                model: editor.draft.gallery || []
                Column {
                    id: galleryItem
                    required property string modelData
                    required property int index
                    width: Theme.customizeThumbSize
                    Preview {
                        width: parent.width; height: width
                        source: galleryItem.modelData
                        fillMode: Image.PreserveAspectFit
                    }
                    Row {
                        Action { text: "‹"; enabled: galleryItem.index > 0; Accessible.name: "Move picture earlier"; onClicked: editor.moveGallery(galleryItem.index, -1) }
                        Action { text: "×"; Accessible.name: "Remove gallery picture"; onClicked: editor.removeGallery(galleryItem.index) }
                        Action { text: "›"; enabled: galleryItem.index < (editor.draft.gallery || []).length - 1; Accessible.name: "Move picture later"; onClicked: editor.moveGallery(galleryItem.index, 1) }
                    }
                }
            }
        }
        CustomizeField {
            objectName: "hdArtistBiography"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.customizeFieldHeight * 3
            label: "biography"
            placeholder: "Tell their story. Plain text, up to 4096 UTF-8 bytes."
            value: editor.draft.biography || ""
            multiline: true
            onEdited: value => editor.change("biography", value)
        }
        Action {
            text: "clear saved HD choices"
            enabled: !editor.busy
            onClicked: editor.clearDraft()
        }
    }
    FileDialog {
        id: picker
        title: editor.pickRole === "gallery" ? "Choose up to six artist gallery images" : "Choose artist image"
        fileMode: editor.pickRole === "gallery" ? FileDialog.OpenFiles : FileDialog.OpenFile
        nameFilters: ["Images (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: {
            if (editor.busy || !editor.visible || editor.pickerVersion !== editor.contextVersion) return
            if (editor.pickRole === "gallery") editor.addGallery(selectedFiles)
            else editor.change(editor.pickRole, selectedFile.toString())
            editor.pickerVersion = -1
        }
    }
}
