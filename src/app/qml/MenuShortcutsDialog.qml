pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.App

// The keys of one module, gathered where the actions are. The file menu and the sync board both
// open it, so a key gets set in the place where it turned out to be missing -- and the list is the
// same one the settings page builds, so the two cannot disagree about what a key is.
Dialog {
    id: dialog

    objectName: "menuShortcutsDialog"
    title: dialog.heading
    acceptText: qsTr("Done")
    rejectText: qsTr("Close")
    width: Theme.size.dialogWidth

    property string heading: ""
    // The module whose commands are listed: "files" or "sync".
    property string scope: ""

    function start(name: string, which: string) {
        dialog.heading = name
        dialog.scope = which
        dialog.open()
    }

    ShortcutModel {
        id: entries

        scope: dialog.scope
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space.sm

        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: qsTr("Press Change and then the keys. A key that another action in this module "
                       + "already answers to is named before it is taken over.")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
            wrapMode: Text.Wrap
        }

        ListView {
            id: rows

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 320)
            clip: true
            model: entries
            spacing: Theme.space.xxs

            delegate: ShortcutRow {
                required property int index
                required property bool editable

                width: rows.width
                objectName: "menuShortcutRow_" + commandId
                divider: true
                readOnly: !editable
            }
        }

        Text {
            Layout.fillWidth: true
            visible: entries.count === 0
            textFormat: Text.PlainText
            text: qsTr("This module has no keys to set.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.caption.size
            wrapMode: Text.Wrap
        }
    }
}
