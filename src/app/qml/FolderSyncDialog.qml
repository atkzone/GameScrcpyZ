pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.App

Dialog {
    id: dialog

    objectName: "folderSyncDialog"
    title: dialog.editing ? qsTr("Change the folder pair") : qsTr("Add a folder pair")
    acceptText: dialog.editing ? qsTr("Save") : qsTr("Add")

    // Empty when the pair was added or changed, otherwise the sentence to show the user. The name is
    // old, but "saved" would have to be told apart from "added" by every caller for no reason.
    signal added(string message)

    // The pair being changed. Empty while adding one: the same dialog does both, because the fields
    // are the same and "change" is the add form with the answers already in it.
    property string editingId: ""
    readonly property bool editing: editingId !== ""

    property string serial: ""
    property string localFolder: ""
    property string remoteFolder: "/sdcard/DCIM"
    property string pairLabel: ""
    property string problem: ""
    // Set by a caller that already knows which phone and which folder the user meant, such as the
    // files page: the dialog then only asks for the other side.
    property string presetSerial: ""
    property string presetRemote: ""
    // A pair may point at a phone that is switched off or out of reach right now; it still belongs in
    // the list, otherwise changing that pair's folders would silently move it to another phone.
    readonly property var serials: {
        const online = DeviceManager.onlineSerials
        if (dialog.serial === "" || online.indexOf(dialog.serial) >= 0)
            return online
        return [dialog.serial].concat(online)
    }
    readonly property var devices: dialog.serials.map(each => ({
        serial: each,
        label: DeviceManager.deviceName(each)
    }))
    readonly property bool ready: localFolder !== "" && serial !== "" && remoteFolder.trim() !== ""

    function start() {
        dialog.problem = ""
        dialog.editingId = ""
        dialog.localFolder = ""
        dialog.pairLabel = ""
        dialog.remoteFolder = dialog.presetRemote !== "" ? dialog.presetRemote : "/sdcard/DCIM"
        dialog.serial = dialog.presetSerial !== ""
                          ? dialog.presetSerial
                          : (dialog.serials.length > 0 ? dialog.serials[0] : "")
        dialog.open()
    }

    // Fills the same fields from the pair the page is showing. Everything the dialog does not ask for
    // -- direction, policies, filters, whether it is switched on -- is left alone by the service.
    function startEditing(id) {
        const index = FolderSync.pairs.findIndex(each => each.id === id)
        if (index < 0)
            return
        const pair = FolderSync.pairs[index]
        dialog.problem = ""
        dialog.editingId = id
        dialog.serial = pair.serial
        dialog.localFolder = pair.local
        dialog.remoteFolder = pair.remote
        dialog.pairLabel = pair.name
        dialog.open()
    }

    function submit() {
        if (!dialog.ready)
            return
        const message = dialog.editing
                          ? FolderSync.updatePairTarget(dialog.editingId, dialog.pairLabel,
                                                       dialog.localFolder, dialog.remoteFolder,
                                                       dialog.serial)
                          : FolderSync.addPair(dialog.localFolder, dialog.remoteFolder, dialog.pairLabel,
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
                text: dialog.acceptText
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
            model: dialog.devices
            textRole: "label"
            enabled: dialog.serials.length > 0
            currentIndex: Math.max(0, dialog.serials.indexOf(dialog.serial))
            onActivated: index => dialog.serial = dialog.devices[index].serial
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
            visible: dialog.editing
            text: qsTr("Everything else about this pair stays as it is: direction, policies and "
                       + "filters. Pointing it at another folder starts it over, so the next run "
                       + "compares the two folders afresh instead of treating one as deleted.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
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

        allowDeviceChange: true
        onFolderChosen: folder => {
            // The walk can switch phones, and the pair follows the phone the folder was found on.
            dialog.serial = remotePicker.serial
            dialog.remoteFolder = folder
            dialog.problem = ""
        }
    }
}
