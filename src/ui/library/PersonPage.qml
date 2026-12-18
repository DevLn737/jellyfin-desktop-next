pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Effects
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// One person (an actor, a director): a round photo, the name, a favorite
// button and the biography, then their films and series, newest first, as
// two tabs (one list when they have only one kind).
RoutePage {
    id: page

    // Created once the route is known; the page owns them.
    property ItemDetails details: null
    property LibraryModel movies: null
    property LibraryModel series: null
    // The tab shown: "movies" or "series".
    property string kind: "movies"
    readonly property LibraryModel items: kind === "series" ? series : movies
    readonly property bool loading: (movies !== null && movies.loading) || (series !== null && series.loading)
    readonly property int movieCount: movies ? movies.count : 0
    readonly property int seriesCount: series ? series.count : 0
    readonly property string errorText: movies && movies.errorText.length > 0 ? movies.errorText
        : series && series.errorText.length > 0 ? series.errorText
        : details ? details.errorText : ""

    Component.onCompleted: {
        details = Library.createDetails(routeArgument, page)
        movies = Library.createPerson(routeArgument, page, "movies")
        series = Library.createPerson(routeArgument, page, "series")
    }
    // Only series: their tab.
    onLoadingChanged: if (!loading && movieCount === 0 && seriesCount > 0) kind = "series"

    title: details && details.loaded ? details.name : qsTr("Person")
    hasTopBar: true

    // Back from a lost connection: what failed loads again.
    function reload() {
        if (page.movies) page.movies.reload()
        if (page.series) page.series.reload()
        if (page.details) page.details.reload()
    }
    Connections {
        target: Library
        function onReconnected() { if (page.errorText.length > 0) page.reload() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.pageMargin
        anchors.rightMargin: Theme.pageMargin
        anchors.topMargin: Theme.spacingLarge
        spacing: Theme.spacingLarge

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingHuge

            // Round, as on the cast rows.
            Rectangle {
                id: photo
                Layout.preferredWidth: Theme.tvMode ? 220 : 168
                Layout.preferredHeight: Layout.preferredWidth
                Layout.alignment: Qt.AlignTop
                radius: width / 2
                color: Theme.surfaceRaised
                Image {
                    id: photoImage
                    objectName: "personPhoto"
                    anchors.fill: parent
                    source: page.details && String(page.details.posterUrl).length > 0 ? Library.image(page.details.posterUrl) : ""
                    sourceSize.width: photo.width * 2
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    // Not bound to the status (see the item page's cast).
                    layer.enabled: String(source).length > 0
                    layer.effect: MultiEffect {
                        maskEnabled: true
                        maskSource: roundMask
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1.0
                    }
                }
                Item {
                    id: roundMask
                    anchors.fill: photoImage
                    layer.enabled: true
                    visible: false
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: "black"
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: photoImage.status !== Image.Ready
                    text: page.details && page.details.name.length > 0 ? page.details.name.charAt(0).toUpperCase() : ""
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSizeHeadline
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: Theme.spacing

                Text {
                    objectName: "personName"
                    Layout.fillWidth: true
                    text: page.details && page.details.loaded ? page.details.name : ""
                    color: Theme.text
                    font.pixelSize: Theme.compact ? Theme.fontSizeHeadline : Theme.fontSizeDisplay
                    font.weight: Theme.fontWeightHeavy
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }

                RowLayout {
                    spacing: Theme.spacing
                    ToggleIconButton {
                        objectName: "personFavorite"
                        visible: page.details !== null && page.details.loaded
                        on: page.details !== null && page.details.favorite
                        iconSource: on ? Icons.favorite : Icons.favoriteBorder
                        toolTipText: on ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                        onClicked: page.details.toggleFavorite()
                    }
                    Text {
                        objectName: "personCount"
                        visible: page.errorText.length === 0 && !page.loading
                        text: qsTr("%n title(s)", "", page.movieCount + page.seriesCount)
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSizeBody
                    }
                }

                Text {
                    objectName: "personOverview"
                    Layout.fillWidth: true
                    Layout.maximumHeight: 5 * font.pixelSize * 1.25
                    visible: text.length > 0
                    text: page.details ? page.details.overview : ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                    lineHeight: 1.25
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                }
            }
        }

        // Films and series apart, when there are both.
        Segmented {
            objectName: "personKinds"
            visible: page.movieCount > 0 && page.seriesCount > 0
            model: [
                { value: "movies", label: qsTr("Movies") + "  " + page.movieCount },
                { value: "series", label: qsTr("Series") + "  " + page.seriesCount },
            ]
            currentValue: page.kind
            onActivated: (value) => page.kind = value
            KeyNavigation.down: grid
        }

        StateMessage {
            objectName: "personError"
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 200 : 0
            visible: description.length > 0
            kind: Library.online ? "error" : "offline"
            description: page.errorText
            onRetry: page.reload()
        }

        CardGrid {
            id: grid
            objectName: "personGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            model: page.items
            delegate: ItemCard {}
            loading: page.loading

            StateMessage {
                objectName: "personEmpty"
                anchors.centerIn: parent
                visible: !page.loading && page.movieCount + page.seriesCount === 0 && page.errorText.length === 0
                kind: "empty"
                iconSource: Icons.group
                title: qsTr("No movies or series with this person")
            }
        }
    }
}
