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

    readonly property bool atRoot: path === "/" || path === ""

    signal folderChosen(string folder)

    function start(phone, folder) {
        picker.serial = phone
        picker.problem = phone === "" ? qsTr("Connect the phone first") : ""
        picker.folders = []
        picker.open()
        picker.browse(folder === "" ? "/sdcard" : folder)
    }

    function browse(folder) {
        if (picker.serial === "")
            return
        picker.path = folder
        picker.busy = true
        picker.problem = ""
        picker.ticket = DeviceManager.listPhoneFolders(picker.serial, folder)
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
            model: picker.folders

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
            visible: !picker.busy && picker.folders.length === 0 && picker.problem === ""
            text: qsTr("No folder inside this one. Use it, or go up.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }
    }
}
