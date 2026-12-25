pragma ComponentBehavior: Bound

import QtQuick
import GameScrcpy.Controls
import GameScrcpy.App

// One entry per connected phone in a file manager device menu. The menu is handed in so each
// entry can be added where the menu wants it, the same way ConvertMenuItems does it.
Instantiator {
    id: items

    required property Menu menu
    required property var serials
    required property string current

    signal picked(string serial)

    model: items.serials.length

    delegate: MenuItem {
        id: choice

        required property int index
        readonly property string serial: items.serials[choice.index] ?? ""

        objectName: "filesDeviceChoice"
        choice: true
        chosen: choice.serial === items.current
        iconName: "smartphone"
        text: DeviceManager.deviceName(choice.serial)
        onTriggered: items.picked(choice.serial)
    }

    onObjectAdded: (index, object) => items.menu.addItem(object)
    onObjectRemoved: (index, object) => items.menu.removeItem(object)
}
