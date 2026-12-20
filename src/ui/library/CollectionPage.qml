pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// One collection: its backdrop, name, overview, Play and favorite, then its
// items as a grid, by release date.
RoutePage {
    id: page

    // Created once the route is known; the page owns both.
    property ItemDetails details: null
    property LibraryModel items: null

    Component.onCompleted: {
        details = Library.createDetails(routeArgument, page)
        items = Library.createCollection(routeArgument, page)
    }

    title: details && details.loaded ? details.name : qsTr("Collection")
    hasTopBar: true

    // Back from a lost connection: what failed loads again.
    Connections {
        target: Library
        function onReconnected() {
            if (page.items && page.items.errorText.length > 0) page.items.reload()
            if (page.details && page.details.errorText.length > 0) page.details.reload()
        }
    }

    Image {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.min(parent.height * 0.5, width * 9 / 16)
        source: page.details ? Library.image(page.details.backdropUrl) : ""
        sourceSize.width: width
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        opacity: status === Image.Ready ? 0.55 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durationSlow } }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.3; color: "transparent" }
                GradientStop { position: 1.0; color: Theme.background }
            }
        }
    }

    // One scroll for the whole page: the header moves up with the films,
    // as on a film's page (a long overview left the grid little room).
    CardGrid {
        id: grid
        objectName: "collectionGrid"
        anchors.fill: parent
        anchors.leftMargin: Theme.pageMargin
        anchors.rightMargin: Theme.pageMargin
        focus: true
        model: page.items
        delegate: ItemCard {}
        loading: page.items !== null && page.items.loading
        view.header: Column {
            width: grid.width
            topPadding: Theme.spacingLarge + Theme.spacingHuge
            bottomPadding: Theme.spacingLarge
            spacing: Theme.spacingLarge
            onActiveFocusChanged: if (activeFocus) grid.view.positionViewAtBeginning()

            // As a film's header: the name large, the count, the overview, then
            // Play (the films in order) and the favorite.
            ColumnLayout {
                width: parent.width
                spacing: Theme.spacing

                Text {
                    objectName: "collectionName"
                    Layout.fillWidth: true
                    text: page.details && page.details.loaded ? page.details.name : ""
                    color: Theme.text
                    font.pixelSize: Theme.compact ? Theme.fontSizeHeadline : Theme.fontSizeDisplay
                    font.weight: Theme.fontWeightHeavy
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Text {
                    objectName: "collectionCount"
                    visible: page.items !== null && page.items.errorText.length === 0
                             && !(page.items.loading && page.items.count === 0)
                    text: page.items ? qsTr("%n item(s)", "", page.items.count) : ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                }
                Text {
                    objectName: "collectionOverview"
                    Layout.fillWidth: true
                    Layout.maximumWidth: 900
                    Layout.maximumHeight: 4 * font.pixelSize * 1.25
                    visible: text.length > 0
                    text: page.details ? page.details.overview : ""
                    color: Theme.text
                    font.pixelSize: Theme.fontSizeBody
                    lineHeight: Theme.bodyLineHeight
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                }
                Row {
                    spacing: Theme.spacingSmall
                    topPadding: Theme.spacingSmall
                    visible: page.details !== null && page.details.loaded
                    ActionButton {
                        objectName: "collectionPlay"
                        implicitHeight: Theme.headerButtonHeight
                        primary: true
                        visible: page.items !== null && page.items.count > 0
                        iconSource: Icons.play
                        text: qsTr("Play")
                        onClicked: Library.playCollection(page.routeArgument)
                    }
                    ToggleIconButton {
                        objectName: "collectionFavorite"
                        implicitWidth: Theme.headerButtonHeight
                        implicitHeight: Theme.headerButtonHeight
                        on: page.details !== null && page.details.favorite
                        iconSource: on ? Icons.favorite : Icons.favoriteBorder
                        toolTipText: on ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                        onClicked: page.details.toggleFavorite()
                    }
                }
            }

            StateMessage {
                objectName: "collectionError"
                width: parent.width
                height: visible ? 200 : 0
                visible: description.length > 0
                kind: Library.online ? "error" : "offline"
                description: page.items && page.items.errorText.length > 0 ? page.items.errorText
                    : page.details ? page.details.errorText : ""
                onRetry: {
                    if (page.items) page.items.reload()
                    if (page.details) page.details.reload()
                }
            }

            StateMessage {
                objectName: "collectionEmpty"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: page.items !== null && !page.items.loading && page.items.count === 0
                         && page.items.errorText.length === 0
                kind: "empty"
                title: qsTr("This collection is empty")
            }
        }
    }
}
