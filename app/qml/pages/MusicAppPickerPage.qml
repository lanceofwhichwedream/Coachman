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

            PageHeader { title: "Music apps" }

            SectionHeader { text: "In-car switcher" }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: "Checked apps appear in the car Music screen so you can switch or launch them from the dashboard without touching the phone. Running players are always shown."
            }

            Repeater {
                model: page.installedApps
                delegate: TextSwitch {
                    text: modelData.name
                    description: modelData.package.indexOf("desktop:") === 0 ? "Sailfish OS app" : modelData.package
                    checked: coachman.carMusicApps.indexOf(modelData.package) >= 0
                    automaticCheck: false
                    onClicked: coachman.toggleCarMusicApp(modelData.package)
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                visible: page.installedApps.length === 0
                text: "No apps found. Any running Sailfish or Android MPRIS player will still appear in the car."
            }

            SectionHeader { text: "Default app when pressing Play" }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: "Opened when you press Play in the car and nothing is playing yet."
            }

            ListItem {
                contentHeight: Theme.itemSizeSmall
                onClicked: coachman.musicApp = ""
                Label {
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    text: "None (pick from car screen)"
                    color: coachman.musicApp.length === 0 ? Theme.highlightColor : Theme.primaryColor
                }
            }

            Repeater {
                model: page.installedApps
                delegate: ListItem {
                    contentHeight: Theme.itemSizeSmall
                    onClicked: coachman.musicApp = modelData.package
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name
                        color: coachman.musicApp === modelData.package ? Theme.highlightColor : Theme.primaryColor
                        truncationMode: TruncationMode.Fade
                    }
                }
            }
        }
        VerticalScrollDecorator {}
    }
}
