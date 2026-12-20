pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Settings
import Jfd.Ui.Library

// "What to show in Discord": a switch for movies, series, music, TV,
// audiobooks and other videos, and one for each library; what is switched
// off never reaches the Discord card. The kinds are
// integrations/discord{Movies,Series,Music,LiveTv,Audiobooks,Videos}; the
// libraries switched off are integrations/discordHiddenLibraries (ids
// separated by commas).
RoutePage {
    id: page

    readonly property string librariesKey: "integrations/discordHiddenLibraries"

    title: qsTr("What to show in Discord")

    function hiddenLibraries() {
        const value = AppSettings.revision >= 0 ? String(AppSettings.value(page.librariesKey) || "") : ""
        return value.length > 0 ? value.split(",") : []
    }
    function setLibraryShown(id, shown) {
        let ids = hiddenLibraries().filter(other => other !== id)
        if (!shown) ids.push(id)
        AppSettings.setValue(page.librariesKey, ids.join(","))
    }

    // A row as in the settings: the name on the left, the switch on the
    // right, on one card with faint lines between the rows.
    component SwitchRow: FocusScope {
        id: row
        property string text
        property bool checked
        property bool first: false
        signal toggled(bool checked)
        width: parent ? parent.width : 0
        height: Theme.controlHeight + Theme.spacing
        activeFocusOnTab: true
        Accessible.name: text

        Rectangle {
            anchors.fill: parent
            color: row.activeFocus ? Theme.surfaceHover : "transparent"
        }
        Rectangle {
            visible: !row.first
            x: Theme.spacingLarge
            width: parent.width - 2 * Theme.spacingLarge
            height: 1
            color: Theme.divider
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacingLarge
            anchors.right: toggle.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            text: row.text
            color: Theme.text
            font.pixelSize: Theme.fontSizeBody
            elide: Text.ElideRight
        }
        ToggleSwitch {
            id: toggle
            objectName: row.objectName + "_switch"
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingLarge
            anchors.verticalCenter: parent.verticalCenter
            focus: true
            checked: row.checked
            Accessible.name: row.text
            onToggled: row.toggled(checked)
        }
    }

    // The rows' card.
    component Card: Rectangle {
        default property alias rows: column.data
        width: parent ? parent.width : 0
        height: column.implicitHeight
        radius: Theme.radiusLarge
        color: Theme.surface
        clip: true
        Column {
            id: column
            width: parent.width
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: content.implicitHeight + 2 * Theme.spacingLarge
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        SmoothWheel {}

        Column {
            id: content
            // As wide as a settings section, not the whole window, and in
            // the middle of a wide one.
            width: Math.min(flick.width - 2 * Theme.pageMargin, 720)
            x: Math.max(Theme.pageMargin, Math.round((flick.width - width) / 2))
            y: Theme.spacingLarge
            spacing: Theme.spacing

            // The weight of the settings sections' titles.
            Heading { text: page.title; font.weight: Theme.fontWeightHeavy }

            // Each card has its title: what kinds of things, then which
            // libraries.
            Text {
                width: parent.width
                text: qsTr("Content types")
                color: Theme.text
                font.pixelSize: Theme.fontSizeLarge
                font.weight: Theme.fontWeightBold
            }
            Card {
                Repeater {
                    model: [
                        { key: "integrations/discordMovies", label: qsTr("Movies") },
                        { key: "integrations/discordSeries", label: qsTr("Series") },
                        { key: "integrations/discordMusic", label: qsTr("Music") },
                        { key: "integrations/discordLiveTv", label: qsTr("TV channels") },
                        { key: "integrations/discordAudiobooks", label: qsTr("Audiobooks") },
                        { key: "integrations/discordVideos", label: qsTr("Other videos") },
                    ]
                    SwitchRow {
                        required property var modelData
                        required property int index
                        first: index === 0
                        objectName: "discordKind_" + modelData.key.split("/")[1]
                        text: modelData.label
                        checked: AppSettings.revision >= 0 && AppSettings.value(modelData.key) !== false
                        onToggled: checked => AppSettings.setValue(modelData.key, checked)
                    }
                }
            }

            Text {
                visible: libraries.count > 0
                width: parent.width
                topPadding: Theme.spacing
                text: qsTr("Libraries")
                color: Theme.text
                font.pixelSize: Theme.fontSizeLarge
                font.weight: Theme.fontWeightBold
            }
            Card {
                visible: libraries.count > 0
                Repeater {
                    id: libraries
                    model: Library.home ? Library.home.libraries : null
                    SwitchRow {
                        required property var model
                        required property int index
                        readonly property string libraryId: model.itemId || ""
                        // Collections and playlists only point at items in other
                        // libraries, and live TV has its switch above: hiding
                        // them here would hide nothing.
                        readonly property bool filterable: ["boxsets", "playlists", "livetv"].indexOf(model.collectionType || "") < 0
                        visible: filterable
                        first: index === 0
                        objectName: "discordLibrary_" + libraryId
                        text: model.name || ""
                        checked: page.hiddenLibraries().indexOf(libraryId) < 0
                        onToggled: checked => page.setLibraryShown(libraryId, checked)
                    }
                }
            }
        }
    }
}
