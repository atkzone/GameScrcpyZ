pragma ComponentBehavior: Bound

import QtQuick
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// A folder on the phone, chosen by walking the phone's own folders rather than by typing a path.
// Every path setting in this app is picked and not typed: a typed `/sdcard/Download` with a stray
// capital or a missing slash fails much later, inside a copy that has already started.
Dialog {
    id: picker

    objectName: "phoneFolderPicker"
    title: qsTr("Choose a folder on the phone")
    acceptText: qsTr("Use this folder")
    rejectText: qsTr("Cancel")

    property string serial: ""
    property string path: "/sdcard"
    property var folders: []
    property string problem: ""
    property int ticket: 0
    property bool busy: false
    // Searching the folder list uses the files page syntax; a query that names nothing keeps all.
    property string query: ""
    // Folder sync can point a pair at any connected phone, so it lets the walk change phones here.
    property bool allowDeviceChange: false

    readonly property bool atRoot: path === "/" || path === ""
    readonly property var serials: {
        const online = DeviceManager.onlineSerials
        if (picker.serial === "" || online.indexOf(picker.serial) >= 0)
            return online
        return [picker.serial].concat(online)
    }
    readonly property var devices: picker.serials.map(each => ({
        serial: each,
        label: DeviceManager.deviceName(each)
    }))
    readonly property var shownFolders: picker.query.trim() === ""
            ? picker.folders
            : picker.folders.filter(entry => FileSearch.matches(picker.query, entry.name))

    signal folderChosen(string folder)

    function start(phone, folder) {
        picker.serial = phone
        picker.problem = phone === "" ? qsTr("Connect the phone first") : ""
        picker.folders = []
        picker.query = ""
        picker.open()
        picker.browse(folder === "" ? "/sdcard" : folder)
    }

    function browse(folder) {
        if (picker.serial === "")
            return
        if (folder !== picker.path)
            picker.query = ""
        picker.path = folder
        picker.busy = true
        picker.problem = ""
        picker.ticket = DeviceManager.listPhoneFolders(picker.serial, folder)
    }

    function switchDevice(serial) {
        if (serial === "" || serial === picker.serial)
            return
        picker.serial = serial
        picker.problem = ""
        picker.folders = []
        picker.query = ""
        const remembered = FilePanes.rememberedFolderFor(serial)
        picker.browse(remembered !== "" ? remembered : "/sdcard")
    }

    function up() {
        if (picker.atRoot)
            return
        const cut = picker.path.lastIndexOf("/")
        picker.browse(cut <= 0 ? "/" : picker.path.substring(0, cut))
    }

    Connections {
        target: DeviceManager

        function onPhoneFoldersListed(requestId, path, folders, problem) {
            if (requestId !== picker.ticket)
                return
            picker.busy = false
            picker.folders = folders
            picker.problem = problem
        }
    }

    onAccepted: picker.folderChosen(picker.path)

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
                onClicked: picker.reject()
            }

            Button {
                objectName: "accept"
                tone: "primary"
                text: qsTr("Use this folder")
                enabled: picker.problem === "" && picker.serial !== ""
                onClicked: picker.accept()
            }
        }
    }

    Column {
        width: picker.availableWidth
        spacing: Theme.space.sm

        Row {
            width: parent.width
            spacing: Theme.space.sm

            Button {
                objectName: "phoneFolderUp"
                iconName: "go-up"
                tone: "ghost"
                enabled: !picker.atRoot
                toolTip: qsTr("One folder up")
                Accessible.name: qsTr("One folder up")
                onClicked: picker.up()
            }

            Text {
                objectName: "phoneFolderPath"
                width: parent.width - Theme.size.control
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: picker.path
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.mono.size
                font.family: Theme.type.monoFamily
                elide: Text.ElideMiddle
            }
        }

        Text {
            width: parent.width
            visible: picker.allowDeviceChange && picker.serials.length > 1
            textFormat: Text.PlainText
            text: qsTr("Phone")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.caption.size
        }

        Select {
            objectName: "phoneFolderDevice"
            width: parent.width
            visible: picker.allowDeviceChange && picker.serials.length > 1
            model: picker.devices
            textRole: "label"
            currentIndex: Math.max(0, picker.serials.indexOf(picker.serial))
            onActivated: index => picker.switchDevice(picker.devices[index].serial)
        }

        SearchField {
            objectName: "phoneFolderSearch"
            width: parent.width
            placeholderText: qsTr("Search folders")
            text: picker.query
            onTextChanged: picker.query = text
            Keys.onEscapePressed: {
                if (text !== "") {
                    picker.query = ""
                } else {
                    picker.reject()
                }
            }
        }

        InlineAlert {
            width: parent.width
            visible: picker.problem !== ""
            tone: "warn"
            title: qsTr("This folder cannot be read")
            detail: picker.problem
        }

        ListView {
            id: list

            objectName: "phoneFolderList"
            width: parent.width
            height: Theme.size.listItem * 6
            clip: true
            spacing: Theme.space.xxs
            boundsBehavior: Flickable.StopAtBounds
            model: picker.shownFolders

            delegate: Item {
                id: cell

                required property var modelData

                width: ListView.view.width
                height: Theme.size.listItem

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius.md
                    color: tap.containsMouse ? Theme.colors.stateHover : "transparent"
                }

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space.sm
                    anchors.rightMargin: Theme.space.sm
                    spacing: Theme.space.sm

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "folder-open"
                        size: Theme.type.caption.size
                        color: Theme.colors.textSecondary
                    }

                    Text {
                        width: parent.width - parent.spacing - Theme.type.caption.size
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: cell.modelData.name
                        color: Theme.colors.textPrimary
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    id: tap

                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: picker.browse(cell.modelData.path)
                }
            }
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            visible: !picker.busy && picker.shownFolders.length === 0 && picker.problem === ""
            text: picker.query.trim() !== "" && picker.folders.length > 0
                  ? qsTr("No folder matches this search.")
                  : qsTr("No folder inside this one. Use it, or go up.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }
    }
}
