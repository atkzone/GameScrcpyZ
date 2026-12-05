pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// Quick paths: folders a selection can be sent to in one go. The dialog both manages the list and,
// opened from the file menu, acts as the picker for it -- one list, so what can be chosen and what
// can be edited never drift apart. The chords themselves are set on the shortcut page, next to the
// file manager's other keys.
Dialog {
    id: dialog

    objectName: "quickTargetsDialog"
    title: dialog.mode === "move" ? qsTr("Quick move to")
           : dialog.mode === "copy" ? qsTr("Quick copy to")
                                    : qsTr("Quick paths")
    acceptText: qsTr("Done")
    rejectText: qsTr("Close")
    width: Theme.size.dialogWidth

    // Empty manages the list; "move" or "copy" picks a destination for what the list has selected.
    property string mode: ""
    property string problem: ""
    property string draft: ""
    // Read when the dialog opens: an invokable read in a binding would not follow the folder, and a
    // stale path here would add the folder the page was on last time.
    property string here: ""

    readonly property var rows: {
        const all = QuickTargets.targets
        if (dialog.mode === "")
            return all
        return all.filter(row => row.move === (dialog.mode === "move"))
    }
    readonly property var selected: FilePanes.split ? (FilePanes.focus === 1 ? FilePanes.secondPane
                                                                             : FilePanes.firstPane)
                                                    : FilePanes.firstPane
    readonly property int picked: selected !== null ? selected.selectedCount : 0
    // The phone the picker walks: the pane under the keyboard, which is where the selection came
    // from.
    readonly property string phone: selected !== null ? selected.serial : ""

    function start(which: string) {
        dialog.mode = which
        dialog.problem = ""
        dialog.draft = ""
        dialog.here = FilePanes.activePath()
        dialog.open()
    }

    function addPath(path: string, move: bool) {
        const problem = QuickTargets.add(path, move)
        dialog.problem = problem
        if (problem === "")
            dialog.draft = ""
    }

    function use(row) {
        if (dialog.picked === 0) {
            dialog.problem = qsTr("Pick something in the file list first")
            return
        }
        FilePanes.quickSend(row.id)
        dialog.close()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space.sm

        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: dialog.mode === ""
                ? qsTr("Folders you send files to without opening them. Each one can have its own key "
                       + "on the shortcut page.")
                : qsTr("Where should %n selected item(s) go?", "", dialog.picked)
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
            wrapMode: Text.Wrap
        }

        ListView {
            id: rows

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 260)
            clip: true
            model: dialog.rows
            spacing: Theme.space.xxs

            delegate: Rectangle {
                id: targetRow

                required property var modelData

                width: rows.width
                height: Theme.size.listItemTall
                radius: Theme.radius.sm
                color: rowMouse.containsMouse ? Theme.colors.stateHover : "transparent"

                Icon {
                    id: modeIcon

                    anchors.left: parent.left
                    anchors.leftMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    name: targetRow.modelData.move ? "scissors" : "copy"
                    size: Theme.size.iconSmall
                    color: Theme.colors.textTertiary
                }

                Column {
                    anchors.left: modeIcon.right
                    anchors.leftMargin: Theme.space.sm
                    anchors.right: keysRow.left
                    anchors.rightMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space.xxs

                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: targetRow.modelData.title
                        color: Theme.colors.textPrimary
                        font.pixelSize: Theme.type.body.size
                        elide: Text.ElideRight
                    }

                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: targetRow.modelData.path
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideMiddle
                    }
                }

                Row {
                    id: keysRow

                    anchors.right: parent.right
                    anchors.rightMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space.xxs

                    Repeater {
                        model: targetRow.modelData.caps

                        delegate: Keycap {
                            required property string modelData

                            text: modelData
                        }
                    }

                    Button {
                        visible: dialog.mode === "" && targetRow.modelData.keys === ""
                        tone: "ghost"
                        small: true
                        iconName: "keyboard"
                        text: qsTr("No key yet")
                        toolTip: qsTr("Set one in Settings, Keyboard shortcuts")
                        onClicked: dialog.problem = qsTr("Keys are set under Settings → Keyboard shortcuts")
                    }

                    Button {
                        visible: dialog.mode === ""
                        tone: "ghost"
                        small: true
                        iconName: "x"
                        toolTip: qsTr("Take this folder off the list")
                        Accessible.name: toolTip
                        onClicked: dialog.problem = QuickTargets.remove(targetRow.modelData.id)
                    }
                }

                MouseArea {
                    id: rowMouse

                    anchors.fill: parent
                    enabled: dialog.mode !== ""
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    // Behind the delete button, which takes its own clicks first.
                    z: -1
                    onClicked: dialog.use(targetRow.modelData)
                }
            }

            Text {
                anchors.centerIn: parent
                visible: rows.count === 0
                textFormat: Text.PlainText
                text: dialog.mode === "" ? qsTr("No quick paths yet") : qsTr("Nothing here for this action yet")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.sm

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.size.control
                radius: Theme.radius.sm
                color: Theme.colors.bgSunken
                border.width: Theme.size.stroke
                border.color: pathField.activeFocus ? Theme.colors.accentLine : Theme.colors.strokeSubtle

                TextField {
                    id: pathField

                    objectName: "quickPathField"
                    anchors.fill: parent
                    anchors.margins: Theme.space.xs
                    placeholderText: qsTr("A folder on the phone, such as /sdcard/DCIM")
                    text: dialog.draft
                    onTextEdited: dialog.draft = text
                }
            }

            // The path is on the phone, so this walks the phone: the folders worth keeping are
            // rarely the ones whose names can be typed from memory.
            Button {
                objectName: "quickBrowse"
                tone: "ghost"
                small: true
                iconName: "folder-search"
                toolTip: qsTr("Browse for a folder on the phone")
                Accessible.name: qsTr("Browse for a folder on the phone")
                enabled: dialog.phone !== ""
                onClicked: quickPicker.start(dialog.phone,
                                             dialog.draft.trim() !== "" ? dialog.draft : dialog.here)
            }
        }

        // Two rows of two, so the four long labels stop pushing each other out of the dialog.
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            rowSpacing: Theme.space.sm
            columnSpacing: Theme.space.sm

            Button {
                objectName: "quickAddMove"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                tone: "ghost"
                small: true
                iconName: "scissors"
                text: qsTr("Add as move")
                enabled: dialog.draft.trim() !== ""
                onClicked: dialog.addPath(dialog.draft, true)
            }

            Button {
                objectName: "quickAddCopy"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                tone: "ghost"
                small: true
                iconName: "copy"
                text: qsTr("Add as copy")
                enabled: dialog.draft.trim() !== ""
                onClicked: dialog.addPath(dialog.draft, false)
            }

            Button {
                objectName: "quickAddHereMove"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                tone: "ghost"
                small: true
                iconName: "plus"
                text: qsTr("This folder, as move")
                enabled: dialog.here !== ""
                onClicked: dialog.addPath(dialog.here, true)
            }

            Button {
                objectName: "quickAddHereCopy"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                tone: "ghost"
                small: true
                iconName: "plus"
                text: qsTr("This folder, as copy")
                enabled: dialog.here !== ""
                onClicked: dialog.addPath(dialog.here, false)
            }
        }

        Text {
            Layout.fillWidth: true
            visible: dialog.problem !== ""
            textFormat: Text.PlainText
            text: dialog.problem
            color: Theme.colors.warningText
            font.pixelSize: Theme.type.caption.size
            wrapMode: Text.Wrap
        }
    }

    PhoneFolderPicker {
        id: quickPicker

        objectName: "quickFolderPicker"
        onFolderChosen: folder => dialog.draft = folder
    }
}
