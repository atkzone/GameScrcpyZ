pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

Item {
    id: page

    required property string serial
    readonly property string selected: AppCatalog.current
    readonly property string selectedLabel: AppCatalog.currentApp.label ?? ""
    readonly property int iconSize: Theme.size.iconHero + Theme.space.md
    readonly property int cellMinimum: Theme.size.componentTile + Theme.space.x3l
    // What the phone says about an app being switched on is not the same as the app being startable:
    // an app installed but never opened reports itself disabled and starts anyway. The phone decides
    // when it is asked, so the launch entries stay reachable and a refusal comes back as a message.
    readonly property bool canLaunch: selected !== "" && (AppCatalog.ready || AppCatalog.stale)
    readonly property bool canManage: selected !== "" && AppCatalog.ready && !AppCatalog.busy
    // Read so the menu's wording follows the saved profiles: a binding does not notice a change made
    // inside an invokable on its own.
    readonly property int profileCount: AppCatalog.profileCount

    signal back()

    function choose(packageName: string) {
        AppCatalog.current = packageName
    }

    function launch(independent, tablet) {
        const onTablet = tablet === true
        if (!canLaunch || (independent && !AppCatalog.independentDisplays))
            return
        AppCatalog.launch(selected, independent, onTablet)
        notice.show(!independent ? qsTr("Starting %1 on the phone").arg(selectedLabel)
                     : onTablet ? qsTr("Opening %1 on a tablet-sized display").arg(selectedLabel)
                                : qsTr("Opening %1 on an independent display").arg(selectedLabel), "info")
    }

    // The app is switched off on the phone: say so up front rather than letting the start fail.
    readonly property bool canEnable: AppCatalog.currentApp.enable === true

    function enableAndLaunch(independent, tablet) {
        const onTablet = tablet === true
        if (!canLaunch || !canEnable || (independent && !AppCatalog.independentDisplays))
            return
        AppCatalog.enableAndLaunch(selected, independent, onTablet)
        notice.show(qsTr("Enabling %1, then starting it").arg(selectedLabel), "info")
    }

    function castPinned(packageName: string) {
        AppCatalog.current = packageName
        appMenu.popup()
    }

    // One window per selected app, all at once: several apps can be watched side by side, each on a
    // display of its own, so switching between them on the phone is not needed.
    function castChecked(tablet) {
        const packages = AppCatalog.checkedPackages()
        if (packages.length === 0)
            return
        for (let i = 0; i < packages.length; ++i)
            AppCatalog.launch(packages[i], true, tablet === true)
        notice.show(qsTr("Opening %n app(s), one window each", "", packages.length), "info")
    }

    function act(action: string, batch: bool) {        const plan = AppCatalog.plan(action, batch)
        if ((plan.count ?? 0) === 0)
            return
        if (plan.confirm === true) {
            confirmDialog.plan = plan
            confirmDialog.open()
        } else {
            AppCatalog.run(action, plan.packages)
        }
    }

    function apksIn(urls: list<url>): int {
        let found = 0
        for (let i = 0; i < urls.length; ++i) {
            const text = urls[i].toString()
            if (text.startsWith("file:") && text.toLowerCase().endsWith(".apk"))
                ++found
        }
        return found
    }

    onSerialChanged: AppCatalog.open(serial)
    Component.onCompleted: AppCatalog.open(serial)
    Component.onDestruction: AppCatalog.close()

    Row {
        id: crumbs

        x: Theme.size.panelPaddingH - Theme.space.md
        y: Theme.size.panelPaddingV - Theme.space.sm
        spacing: Theme.space.xs

        Button {
            objectName: "appsBack"
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "arrow-left"
            text: qsTr("Devices")
            onClicked: page.back()
        }

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: Theme.size.iconSmall
            color: Theme.colors.textTertiary
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: AppCatalog.phoneName
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.label.size
        }

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: Theme.size.iconSmall
            color: Theme.colors.textTertiary
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: qsTr("Apps")
            color: Theme.colors.textPrimary
            font.pixelSize: Theme.type.label.size
            font.weight: Font.Medium
        }
    }

    Row {
        id: header

        x: Theme.size.panelPaddingH
        anchors.top: crumbs.bottom
        anchors.topMargin: Theme.space.sm
        spacing: Theme.space.lg

        Text {
            id: title

            textFormat: Text.PlainText
            text: qsTr("Apps")
            color: Theme.colors.textPrimary
            font.pixelSize: Theme.type.display.size
            font.weight: Theme.type.display.weight
        }

        Text {
            objectName: "appCounts"
            anchors.baseline: title.baseline
            visible: AppCatalog.activity !== "" || AppCatalog.total > 0
            textFormat: Text.PlainText
            text: AppCatalog.activity !== "" ? AppCatalog.activity
                                             : qsTr("%n app(s)", "", AppCatalog.total) + " · "
                                               + qsTr("%n game(s)", "", AppCatalog.games)
            color: AppCatalog.activity !== "" ? Theme.colors.textSecondary : Theme.colors.textTertiary
            font.pixelSize: Theme.type.body.size
        }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.verticalCenter: header.verticalCenter
        spacing: Theme.space.sm

        SearchField {
            objectName: "appSearch"
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.size.fieldWidth + Theme.space.xl
            placeholderText: qsTr("Search apps or package names")
            onTextChanged: AppCatalog.query = text
            Keys.onEscapePressed: clear()
        }

        Button {
            objectName: "installApkButton"
            anchors.verticalCenter: parent.verticalCenter
            visible: !AppCatalog.selecting
            iconName: "import"
            text: qsTr("Install APK…")
            enabled: AppCatalog.ready
            onClicked: apkDialog.open()
        }

        Button {
            objectName: "selectButton"
            anchors.verticalCenter: parent.verticalCenter
            visible: !AppCatalog.selecting
            iconName: "circle-check"
            text: qsTr("Select")
            enabled: AppCatalog.ready && AppCatalog.total > 0
            onClicked: AppCatalog.selecting = true
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: !AppCatalog.selecting
            spacing: Theme.size.stroke

            Button {
                objectName: "launchButton"
                tone: "primary"
                joined: "start"
                text: qsTr("Launch")
                enabled: page.canLaunch
                onClicked: page.launch(false)
            }

            Button {
                id: launchMore

                objectName: "launchMenuButton"
                tone: "primary"
                joined: "end"
                iconName: "chevron-down"
                description: qsTr("More actions")
                enabled: page.canLaunch || page.canManage
                onClicked: launchMenu.open()

                Menu {
                    id: launchMenu

                    objectName: "launchMenu"
                    x: launchMore.width - width
                    y: launchMore.height + Theme.space.xs

                    MenuItem {
                        objectName: "launchHere"
                        iconName: "play"
                        text: qsTr("Launch")
                        enabled: page.canLaunch
                        onTriggered: page.launch(false)
                    }
                    MenuItem {
                        objectName: "launchIndependent"
                        iconName: "monitor-smartphone"
                        text: qsTr("Launch on an independent display")
                        enabled: page.canLaunch && AppCatalog.independentDisplays
                        onTriggered: page.launch(true)
                    }
                    MenuItem {
                        objectName: "launchTablet"
                        iconName: "layout-grid"
                        text: qsTr("Launch on a tablet-sized display")
                        description: qsTr("A wide display, so an app draws its tablet layout")
                        enabled: page.canLaunch && AppCatalog.independentDisplays
                        onTriggered: page.launch(true, true)
                    }
                    // Only for an app that is switched off on the phone: one click enables it and
                    // starts it, and the three entries above become usable afterwards.
                    MenuItem {
                        objectName: "launchEnableAndStart"
                        iconName: "power"
                        text: qsTr("Enable and start")
                        description: qsTr("The app is switched off on the phone; turn it on and start it")
                        visible: page.canEnable
                        height: visible ? implicitHeight : 0
                        enabled: page.canLaunch && page.canManage
                        onTriggered: page.enableAndLaunch(false)
                    }
                    MenuItem {
                        objectName: "pinApp"
                        iconName: "pin"
                        text: AppCatalog.currentPinned ? qsTr("Remove from favorites")
                                                       : qsTr("Add to favorites")
                        enabled: page.canLaunch
                        onTriggered: AppCatalog.togglePinned(AppCatalog.current)
                    }
                    MenuSeparator {
                    }
                    MenuItem {
                        objectName: "launchForceStop"
                        visible: AppCatalog.currentApp.forceStop === true
                        height: visible ? implicitHeight : 0
                        iconName: "square"
                        text: qsTr("Force stop")
                        enabled: page.canManage
                        onTriggered: page.act("forceStop", false)
                    }
                    MenuItem {
                        objectName: "launchDisable"
                        visible: AppCatalog.currentApp.disable === true
                        height: visible ? implicitHeight : 0
                        iconName: "power"
                        text: qsTr("Disable")
                        enabled: page.canManage
                        onTriggered: page.act("disable", false)
                    }
                    MenuItem {
                        objectName: "launchEnable"
                        visible: AppCatalog.currentApp.enable === true
                        height: visible ? implicitHeight : 0
                        iconName: "power"
                        text: qsTr("Enable")
                        enabled: page.canManage
                        onTriggered: page.act("enable", false)
                    }
                    MenuItem {
                        objectName: "launchClearData"
                        visible: AppCatalog.currentApp.clearData === true
                        height: visible ? implicitHeight : 0
                        iconName: "rotate-ccw"
                        text: qsTr("Clear data…")
                        enabled: page.canManage
                        onTriggered: page.act("clearData", false)
                    }
                    MenuItem {
                        objectName: "launchUninstall"
                        visible: AppCatalog.currentApp.uninstall === true
                        height: visible ? implicitHeight : 0
                        iconName: "trash-2"
                        danger: true
                        text: qsTr("Uninstall…")
                        enabled: page.canManage
                        onTriggered: page.act("uninstall", false)
                    }
                }
            }
        }
    }

    Tabs {
        id: tabs

        objectName: "appTabs"
        x: Theme.size.panelPaddingH
        anchors.top: header.bottom
        anchors.topMargin: Theme.space.lg
        model: [qsTr("All"), { text: qsTr("Games"), count: AppCatalog.games }, qsTr("System")]
        currentIndex: AppCatalog.filter
        onActivated: index => AppCatalog.filter = index
    }

    // The favourites: the same icon and name the grid shows, one tap to pick the app, a long press
    // then a sideways drag to change the order (kept for this phone), and the same right-click menu
    // the grid's tiles have.
    Item {
        id: favorites

        objectName: "favoritesBar"
        x: Theme.size.panelPaddingH
        anchors.top: tabs.bottom
        anchors.topMargin: Theme.space.md
        width: Math.max(0, Math.min(favoritesRow.width + favoritesLabel.width + Theme.space.sm,
                                    page.width - 2 * Theme.size.panelPaddingH))
        height: favorites.tileHeight
        visible: AppCatalog.pinned.length > 0 && !AppCatalog.selecting
        clip: true

        readonly property int tileWidth: Theme.size.iconHero + Theme.space.xl
        readonly property int tileHeight: Theme.size.iconHero + Theme.space.sm
                                          + Theme.type.caption.lineHeight + Theme.space.md
        readonly property int step: tileWidth + Theme.space.sm

        Text {
            id: favoritesLabel

            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: qsTr("Favorites")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.caption.size
        }

        Item {
            id: favoritesRow

            anchors.left: favoritesLabel.right
            anchors.leftMargin: Theme.space.sm
            anchors.verticalCenter: parent.verticalCenter
            width: AppCatalog.pinned.length === 0 ? 0
                                                  : AppCatalog.pinned.length * favorites.step - Theme.space.sm
            height: favorites.height

            Repeater {
                model: AppCatalog.pinned

                delegate: Item {
                    id: favoriteTile

                    required property var modelData
                    required property int index

                    objectName: "favoriteApp"
                    width: favorites.tileWidth
                    height: favorites.tileHeight
                    x: index * favorites.step + dragOffset
                    z: dragged ? 1 : 0

                    // A drag only moves the tile once a long press has armed it, so a plain press
                    // still picks the app and a scroll does not reorder the row by accident.
                    property real dragOffset: 0
                    property bool armed: false
                    property bool dragged: false
                    readonly property bool badIcon: favoritePicture.status === Image.Error
                                                    || (favoritePicture.status === Image.Ready
                                                        && favoritePicture.sourceSize.width <= 1)

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Theme.space.xxs
                        radius: Theme.radius.lg
                        color: favoriteTile.dragged ? Theme.colors.bgElevated
                                                    : favoriteHover.hovered ? Theme.colors.stateHover
                                                                            : "transparent"
                    }

                    Column {
                        y: Theme.space.md
                        width: parent.width
                        spacing: Theme.space.sm

                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Theme.size.iconHero
                            height: Theme.size.iconHero

                            Rectangle {
                                anchors.fill: parent
                                visible: favoritePicture.status !== Image.Ready || favoriteTile.badIcon
                                radius: Theme.radius.xl
                                color: Theme.colors.bgSunken
                                border.width: Theme.size.stroke
                                border.color: Theme.colors.strokeSubtle

                                Text {
                                    anchors.centerIn: parent
                                    visible: favoriteTile.badIcon && favoriteTile.modelData.label !== ""
                                    textFormat: Text.PlainText
                                    text: favoriteTile.modelData.label.charAt(0).toUpperCase()
                                    color: Theme.colors.textSecondary
                                    font.pixelSize: Theme.type.title.size
                                    font.weight: Font.DemiBold
                                }

                                Icon {
                                    anchors.centerIn: parent
                                    visible: !favoriteTile.badIcon || favoriteTile.modelData.label === ""
                                    name: "smartphone"
                                    size: Theme.size.icon
                                    color: Theme.colors.textTertiary
                                }
                            }

                            Image {
                                id: favoritePicture

                                anchors.fill: parent
                                source: favoriteTile.modelData.icon ?? ""
                                sourceSize: Qt.size(Theme.size.iconHero, Theme.size.iconHero)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                smooth: true
                                mipmap: true
                            }
                        }

                        Text {
                            width: parent.width - 2 * Theme.space.xxs
                            anchors.horizontalCenter: parent.horizontalCenter
                            horizontalAlignment: Text.AlignHCenter
                            textFormat: Text.PlainText
                            text: favoriteTile.modelData.label
                            elide: Text.ElideRight
                            color: Theme.colors.textPrimary
                            font.pixelSize: Theme.type.caption.size
                        }
                    }

                    HoverHandler {
                        id: favoriteHover
                    }

                    TapHandler {
                        acceptedButtons: Qt.LeftButton
                        onLongPressed: favoriteTile.armed = true
                        onTapped: page.castPinned(favoriteTile.modelData.package)
                    }

                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: {
                            page.choose(favoriteTile.modelData.package)
                            appMenu.popup()
                        }
                    }

                    DragHandler {
                        id: favoriteDrag

                        target: null
                        xAxis.enabled: true
                        yAxis.enabled: false

                        onActiveChanged: {
                            if (active) {
                                favoriteTile.dragged = favoriteTile.armed
                                return
                            }
                            if (favoriteTile.dragged) {
                                // Let go: the nearest slot is where it lands, and the row is rewritten.
                                const to = Math.max(0, Math.min(AppCatalog.pinned.length - 1,
                                                                Math.round(favoriteTile.x / favorites.step)))
                                if (to !== favoriteTile.index)
                                    AppCatalog.movePinned(favoriteTile.index, to)
                            }
                            favoriteTile.dragOffset = 0
                            favoriteTile.dragged = false
                            favoriteTile.armed = false
                        }
                        onTranslationChanged: {
                            if (active && favoriteTile.armed)
                                favoriteTile.dragOffset = translation.x
                        }
                    }
                }
            }
        }
    }

    InlineAlert {
        id: alert

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: favorites.visible ? favorites.bottom : tabs.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.md
        visible: AppCatalog.problem !== ""
        tone: "warn"
        title: AppCatalog.problem
        actionText: AppCatalog.canRetry ? qsTr("Try again") : ""
        onActionTriggered: AppCatalog.reload()
    }

    Item {
        id: selectionBar

        objectName: "selectionBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: alert.visible ? alert.bottom : tabs.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.md
        visible: AppCatalog.selecting
        height: Theme.size.control

        Row {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.sm

            Text {
                objectName: "selectionCount"
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("%n app(s) selected", "", AppCatalog.checkedCount)
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.label.size
                font.weight: Font.Medium
            }

            Button {
                objectName: "selectAll"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                text: qsTr("Select all")
                enabled: grid.count > 0
                onClicked: AppCatalog.checkAll()
            }

            Button {
                objectName: "selectNone"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                text: qsTr("Select none")
                enabled: AppCatalog.checkedCount > 0
                onClicked: AppCatalog.clearChecked()
            }
        }

        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.sm

            Button {
                id: castButton

                objectName: "batchCast"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                iconName: "monitor-smartphone"
                text: qsTr("Cast each…")
                enabled: AppCatalog.ready && AppCatalog.independentDisplays && AppCatalog.checkedCount > 0
                onClicked: castMenu.popup(castButton, castButton.width - castMenu.width, castButton.height)
            }

            Button {
                objectName: "batchForceStop"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                iconName: "square"
                text: qsTr("Force stop")
                enabled: AppCatalog.ready && !AppCatalog.busy && (AppCatalog.eligible.forceStop ?? 0) > 0
                onClicked: page.act("forceStop", true)
            }

            Button {
                objectName: "batchDisable"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                iconName: "power"
                text: qsTr("Disable")
                enabled: AppCatalog.ready && !AppCatalog.busy && (AppCatalog.eligible.disable ?? 0) > 0
                onClicked: page.act("disable", true)
            }

            Button {
                objectName: "batchEnable"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                iconName: "power"
                text: qsTr("Enable")
                enabled: AppCatalog.ready && !AppCatalog.busy && (AppCatalog.eligible.enable ?? 0) > 0
                onClicked: page.act("enable", true)
            }

            Button {
                objectName: "batchClearData"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                iconName: "rotate-ccw"
                text: qsTr("Clear data…")
                enabled: AppCatalog.ready && !AppCatalog.busy && (AppCatalog.eligible.clearData ?? 0) > 0
                onClicked: page.act("clearData", true)
            }

            Button {
                objectName: "batchUninstall"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "danger"
                iconName: "trash-2"
                text: qsTr("Uninstall…")
                enabled: AppCatalog.ready && !AppCatalog.busy && (AppCatalog.eligible.uninstall ?? 0) > 0
                onClicked: page.act("uninstall", true)
            }

            Button {
                objectName: "selectionDone"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "primary"
                text: qsTr("Done")
                onClicked: AppCatalog.selecting = false
            }
        }
    }

    GridView {
        id: grid

        readonly property int columns: Math.max(1, Math.floor(width / page.cellMinimum))

        objectName: "appGrid"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: selectionBar.visible ? selectionBar.bottom : alert.visible ? alert.bottom
                                          : favorites.visible ? favorites.bottom : tabs.bottom
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.md
        anchors.bottomMargin: Theme.size.panelPaddingV
        cellWidth: Math.floor(width / columns)
        cellHeight: 2 * Theme.space.md + Theme.space.xxs + page.iconSize + Theme.space.sm + Theme.type.caption.lineHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: AppCatalog.apps

        // Tell the catalog which tiles are on screen so it fetches their icons first; the rest load
        // lazily as they scroll into view, instead of every icon queuing ahead of the visible ones.
        function reportViewport() {
            if (AppCatalog.apps === null || cellWidth <= 0 || cellHeight <= 0)
                return
            const indexes = []
            for (let y = contentY; y < contentY + height; y += cellHeight) {
                for (let x = contentX; x < contentX + width; x += cellWidth) {
                    const index = indexAt(x + cellWidth / 2, y + cellHeight / 2)
                    if (index >= 0 && indexes.indexOf(index) < 0)
                        indexes.push(index)
                }
            }
            AppCatalog.setViewportIndexes(indexes)
        }
        onVisibleChanged: if (visible) reportViewport()
        onMovementEnded: reportViewport()
        onContentYChanged: reportViewport()

        delegate: Item {
            id: tile

            required property string packageName
            required property string label
            required property string iconUrl
            required property bool appEnabled
            required property bool checked
            readonly property bool chosen: AppCatalog.selecting ? checked : page.selected === packageName
            // A tile whose icon the phone could not draw (or a 1x1 placeholder the server falls back
            // to) shows the app's first letter rather than a generic phone.
            readonly property bool iconBad: picture.status === Image.Error
                                            || (picture.status === Image.Ready && picture.sourceSize.width <= 1)

            objectName: "appTile"
            width: grid.cellWidth
            height: grid.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: label
            Accessible.description: appEnabled ? "" : qsTr("Disabled")
            Accessible.selected: chosen
            Accessible.checkable: AppCatalog.selecting
            Accessible.checked: checked
            Accessible.onPressAction: {
                if (AppCatalog.selecting)
                    AppCatalog.toggleChecked(tile.packageName)
                else
                    page.choose(tile.packageName)
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: Theme.space.xxs
                radius: Theme.radius.lg
                color: tile.chosen ? Theme.colors.stateSelected : hover.hovered ? Theme.colors.stateHover
                                                                               : "transparent"
                border.width: tile.chosen ? Theme.size.stroke : 0
                border.color: Theme.colors.strokeDefault
            }

            Column {
                x: Theme.space.sm
                y: Theme.space.md + Theme.space.xxs
                width: tile.width - 2 * Theme.space.sm
                spacing: Theme.space.sm

                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: page.iconSize
                    height: page.iconSize

                    Rectangle {
                        anchors.fill: parent
                        visible: picture.status !== Image.Ready || tile.iconBad
                        opacity: tile.appEnabled ? 1 : Theme.fadedOpacity
                        radius: Theme.radius.xl
                        color: Theme.colors.bgSunken
                        border.width: Theme.size.stroke
                        border.color: Theme.colors.strokeSubtle

                        // A failed icon shows the app's first letter, so the tile still says which
                        // app it is.
                        Text {
                            anchors.centerIn: parent
                            visible: tile.iconBad && tile.label !== ""
                            textFormat: Text.PlainText
                            text: tile.label.charAt(0).toUpperCase()
                            color: Theme.colors.textSecondary
                            font.pixelSize: Theme.type.title.size
                            font.weight: Font.DemiBold
                        }

                        Icon {
                            anchors.centerIn: parent
                            visible: !tile.iconBad || tile.label === ""
                            name: "smartphone"
                            size: Theme.size.icon
                            color: Theme.colors.textTertiary
                        }
                    }

                    Image {
                        id: picture

                        anchors.fill: parent
                        opacity: tile.appEnabled ? 1 : Theme.fadedOpacity
                        source: tile.iconUrl
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }

                    Rectangle {
                        objectName: "disabledBadge"
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        visible: !tile.appEnabled
                        width: Theme.size.badge
                        height: Theme.size.badge
                        radius: width / 2
                        color: Theme.colors.bgElevated
                        border.width: Theme.size.stroke
                        border.color: Theme.colors.strokeDefault

                        Icon {
                            anchors.centerIn: parent
                            name: "power"
                            size: Theme.size.badge - Theme.space.sm
                            color: Theme.colors.textSecondary
                        }
                    }
                }

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: tile.label
                    elide: Text.ElideRight
                    color: tile.appEnabled ? Theme.colors.textPrimary : Theme.colors.textTertiary
                    font.pixelSize: Theme.type.caption.size
                }
            }

            Checkbox {
                objectName: "appCheck"
                x: Theme.space.sm
                y: Theme.space.sm
                visible: AppCatalog.selecting
                enabled: false
                opacity: 1
                checked: tile.checked
            }

            HoverHandler {
                id: hover
            }

            TapHandler {
                onTapped: {
                    if (AppCatalog.selecting)
                        AppCatalog.toggleChecked(tile.packageName)
                    else
                        page.choose(tile.packageName)
                }
                onDoubleTapped: {
                    if (AppCatalog.selecting)
                        return
                    page.choose(tile.packageName)
                    page.launch(false)
                }
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                enabled: !AppCatalog.selecting
                onTapped: {
                    page.choose(tile.packageName)
                    appMenu.popup()
                }
            }
        }
    }

    Text {
        anchors.centerIn: grid
        width: Math.min(implicitWidth, grid.width)
        visible: grid.count === 0 && AppCatalog.problem === ""
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: AppCatalog.loading ? qsTr("Reading the apps on the phone…")
                                 : AppCatalog.query.trim() !== "" ? qsTr("No app matches “%1”.").arg(AppCatalog.query.trim())
                                                                  : qsTr("No app here.")
        color: Theme.colors.textSecondary
        font.pixelSize: Theme.type.body.size
        wrapMode: Text.Wrap
    }

    // Casting several apps at once: each gets its own window, and the size decides whether the app
    // draws a phone layout or a tablet one.
    Menu {
        id: castMenu

        objectName: "castMenu"

        MenuItem {
            objectName: "castEachPhone"
            iconName: "monitor-smartphone"
            text: qsTr("One window each, phone-sized")
            onTriggered: page.castChecked(false)
        }
        MenuItem {
            objectName: "castEachTablet"
            iconName: "layout-grid"
            text: qsTr("One window each, tablet-sized")
            description: qsTr("A wide display, so an app draws its tablet layout")
            onTriggered: page.castChecked(true)
        }
    }

    Menu {
        id: appMenu
        objectName: "appMenu"

        MenuItem {
            objectName: "appMenuLaunch"
            iconName: "play"
            text: qsTr("Launch")
            enabled: page.canLaunch
            onTriggered: page.launch(false)
        }
        MenuItem {
            objectName: "appMenuIndependent"
            iconName: "monitor-smartphone"
            text: qsTr("Launch on an independent display")
            enabled: page.canLaunch && AppCatalog.independentDisplays
            onTriggered: page.launch(true)
        }
        MenuItem {
            objectName: "appMenuTablet"
            iconName: "layout-grid"
            text: qsTr("Launch on a tablet-sized display")
            description: qsTr("A wide display, so an app draws its tablet layout")
            enabled: page.canLaunch && AppCatalog.independentDisplays
            onTriggered: page.launch(true, true)
        }
        MenuItem {
            objectName: "appMenuEnableAndStart"
            iconName: "power"
            text: qsTr("Enable and start")
            description: qsTr("The app is switched off on the phone; turn it on and start it")
            visible: page.canEnable
            height: visible ? implicitHeight : 0
            enabled: page.canLaunch && page.canManage
            onTriggered: page.enableAndLaunch(false)
        }
        MenuItem {
            objectName: "appMenuPin"
            iconName: "pin"
            text: AppCatalog.currentPinned ? qsTr("Remove from favorites")
                                           : qsTr("Add to favorites")
            enabled: page.canLaunch
            onTriggered: AppCatalog.togglePinned(page.selected)
        }
        MenuItem {
            objectName: "appMenuLaunchSettings"
            iconName: "sliders-horizontal"
            text: page.profileCount >= 0 && AppCatalog.hasProfile(page.selected)
                  ? qsTr("This app's launch settings… (changed)")
                  : qsTr("This app's launch settings…")
            description: qsTr("Size, resolution, bit rate, sound and screen, just for this app")
            enabled: page.canLaunch && AppCatalog.independentDisplays
            onTriggered: launchSettings.edit(page.selected)
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "appMenuCopy"
            iconName: "copy"
            text: qsTr("Copy package name")
            enabled: page.selected !== ""
            onTriggered: AppCatalog.copyPackage(page.selected)
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "appMenuForceStop"
            visible: AppCatalog.currentApp.forceStop === true
            height: visible ? implicitHeight : 0
            iconName: "square"
            text: qsTr("Force stop")
            enabled: page.canManage
            onTriggered: page.act("forceStop", false)
        }
        MenuItem {
            objectName: "appMenuDisable"
            visible: AppCatalog.currentApp.disable === true
            height: visible ? implicitHeight : 0
            iconName: "power"
            text: qsTr("Disable")
            enabled: page.canManage
            onTriggered: page.act("disable", false)
        }
        MenuItem {
            objectName: "appMenuEnable"
            visible: AppCatalog.currentApp.enable === true
            height: visible ? implicitHeight : 0
            iconName: "power"
            text: qsTr("Enable")
            enabled: page.canManage
            onTriggered: page.act("enable", false)
        }
        MenuItem {
            objectName: "appMenuClearData"
            visible: AppCatalog.currentApp.clearData === true
            height: visible ? implicitHeight : 0
            iconName: "rotate-ccw"
            text: qsTr("Clear data…")
            enabled: page.canManage
            onTriggered: page.act("clearData", false)
        }
        MenuItem {
            objectName: "appMenuUninstall"
            visible: AppCatalog.currentApp.uninstall === true
            height: visible ? implicitHeight : 0
            iconName: "trash-2"
            danger: true
            text: qsTr("Uninstall…")
            enabled: page.canManage
            onTriggered: page.act("uninstall", false)
        }
    }

    // What one app opens with on a display of its own. Every row that reads "Follow the phone"
    // leaves the phone's own setting alone, so a profile only carries what it wants to differ about.
    Dialog {
        id: launchSettings

        property string packageName: ""
        property int presetIndex: 0
        property int customWidthValue: 0
        property int customHeightValue: 0
        property int customDensityValue: 160
        property int maxSizeIndex: 0
        property int maxFpsIndex: 0
        property int bitrateIndex: 0
        property int codecIndex: 0
        property int audioIndex: 0
        property int audioBitrateIndex: 0
        property int screenOffIndex: 0

        readonly property var presets: AppCatalog.displayPresets()
        readonly property var ladder: [0, 720, 1080, 1440, 1638, 2160]
        readonly property var fpsLadder: [0, 30, 60, 90, 120]
        readonly property var bitrateLadder: [0, 4000, 8000, 16000, 32000, 50000]
        readonly property var audioLadder: [0, 64, 128, 192, 256]
        readonly property var followOrNumber: [qsTr("Follow the phone"), qsTr("H.264"), qsTr("H.265"), qsTr("AV1")]
        readonly property var triStates: [-1, 1, 0]
        readonly property bool custom: launchSettings.presetIndex === launchSettings.presets.length

        objectName: "appLaunchSettings"
        title: qsTr("How %1 opens on a display of its own").arg(AppCatalog.currentApp.label ?? "")
        acceptText: qsTr("Save")
        alternativeText: qsTr("Follow the phone")
        onAccepted: launchSettings.save()
        onAlternativeChosen: {
            AppCatalog.clearProfile(launchSettings.packageName)
            launchSettings.close()
        }

        function sizeLabels() {
            let labels = []
            for (let i = 0; i < presets.length; ++i)
                labels.push(presets[i].label)
            labels.push(qsTr("Custom size…"))
            return labels
        }

        function numberLabels(values, unit) {
            let labels = []
            for (let i = 0; i < values.length; ++i)
                labels.push(values[i] === 0 ? qsTr("Follow the phone")
                                            : unit === "" ? String(values[i]) : values[i] + " " + unit)
            return labels
        }

        function nearest(values, value) {
            let best = 0
            for (let i = 0; i < values.length; ++i) {
                if (Math.abs(values[i] - value) < Math.abs(values[best] - value))
                    best = i
            }
            return best
        }

        function edit(packageName: string) {
            launchSettings.packageName = packageName
            const values = AppCatalog.profile(packageName)
            const width = values.width ?? 0
            const height = values.height ?? 0
            let preset = presets.length
            for (let i = 0; i < presets.length; ++i) {
                if (presets[i].width === width && presets[i].height === height)
                    preset = i
            }
            if (width === 0)
                preset = 0
            presetIndex = preset
            customWidthValue = width
            customHeightValue = height
            customDensityValue = (values.density ?? 0) > 0 ? values.density : 160
            maxSizeIndex = nearest(ladder, values.maxSize ?? 0)
            maxFpsIndex = nearest(fpsLadder, values.maxFps ?? 0)
            bitrateIndex = nearest(bitrateLadder, values.bitrateKbps ?? 0)
            codecIndex = (values.codec ?? -1) + 1
            audioIndex = (values.audio ?? -1) === -1 ? 0 : (values.audio === 1 ? 1 : 2)
            audioBitrateIndex = nearest(audioLadder, values.audioBitrateKbps ?? 0)
            screenOffIndex = (values.screenOff ?? -1) === -1 ? 0 : (values.screenOff === 1 ? 1 : 2)
            open()
        }

        function save() {
            const preset = presets[launchSettings.presetIndex]
            AppCatalog.setProfile(launchSettings.packageName,
                                  {width: launchSettings.custom ? launchSettings.customWidthValue
                                                                : (preset?.width ?? 0),
                                   height: launchSettings.custom ? launchSettings.customHeightValue
                                                                 : (preset?.height ?? 0),
                                   density: launchSettings.custom ? launchSettings.customDensityValue
                                                                  : (preset?.density ?? 0),
                                   maxSize: launchSettings.ladder[launchSettings.maxSizeIndex] ?? 0,
                                   maxFps: launchSettings.fpsLadder[launchSettings.maxFpsIndex] ?? 0,
                                   bitrateKbps: launchSettings.bitrateLadder[launchSettings.bitrateIndex] ?? 0,
                                   codec: launchSettings.codecIndex - 1,
                                   audio: launchSettings.triStates[launchSettings.audioIndex] ?? -1,
                                   audioBitrateKbps: launchSettings.audioLadder[launchSettings.audioBitrateIndex] ?? 0,
                                   screenOff: launchSettings.triStates[launchSettings.screenOffIndex] ?? -1})
        }

        Column {
            width: parent.width
            spacing: Theme.space.xs

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("These apply when this app opens on a display of its own; the other apps keep the "
                           + "phone's settings.")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                wrapMode: Text.Wrap
                bottomPadding: Theme.space.sm
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Display size")
                divider: true
                Select {
                    objectName: "launchSettingsSize"
                    width: Theme.size.numberField * 1.6
                    model: launchSettings.sizeLabels()
                    currentIndex: launchSettings.presetIndex
                    onActivated: index => launchSettings.presetIndex = index
                }
            }
            SettingsRow {
                visible: launchSettings.custom
                height: visible ? implicitHeight : 0
                width: parent.width
                title: qsTr("Custom size")
                description: qsTr("Width x height in pixels, and dots per inch")
                divider: true
                Row {
                    spacing: Theme.space.sm
                    NumberField {
                        objectName: "launchSettingsWidth"
                        width: Theme.size.numberField * 0.7
                        numbers: NumberScale {
                            minimum: 320
                            maximum: 8192
                        }
                        value: launchSettings.customWidthValue
                        Accessible.name: qsTr("Display width")
                        onSubmitted: value => launchSettings.customWidthValue = value
                    }
                    NumberField {
                        objectName: "launchSettingsHeight"
                        width: Theme.size.numberField * 0.7
                        numbers: NumberScale {
                            minimum: 320
                            maximum: 8192
                        }
                        value: launchSettings.customHeightValue
                        Accessible.name: qsTr("Display height")
                        onSubmitted: value => launchSettings.customHeightValue = value
                    }
                    NumberField {
                        objectName: "launchSettingsDensity"
                        width: Theme.size.numberField * 0.7
                        numbers: NumberScale {
                            minimum: 72
                            maximum: 640
                        }
                        value: launchSettings.customDensityValue
                        Accessible.name: qsTr("Display density")
                        onSubmitted: value => launchSettings.customDensityValue = value
                    }
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Resolution limit")
                divider: true
                Select {
                    objectName: "launchSettingsMaxSize"
                    width: Theme.size.numberField * 1.6
                    model: launchSettings.numberLabels(launchSettings.ladder, "px")
                    currentIndex: launchSettings.maxSizeIndex
                    onActivated: index => launchSettings.maxSizeIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Frame rate limit")
                divider: true
                Select {
                    objectName: "launchSettingsMaxFps"
                    width: Theme.size.numberField * 1.6
                    model: launchSettings.numberLabels(launchSettings.fpsLadder, "fps")
                    currentIndex: launchSettings.maxFpsIndex
                    onActivated: index => launchSettings.maxFpsIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Bit rate limit")
                divider: true
                Select {
                    objectName: "launchSettingsBitrate"
                    width: Theme.size.numberField * 1.6
                    model: {
                        let labels = launchSettings.numberLabels(launchSettings.bitrateLadder, "")
                        for (let i = 1; i < labels.length; ++i)
                            labels[i] = (launchSettings.bitrateLadder[i] / 1000) + qsTr(" Mbps")
                        return labels
                    }
                    currentIndex: launchSettings.bitrateIndex
                    onActivated: index => launchSettings.bitrateIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Video codec")
                divider: true
                Select {
                    objectName: "launchSettingsCodec"
                    width: Theme.size.numberField * 1.6
                    model: launchSettings.followOrNumber
                    currentIndex: launchSettings.codecIndex
                    onActivated: index => launchSettings.codecIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Sound")
                divider: true
                Select {
                    objectName: "launchSettingsAudio"
                    width: Theme.size.numberField * 1.6
                    model: [qsTr("Follow the phone"), qsTr("On"), qsTr("Off")]
                    currentIndex: launchSettings.audioIndex
                    onActivated: index => launchSettings.audioIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Sound bit rate")
                divider: true
                Select {
                    objectName: "launchSettingsAudioBitrate"
                    width: Theme.size.numberField * 1.6
                    model: launchSettings.numberLabels(launchSettings.audioLadder, "kbps")
                    currentIndex: launchSettings.audioBitrateIndex
                    onActivated: index => launchSettings.audioBitrateIndex = index
                }
            }
            SettingsRow {
                width: parent.width
                title: qsTr("Turn the phone's screen off")
                description: qsTr("While this app is on a display of its own")
                divider: true
                Select {
                    objectName: "launchSettingsScreenOff"
                    width: Theme.size.numberField * 1.6
                    model: [qsTr("Follow the phone"), qsTr("On"), qsTr("Off")]
                    currentIndex: launchSettings.screenOffIndex
                    onActivated: index => launchSettings.screenOffIndex = index
                }
            }
        }
    }

    Dialog {
        id: confirmDialog

        property var plan: ({})

        objectName: "appConfirmDialog"
        title: confirmDialog.plan.title ?? ""
        acceptText: confirmDialog.plan.accept ?? ""
        danger: confirmDialog.plan.danger === true
        onAccepted: AppCatalog.run(confirmDialog.plan.action ?? "", confirmDialog.plan.packages ?? [])

        Text {
            width: parent.width
            visible: text !== ""
            textFormat: Text.PlainText
            text: confirmDialog.plan.text ?? ""
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.body.size
            wrapMode: Text.Wrap
        }
    }

    FileDialog {
        id: apkDialog

        title: qsTr("Install APK on %1").arg(AppCatalog.phoneName)
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Android apps (*.apk)")]
        onAccepted: AppCatalog.install(apkDialog.selectedFiles)
    }

    DropArea {
        id: apkDrop

        objectName: "apkDrop"
        anchors.fill: parent
        onEntered: drag => {
            if (!AppCatalog.ready || AppCatalog.selecting || page.apksIn(drag.urls) === 0)
                drag.accepted = false
            else
                drag.accept(Qt.CopyAction)
        }
        onDropped: drop => {
            if (page.apksIn(drop.urls) === 0)
                return
            drop.accept(Qt.CopyAction)
            AppCatalog.install(drop.urls)
        }

        Rectangle {
            anchors.fill: parent
            visible: apkDrop.containsDrag
            topLeftRadius: Theme.radius.xl
            color: Theme.colors.bgFrosted
            border.width: Theme.size.focusRing
            border.color: Theme.colors.accentLine

            Column {
                anchors.centerIn: parent
                spacing: Theme.space.lg

                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "import"
                    size: Theme.size.iconHero
                    color: Theme.colors.accentText
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    textFormat: Text.PlainText
                    text: qsTr("Drop to install on %1").arg(AppCatalog.phoneName)
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.subtitle.size
                    font.weight: Theme.type.subtitle.weight
                }
            }
        }
    }

    Connections {
        target: AppCatalog

        function onReported(text: string, tone: string) {
            notice.show(text, tone)
        }
    }

    Toast {
        id: notice
    }
}
