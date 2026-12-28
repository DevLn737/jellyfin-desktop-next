pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// The download buttons of an item, season, series, album or playlist page:
// "Download" (with its dialog), the download's state once there is one
// (which leads to the Downloads page), and "Delete download". Without the
// server's permission (EnableContentDownloading off) there is no
// "Download". Nothing at all without the offline module or for items that
// cannot be downloaded (libraries, people). `compact` shows one square icon
// with the state (its tooltip says it) and leaves "Delete download" to the
// page's menu (canDelete, deleteDownload()).
Row {
    id: actions

    property string itemId
    property string itemType
    property string itemName
    // The buttons' height and text size, to match the row they sit in.
    property int buttonHeight: Theme.controlHeight
    property int buttonFontSize: Theme.fontSizeBody
    property bool compact: false
    // The compact icon as a circle (beside a pill button).
    property bool round: false

    // `var` lists: a literal string list compiles to a QStringList, whose
    // indexOf (qsizetype) does not convert to int under -Wconversion.
    readonly property var groupTypes: ["Series", "Season", "MusicAlbum", "Playlist", "BoxSet"]
    readonly property var fileTypes: ["Movie", "Episode", "Video", "MusicVideo", "Audio", "AudioBook"]
    readonly property bool isGroup: groupTypes.indexOf(itemType) >= 0
    readonly property bool downloadable: isGroup || fileTypes.indexOf(itemType) >= 0
    readonly property string downloadState: Downloads.revision >= 0 && itemId.length > 0 ? Downloads.stateOf(itemId) : ""
    readonly property real progress: downloadState === "downloading" || downloadState === "paused" || downloadState === "queued"
        ? (Downloads.progressRevision >= 0 ? Downloads.progressOf(itemId) : 0) : 0
    // Downloaded or queued: "Delete" removes it (and stops it).
    readonly property bool hasFiles: downloadState.length > 0
    readonly property bool active: Downloads.available && Downloads.signedIn && downloadable && itemId.length > 0
    // Not the children's `visible`: that turns false with the row's own and
    // would keep the row hidden.
    readonly property bool showMain: active && (Downloads.allowed || (!isGroup && downloadState.length > 0))
    readonly property bool canDelete: active && hasFiles
    readonly property bool showDelete: canDelete && !compact
    readonly property string deleteText: isGroup ? qsTr("Delete downloads") : qsTr("Delete download")

    function deleteDownload() { confirmDelete.open() }
    function activate() {
        if (actions.isGroup || actions.downloadState === "")
            dialog.start(actions.itemId, actions.itemType, actions.itemName)
        else
            Navigator.navigate("downloads")
    }

    spacing: Theme.spacing
    visible: showMain || showDelete

    readonly property url stateIcon: downloadState === "complete" && !isGroup ? Icons.downloaded
        : downloadState === "failed" ? Icons.error : Icons.download
    readonly property string stateText: {
        const s = actions.downloadState
        const percent = Math.round(actions.progress * 100)
        // A group shows its members' state like one item does: paused
        // or waiting is not "Downloading".
        if (actions.isGroup && s === "complete") return qsTr("Download more")
        switch (s) {
        case "complete": return qsTr("Downloaded")
        case "downloading": return qsTr("Downloading, %1 %").arg(percent)
        case "queued": return qsTr("Waiting to download")
        case "paused": return qsTr("Download paused")
        case "failed": return qsTr("Download failed")
        default: return qsTr("Download")
        }
    }

    ActionButton {
        id: mainButton
        objectName: "downloadButton"
        implicitHeight: actions.buttonHeight
        font.pixelSize: actions.buttonFontSize
        visible: actions.showMain && !actions.compact
        iconSource: actions.downloadState === "complete" && !actions.isGroup ? Icons.downloaded : Icons.download
        text: actions.stateText
        onClicked: actions.activate()
    }

    // The same as one icon: filled when downloaded, a line along the bottom
    // while it downloads.
    ToggleIconButton {
        id: iconButton
        objectName: "downloadIconButton"
        implicitWidth: actions.buttonHeight
        implicitHeight: actions.buttonHeight
        visible: actions.showMain && actions.compact
        round: actions.round
        iconSource: actions.stateIcon
        on: actions.downloadState === "complete"
        toolTipText: actions.stateText
        onClicked: actions.activate()
        Rectangle {
            objectName: "downloadIconProgress"
            visible: actions.progress > 0 && actions.downloadState !== "complete"
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            readonly property real edge: actions.round ? parent.width / 2 : Theme.radius
            anchors.leftMargin: edge / 2
            anchors.bottomMargin: actions.round ? parent.height * 0.18 : 2
            width: (parent.width - edge) * Math.max(0, Math.min(1, actions.progress))
            height: 3
            radius: 1.5
            color: Theme.progress
        }
    }

    ActionButton {
        id: deleteButton
        objectName: "deleteDownloadButton"
        implicitHeight: actions.buttonHeight
        font.pixelSize: actions.buttonFontSize
        visible: actions.showDelete
        iconSource: Icons.remove
        text: actions.deleteText
        onClicked: confirmDelete.open()
    }

    DownloadDialog { id: dialog }

    AppDialog {
        id: confirmDelete
        objectName: "confirmDeleteDownload"
        title: actions.deleteText
        text: qsTr("Delete the downloaded files of \"%1\"? This frees %2. It stays on the server.")
            .arg(actions.itemName).arg(Downloads.formatBytes(Downloads.revision >= 0 ? Downloads.bytesOf(actions.itemId) : 0).replace(/ /g, "\u00a0"))
        acceptText: qsTr("Delete")
        destructive: true
        onAccepted: Downloads.remove(actions.itemId)
    }
}
