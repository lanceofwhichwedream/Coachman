import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    id: page
    property var devices: coachman.pairedDevices()

    SilicaListView {
        anchors.fill: parent
        model: page.devices

        PullDownMenu {
            MenuItem {
                text: "Refresh"
                onClicked: page.devices = coachman.pairedDevices()
            }
        }

        header: Column {
            width: parent.width
            PageHeader { title: "Cars for auto-USB" }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: "Select your paired car Bluetooth devices. Coachman enables wired USB when any selected car connects and hands USB back to usb-moded when it disconnects."
            }
        }

        delegate: TextSwitch {
            property bool selected: coachman.autoUsbDevices.indexOf(modelData.path) >= 0
            text: modelData.name || modelData.address
            description: modelData.address + (modelData.connected ? " · connected" : "")
            checked: selected
            automaticCheck: false
            onClicked: coachman.toggleAutoUsbDevice(modelData.path, modelData.name || modelData.address)
        }

        ViewPlaceholder {
            enabled: page.devices.length === 0
            text: "No paired devices"
            hintText: "Pair with your car in Settings → Bluetooth"
        }
    }
}
