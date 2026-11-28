import QtQuick
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.App

// The folder a dropped file lands in, chosen by walking the phone rather than by typing a path.
// The value lives in the settings catalog, so the row keeps the per-phone override and the reset
// behaviour every other setting has.
SettingRow {
    id: row

    readonly property string shownFolder: {
        const stored = row.value
        const text = stored === undefined ? "" : String(stored)
        return text === "" ? "/sdcard/Download/gamescrcpy" : text
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: choose.left
        anchors.rightMargin: Theme.space.sm
        textFormat: Text.PlainText
        text: row.shownFolder
        color: Theme.colors.textSecondary
        font.pixelSize: Theme.type.caption.size
        elide: Text.ElideMiddle
        width: Math.min(implicitWidth, Theme.size.readableWidth / 3)
    }

    Button {
        id: choose

        objectName: "chooseDropFolder"
        text: qsTr("Change…")
        // The default folder may not exist on the phone yet (nothing has been dropped there), so the
        // browser starts one level up from it rather than on a folder that cannot be listed.
        onClicked: picker.start(DeviceManager.folderPhoneFor(row.device),
                                row.value === undefined || String(row.value) === "" ? "/sdcard/Download"
                                                                                   : row.shownFolder)
    }

    PhoneFolderPicker {
        id: picker

        onFolderChosen: folder => {
            if (!row.commit(folder))
                console.warn("could not save the drop folder")
        }
    }
}
