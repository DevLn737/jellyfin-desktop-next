pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Settings
import Jfd.Ui.Library

// Search as you type: a big field with the query going out once typing
// pauses (Enter sends it at once, only the latest text's results show),
// then tabs by kind with their counts (all, movies, series, episodes,
// people, music) and the results: under "All" the top result as a large
// card, then a row per kind (episodes as 16:9 stills, people round), under
// a kind one grid. Down moves from the
// field into the results.
RoutePage {
    id: page

    readonly property SearchModel search: Library.search
    // "All" with results shows them as rows by kind.
    readonly property bool showGroups: search !== null && search.kind === "all" && search.results.count > 0

    title: qsTr("Search")

    // The last searches (newest first), offered before anything is typed.
    readonly property string recentKey: "library/recentSearches"
    readonly property var recent: {
        const value = AppSettings.revision >= 0 ? String(AppSettings.value(recentKey) || "") : ""
        return value.length > 0 ? value.split("\n") : []
    }
    readonly property bool idle: search === null || search.text.trim().length === 0
    function remember() {
        const text = search ? search.text.trim() : ""
        if (text.length < 2 || !search || search.results.count === 0) return
        const list = [text].concat(recent.filter(other => other.toLowerCase() !== text.toLowerCase())).slice(0, 8)
        AppSettings.setValue(recentKey, list.join("\n"))
    }
    // A search counts once its results were looked at: on Enter or when
    // the page is left.
    onVisibleChanged: if (!visible) remember()
    Component.onDestruction: remember()

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.pageMargin
        anchors.rightMargin: Theme.pageMargin
        anchors.topMargin: Theme.spacingLarge
        spacing: Theme.spacingLarge

        InputField {
            id: field
            objectName: "searchField"
            Layout.fillWidth: true
            Layout.maximumWidth: 880
            Layout.alignment: Qt.AlignHCenter
            focus: true
            field.implicitHeight: Theme.controlHeight + 20
            field.leftPadding: Theme.spacing + 36
            field.font.pixelSize: Theme.fontSizeLarge
            Icon {
                anchors.left: parent.left
                anchors.leftMargin: Theme.spacing + 4
                anchors.verticalCenter: parent.verticalCenter
                source: Icons.search
                color: Theme.textSecondary
            }
            field.rightPadding: Theme.spacing + 40
            // Clears the field (Esc leaves the page).
            IconButton {
                objectName: "searchClear"
                anchors.right: parent.right
                anchors.rightMargin: Theme.spacingSmall
                anchors.verticalCenter: parent.verticalCenter
                visible: field.text.length > 0
                focusPolicy: Qt.NoFocus
                iconSource: Icons.close
                toolTipText: qsTr("Clear")
                onClicked: {
                    field.text = ""
                    field.forceActiveFocus()
                }
            }
            placeholderText: qsTr("Search movies, series, people")
            text: page.search ? page.search.text : ""
            inputMethodHints: Qt.ImhNoPredictiveText
            onTextChanged: if (page.search && page.search.text !== text) page.search.text = text
            onAccepted: if (page.search) { page.search.submit(); page.remember() }
            KeyNavigation.down: page.idle && recentFlow.visible ? recentFlow : page.showGroups ? groupScope : grid
        }

        // The kinds, with how many of each the answer has.
        Rectangle {
            id: kindsFrame
            objectName: "searchKinds"
            readonly property int padding: 5
            readonly property var counts: page.search ? page.search.counts : ({})
            visible: (counts.all || 0) > 0
            Layout.preferredWidth: Math.min(kindRow.implicitWidth + 2 * padding, page.width - 2 * Theme.pageMargin)
            Layout.preferredHeight: Theme.controlHeight + 4 + 2 * padding
            radius: Theme.radiusLarge + 2
            color: Qt.alpha(Theme.text, 0.04)
            border.width: 1
            border.color: Theme.glassBorder
            clip: true

            Row {
                id: kindRow
                x: kindsFrame.padding
                anchors.verticalCenter: parent.verticalCenter
                height: Theme.controlHeight + 4
                spacing: 2
                Repeater {
                    model: [
                        { kind: "all", label: qsTr("All") },
                        { kind: "movies", label: qsTr("Movies") },
                        { kind: "series", label: qsTr("Series") },
                        { kind: "episodes", label: qsTr("Episodes") },
                        { kind: "people", label: qsTr("People") },
                        { kind: "music", label: qsTr("Music") },
                    ]
                    delegate: T.ItemDelegate {
                        id: kindTab
                        required property var modelData
                        readonly property int count: kindsFrame.counts[modelData.kind] || 0
                        readonly property bool current: page.search !== null && page.search.kind === modelData.kind
                        objectName: "searchKind_" + modelData.kind
                        visible: count > 0 || modelData.kind === "all"
                        implicitWidth: implicitContentWidth + leftPadding + rightPadding
                        height: kindRow.height
                        leftPadding: 14
                        rightPadding: 14
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        Accessible.name: modelData.label
                        Accessible.role: Accessible.PageTab
                        Keys.onReturnPressed: kindTab.clicked()
                        Keys.onEnterPressed: kindTab.clicked()
                        onClicked: if (page.search) page.search.kind = modelData.kind
                        contentItem: Row {
                            spacing: Theme.spacingSmall
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: kindTab.modelData.label
                                color: kindTab.current || kindTab.hovered ? Theme.text : Theme.textSecondary
                                font.pixelSize: Theme.fontSizeBody
                                font.weight: Theme.fontWeightBold
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: String(kindTab.count)
                                color: Theme.textDisabled
                                font.pixelSize: Theme.fontSizeSmall
                                font.weight: Theme.fontWeightBold
                            }
                        }
                        background: Rectangle {
                            radius: Theme.radius + 3
                            color: kindTab.current ? Qt.alpha(Theme.text, 0.12)
                                 : kindTab.hovered ? Qt.alpha(Theme.text, 0.05) : "transparent"
                            FocusFrame { shown: kindTab.visualFocus; inset: 0 }
                        }
                    }
                }
            }
        }

        // Before anything is typed: the last searches, one press away.
        Flow {
            id: recentFlow
            objectName: "recentSearches"
            Layout.fillWidth: true
            Layout.maximumWidth: 880
            Layout.alignment: Qt.AlignHCenter
            visible: page.idle && page.recent.length > 0
            spacing: Theme.spacingSmall
            Repeater {
                model: page.recent
                ActionButton {
                    required property string modelData
                    required property int index
                    objectName: "recentSearch_" + index
                    iconSource: Icons.history
                    text: modelData
                    onClicked: {
                        field.text = modelData
                        if (page.search) page.search.submit()
                    }
                }
            }
        }

        StateMessage {
            objectName: "searchError"
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? implicitHeight + Theme.spacingHuge : 0
            visible: description.length > 0
            kind: Library.online ? "error" : "offline"
            description: page.search ? page.search.errorText : ""
            onRetry: if (page.search) page.search.submit()
        }

        // "All": a row per kind, each with its own card shape.
        Flickable {
            SmoothWheel {}
            id: groups
            objectName: "searchGroups"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.showGroups
            contentHeight: groupColumn.implicitHeight + Theme.spacingHuge
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            // Taking the focus (Down from the field) hands it to the first
            // row.
            FocusScope {
                id: groupScope
                width: groups.width
                height: groupColumn.implicitHeight
                onActiveFocusChanged: {
                    if (!activeFocus || groupColumn.focusedRow())
                        return
                    for (let i = 0; i < groupRepeater.count; ++i) {
                        const row = groupRepeater.itemAt(i)
                        if (row && row.visible) {
                            row.forceActiveFocus(Qt.TabFocusReason)
                            return
                        }
                    }
                }

                Column {
                    id: groupColumn
                    width: groups.width
                    spacing: Theme.spacingHuge
                    function focusedRow() {
                        for (let i = 0; i < groupRepeater.count; ++i) {
                            const row = groupRepeater.itemAt(i)
                            if (row && row.activeFocus)
                                return row
                        }
                        return null
                    }

                    Repeater {
                        id: groupRepeater
                        model: [
                            { key: "bestMatch", title: qsTr("Top result"), shape: "thumb" },
                            { key: "movies", title: qsTr("Movies"), shape: "poster" },
                            { key: "series", title: qsTr("Series"), shape: "poster" },
                            { key: "episodes", title: qsTr("Episodes"), shape: "thumb" },
                            { key: "people", title: qsTr("People"), shape: "circle" },
                            { key: "music", title: qsTr("Music"), shape: "square" },
                        ]
                        delegate: CardRow {
                            id: groupRow
                            required property var modelData
                            required property int index
                            objectName: "searchGroup_" + modelData.key
                            width: groupColumn.width
                            height: visible ? implicitHeight : 0
                            visible: count > 0
                            title: modelData.title
                            model: page.search ? page.search[modelData.key] : null
                            // The top result is a larger card.
                            readonly property int cardWidth: Math.round(Theme.cardWidthFor(modelData.shape) * (modelData.key === "bestMatch" ? 1.5 : 1))
                            cardHeight: Math.round(cardWidth / Theme.cardAspectFor(modelData.shape)) + Theme.cardCaptionHeight
                            delegate: ItemCard { shape: groupRow.modelData.shape; cardWidth: groupRow.cardWidth; highlight: page.search ? page.search.text.trim() : "" }
                            // The focus follows the row in view.
                            onActiveFocusChanged: if (activeFocus) {
                                const top = y, bottom = y + height
                                if (top < groups.contentY)
                                    groups.contentY = top
                                else if (bottom > groups.contentY + groups.height)
                                    groups.contentY = Math.min(bottom - groups.height, groups.contentHeight - groups.height)
                            }
                        }
                    }
                }
            }
        }

        CardGrid {
            id: grid
            objectName: "searchResults"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.showGroups
            model: page.search ? page.search.results : null
            delegate: ItemCard { highlight: page.search ? page.search.text.trim() : "" }
            loading: page.search !== null && page.search.loading

            StateMessage {
                objectName: "searchNothing"
                anchors.centerIn: parent
                width: Math.min(parent.width, 420)
                visible: page.search && !page.search.loading && grid.count === 0
                         && page.search.text.trim().length > 0 && page.search.errorText.length === 0
                kind: "empty"
                iconSource: Icons.search
                title: qsTr("Nothing found")
            }
        }
    }
}
