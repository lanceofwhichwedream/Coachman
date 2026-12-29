import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    id: page
    property var installedApps: coachman.installedMusicApps()

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        PullDownMenu {
            MenuItem {
                text: "Refresh"
                onClicked: page.installedApps = coachman.installedMusicApps()
            }
        }

        Column {
            id: column
            width: parent.width
            spacing: Theme.paddingSmall

            PageHeader { title: "Music app" }

            SectionHeader {
                text: "Running players"
                visible: coachman.activeMusicPlayers.length > 0
            }
            Repeater {
                model: coachman.activeMusicPlayers
                delegate: ListItem {
                    contentHeight: Theme.itemSizeSmall
                    onClicked: {
                        coachman.selectMusicPlayer(modelData.service)
                        pageStack.pop()
                    }
                    Row {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.paddingMedium
                        Label {
                            text: modelData.identity
                            color: modelData.current ? Theme.highlightColor : Theme.primaryColor
                            truncationMode: TruncationMode.Fade
                            width: parent.width - stateLabel.width - Theme.paddingMedium
                        }
                        Label {
                            id: stateLabel
                            text: modelData.current ? (modelData.playing ? "active · playing" : "active")
                                                    : (modelData.playing ? "playing" : "")
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: Theme.secondaryColor
                        }
                    }
                }
            }

            SectionHeader { text: "Preferred app to launch" }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: "Opened when you press Play in the car and no music player is running."
            }

            ListItem {
                contentHeight: Theme.itemSizeSmall
                onClicked: {
                    coachman.musicApp = ""
                    pageStack.pop()
                }
                Label {
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Any active player (don't auto-launch)"
                    color: coachman.musicApp.length === 0 ? Theme.highlightColor : Theme.primaryColor
                }
            }

            Repeater {
                model: page.installedApps
                delegate: ListItem {
                    contentHeight: Theme.itemSizeMedium
                    onClicked: {
                        coachman.musicApp = modelData.package
                        pageStack.pop()
                    }
                    Column {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        Label {
                            text: modelData.name
                            color: coachman.musicApp === modelData.package ? Theme.highlightColor : Theme.primaryColor
                            truncationMode: TruncationMode.Fade
                            width: parent.width
                        }
                        Label {
                            text: modelData.package
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: Theme.secondaryColor
                            truncationMode: TruncationMode.Fade
                            width: parent.width
                        }
                    }
                }
            }
        }
        VerticalScrollDecorator {}
    }
}
