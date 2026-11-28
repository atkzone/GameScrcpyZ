pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.App

Dialog {
    id: dialog

    objectName: "folderSyncDialog"
    title: qsTr("Add a folder pair")
    acceptText: qsTr("Add")

    // Empty when the pair was added, otherwise the sentence to show the user.
    signal added(string message)

    property string serial: ""
    property string localFolder: ""
    property string remoteFolder: "/sdcard/DCIM"
    property string pairLabel: ""
    property string problem: ""
    // Set by a caller that already knows which phone and which folder the user meant, such as the
    // files page: the dialog then only asks for the other side.
    property string presetSerial: ""
    property string presetRemote: ""
    readonly property var serials: DeviceManager.onlineSerials
    readonly property bool ready: localFolder !== "" && serial !== "" && remoteFolder.trim() !== ""

    function start() {
        dialog.problem = ""
        dialog.localFolder = ""
        dialog.pairLabel = ""
        dialog.remoteFolder = dialog.presetRemote !== "" ? dialog.presetRemote : "/sdcard/DCIM"
        dialog.serial = dialog.presetSerial !== ""
                          ? dialog.presetSerial
                          : (dialog.serials.length > 0 ? dialog.serials[0] : "")
        dialog.open()
    }

    function submit() {
        if (!dialog.ready)
            return
        const message = FolderSync.addPair(dialog.localFolder, dialog.remoteFolder, dialog.pairLabel,
                                           dialog.serial)
        if (message === "") {
            dialog.close()
            dialog.added("")
        } else {
            dialog.problem = message
        }
    }

    footer: Item {
        implicitHeight: buttons.implicitHeight + 2 * Theme.space.xl

        Row {
            id: buttons

            anchors.right: parent.right
            anchors.rightMargin: Theme.space.xxl
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.sm

            Button {
                objectName: "reject"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }

            Button {
                objectName: "accept"
                tone: "primary"
                text: qsTr("Add")
                enabled: dialog.ready
                onClicked: dialog.submit()
            }
        }
    }

    Column {
        width: dialog.availableWidth
        spacing: Theme.space.md

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Phone")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
        }

        Select {
            objectName: "syncPhone"
            width: parent.width
            model: dialog.serials
            enabled: dialog.serials.length > 0
            currentIndex: Math.max(0, dialog.serials.indexOf(dialog.serial))
            onActivated: index => dialog.serial = dialog.serials[index]
        }

        InlineAlert {
            width: parent.width
            visible: dialog.serials.length === 0
            tone: "warn"
            title: qsTr("No phone is connected")
            detail: qsTr("Connect or pair a phone in Devices first; a pair belongs to one phone.")
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Folder on this computer")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
        }

        Row {
            width: parent.width
            spacing: Theme.space.sm

            TextField {
                id: localField

                objectName: "syncLocalFolder"
                width: parent.width - chooseLocal.width - parent.spacing
                readOnly: true
                text: dialog.localFolder
                placeholderText: qsTr("Choose a folder")
                Accessible.name: qsTr("Folder on this computer")
            }

            Button {
                id: chooseLocal

                objectName: "syncChooseLocal"
                text: qsTr("Choose")
                onClicked: folderPicker.open()
            }
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Folder on the phone")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
        }

        Row {
            width: parent.width
            spacing: Theme.space.sm

            TextField {
                objectName: "syncRemoteFolder"
                width: parent.width - chooseRemote.width - parent.spacing
                readOnly: true
                text: dialog.remoteFolder
                placeholderText: qsTr("Choose a folder")
                Accessible.name: qsTr("Folder on the phone")
            }

            Button {
                id: chooseRemote

                objectName: "syncChooseRemote"
                text: qsTr("Change…")
                onClicked: remotePicker.start(dialog.serial, dialog.remoteFolder)
            }
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Name (optional)")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
        }

        TextField {
            objectName: "syncPairName"
            width: parent.width
            text: dialog.pairLabel
            placeholderText: qsTr("Pictures")
            maximumLength: 64
            selectByMouse: true
            errorText: dialog.problem
            Accessible.name: qsTr("Name")
            onTextEdited: {
                dialog.pairLabel = text
                dialog.problem = ""
            }
            onAccepted: dialog.submit()
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Both sides are kept in step. A file deleted on one side is moved into "
                       + ".gamescrcpy-sync inside the folder rather than lost.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }
    }

    FolderDialog {
        id: folderPicker

        title: qsTr("Choose the folder to keep in step")
        onAccepted: {
            let path = folderPicker.selectedFolder.toString()
            if (path.startsWith("file:///"))
                path = path.slice(8)
            dialog.localFolder = decodeURIComponent(path)
            dialog.problem = ""
        }
    }

    PhoneFolderPicker {
        id: remotePicker

        onFolderChosen: folder => {
            dialog.remoteFolder = folder
            dialog.problem = ""
        }
    }
}
