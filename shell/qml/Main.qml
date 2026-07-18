pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    required property string surfaceKind
    readonly property var shellController: controller
    readonly property color glassFill: "#b3222938"
    readonly property color glassEdge: "#66ffffff"
    readonly property color primaryText: "#f7f9ff"
    readonly property color secondaryText: "#b9c3d5"

    function prepareLauncher() {
        if (surfaceLoader.item && surfaceLoader.item.prepare)
            surfaceLoader.item.prepare()
    }

    Loader {
        id: surfaceLoader
        anchors.fill: parent
        sourceComponent: root.surfaceKind === "wallpaper" ? wallpaperComponent
                         : root.surfaceKind === "panel" ? panelComponent
                         : root.surfaceKind === "dock" ? dockComponent
                         : root.surfaceKind === "appmenu" ? appMenuComponent
                         : launcherComponent
    }

    Component {
        id: wallpaperComponent
        Rectangle {
            clip: true
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "#07101f" }
                GradientStop { position: 0.42; color: "#14284d" }
                GradientStop { position: 1.0; color: "#3b1762" }
            }

            Rectangle {
                width: parent.width * 0.9
                height: parent.height * 0.7
                x: parent.width * 0.35
                y: -parent.height * 0.12
                rotation: -18
                radius: width / 2
                opacity: 0.72
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#bc4b8cff" }
                    GradientStop { position: 0.48; color: "#583c6df0" }
                    GradientStop { position: 1.0; color: "#00152d62" }
                }
            }
            Rectangle {
                width: parent.width * 0.72
                height: parent.height * 0.5
                x: -parent.width * 0.18
                y: parent.height * 0.56
                rotation: 11
                radius: height / 2
                opacity: 0.82
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#c226d8c4" }
                    GradientStop { position: 0.62; color: "#693157ba" }
                    GradientStop { position: 1.0; color: "#002d55b6" }
                }
            }
            Rectangle {
                width: parent.width * 0.44
                height: width
                x: parent.width * 0.08
                y: parent.height * 0.08
                radius: width / 2
                opacity: 0.28
                gradient: Gradient {
                    GradientStop { position: 0; color: "#d8ffffff" }
                    GradientStop { position: 1; color: "#00ffffff" }
                }
            }
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 1
                border.color: "#12ffffff"
            }
        }
    }

    Component {
        id: panelComponent
        Item {
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0; color: "#d9303545" }
                    GradientStop { position: 0.12; color: "#cf202633" }
                    GradientStop { position: 1; color: "#c7161b26" }
                }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: "#58ffffff"
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: "#57101722"
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 1

                ToolButton {
                    id: desktopMenuButton
                    implicitWidth: 30
                    implicitHeight: 30
                    contentItem: Image {
                        source: "image://theme/view-grid-symbolic"
                        sourceSize: Qt.size(32, 32)
                        width: 18
                        height: 18
                    }
                    background: Rectangle {
                        radius: 7
                        color: desktopMenuButton.hovered ? "#24ffffff" : "transparent"
                    }
                    onClicked: root.shellController.toggleLauncherWindow()
                }

                Image {
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    source: "image://theme/" + root.shellController.activeAppIcon
                    sourceSize: Qt.size(36, 36)
                    smooth: true
                }
                Label {
                    Layout.maximumWidth: 190
                    text: root.shellController.activeAppName
                    color: root.primaryText
                    font.pixelSize: 13
                    font.bold: true
                    elide: Text.ElideRight
                }

                Repeater {
                    model: globalMenu.menus
                    delegate: ToolButton {
                        id: exportedMenuButton
                        required property var modelData
                        implicitHeight: 30
                        leftPadding: 9
                        rightPadding: 9
                        enabled: exportedMenuButton.modelData.enabled
                        contentItem: Label {
                            text: exportedMenuButton.modelData.label
                            color: root.primaryText
                            font.pixelSize: 13
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignHCenter
                        }
                        background: Rectangle {
                            radius: 7
                            color: exportedMenuButton.down ? "#36ffffff"
                                  : exportedMenuButton.hovered ? "#24ffffff" : "transparent"
                        }
                        onClicked: {
                            const position = exportedMenuButton.mapToItem(null, 0, 0)
                            globalMenu.openMenu(exportedMenuButton.modelData, Math.round(position.x))
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                Label {
                    visible: root.shellController.networkText.length > 0
                    text: root.shellController.networkText
                    color: root.primaryText
                    font.pixelSize: 12
                    leftPadding: 7
                    rightPadding: 7
                }
                ToolButton {
                    id: audioButton
                    implicitHeight: 30
                    contentItem: Image {
                        source: "image://theme/audio-volume-high-symbolic"
                        sourceSize: Qt.size(32, 32)
                        width: 17
                        height: 17
                    }
                    ToolTip.text: "Audio"
                    ToolTip.visible: hovered
                    background: Rectangle { radius: 7; color: audioButton.hovered ? "#24ffffff" : "transparent" }
                }
                Label {
                    visible: root.shellController.batteryText.length > 0
                    text: root.shellController.batteryText
                    color: root.primaryText
                    font.pixelSize: 12
                    leftPadding: 7
                    rightPadding: 7
                }
                ToolButton {
                    id: clockButton
                    property string clockText: Qt.formatDateTime(new Date(), "ddd d MMM  HH:mm")
                    implicitHeight: 30
                    contentItem: Label { text: clockButton.clockText; color: root.primaryText; font.pixelSize: 12 }
                    background: Rectangle { radius: 7; color: clockButton.hovered ? "#24ffffff" : "transparent" }
                    Timer {
                        interval: 1000
                        running: true
                        repeat: true
                        onTriggered: clockButton.clockText = Qt.formatDateTime(new Date(), "ddd d MMM  HH:mm")
                    }
                }
                ToolButton {
                    id: sessionButton
                    implicitHeight: 30
                    contentItem: Label { text: "Power"; color: root.primaryText; font.pixelSize: 12 }
                    background: Rectangle { radius: 7; color: sessionButton.hovered ? "#24ffffff" : "transparent" }
                    onClicked: {
                        const position = sessionButton.mapToItem(null, 0, 0)
                        globalMenu.openSessionMenu(Math.round(position.x + sessionButton.width - 292))
                    }
                }
            }
        }
    }

    Component {
        id: dockComponent
        Item {
            Rectangle {
                anchors.fill: parent
                anchors.margins: 7
                radius: 25
                color: "#38161d2a"
            }
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 2
                anchors.rightMargin: 2
                anchors.topMargin: 1
                anchors.bottomMargin: 3
                radius: 24
                gradient: Gradient {
                    GradientStop { position: 0; color: "#a65c6477" }
                    GradientStop { position: 0.18; color: "#9b384153" }
                    GradientStop { position: 1; color: "#a21a202d" }
                }
                border.width: 1
                border.color: "#7dffffff"
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                anchors.topMargin: 2
                height: 1
                color: "#a8ffffff"
            }

            DropArea {
                id: dockDropArea
                anchors.fill: parent
                z: 20
                onDropped: drop => {
                    const desktopId = drop.getDataAsString("application/x-rustde-desktop-id")
                    if (desktopId.length > 0) {
                        root.shellController.pinDesktopId(desktopId)
                        drop.acceptProposedAction()
                    }
                }
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 3
                radius: 23
                visible: dockDropArea.containsDrag
                color: "#244da3ff"
                border.width: 2
                border.color: "#b8cbe2ff"
            }

            RowLayout {
                anchors.centerIn: parent
                spacing: 9
                ToolButton {
                    id: launcherDockButton
                    implicitWidth: 62
                    implicitHeight: 62
                    hoverEnabled: true
                    ToolTip.text: "Applications"
                    ToolTip.visible: hovered
                    ToolTip.delay: 300
                    contentItem: Item {
                        Image {
                            id: launcherDockIcon
                            anchors.centerIn: parent
                            width: 44
                            height: 44
                            source: "image://theme/view-grid-symbolic"
                            sourceSize: Qt.size(88, 88)
                            smooth: true
                        }
                        Label {
                            anchors.centerIn: parent
                            visible: launcherDockIcon.status !== Image.Ready
                            text: "R"
                            color: root.primaryText
                            font.pixelSize: 22
                            font.bold: true
                        }
                    }
                    background: Rectangle {
                        radius: 15
                        gradient: Gradient {
                            GradientStop { position: 0; color: launcherDockButton.hovered ? "#53ffffff" : "#32ffffff" }
                            GradientStop { position: 1; color: launcherDockButton.hovered ? "#2528384c" : "#18131a26" }
                        }
                        border.width: 1
                        border.color: launcherDockButton.hovered ? "#8cffffff" : "#34ffffff"
                    }
                    onClicked: root.shellController.toggleLauncherWindow()
                }
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 43
                    color: "#5affffff"
                }
                Repeater {
                    model: root.shellController.pinnedApplications
                    delegate: ToolButton {
                        id: dockButton
                        required property var modelData
                        implicitWidth: 62
                        implicitHeight: 62
                        hoverEnabled: true
                        ToolTip.text: dockButton.modelData.name + "\nRight-click to remove from Dock"
                        ToolTip.visible: hovered
                        ToolTip.delay: 350
                        transform: Scale {
                            origin.x: dockButton.width / 2
                            origin.y: dockButton.height
                            xScale: dockButton.hovered ? 1.13 : 1.0
                            yScale: dockButton.hovered ? 1.13 : 1.0
                            Behavior on xScale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                            Behavior on yScale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        }
                        contentItem: Item {
                            Image {
                                id: dockIcon
                                anchors.centerIn: parent
                                width: 43
                                height: 43
                                sourceSize: Qt.size(86, 86)
                                source: dockButton.modelData.icon ? "image://theme/" + dockButton.modelData.icon : ""
                                smooth: true
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: dockIcon.status !== Image.Ready
                                text: dockButton.modelData.name.length ? dockButton.modelData.name.charAt(0).toUpperCase() : "•"
                                color: root.primaryText
                                font.pixelSize: 20
                                font.bold: true
                            }
                        }
                        background: Rectangle {
                            radius: 15
                            gradient: Gradient {
                                GradientStop { position: 0; color: dockButton.hovered ? "#53ffffff" : "#32ffffff" }
                                GradientStop { position: 1; color: dockButton.hovered ? "#2528384c" : "#18131a26" }
                            }
                            border.width: 1
                            border.color: dockButton.hovered ? "#8cffffff" : "#34ffffff"
                        }
                        onClicked: root.shellController.launchApplication(dockButton.modelData)
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: root.shellController.unpinApplication(dockButton.modelData.desktopId)
                        }
                    }
                }
            }
        }
    }

    Component {
        id: appMenuComponent
        Item {
            Rectangle {
                anchors.fill: parent
                anchors.margins: 5
                radius: 17
                color: "#d91b2230"
                border.width: 1
                border.color: "#85ffffff"
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 7
                radius: 15
                color: "#c52a3344"
            }
            ListView {
                anchors.fill: parent
                anchors.margins: 8
                clip: true
                spacing: 1
                model: globalMenu.menuItems
                delegate: ToolButton {
                    id: appMenuAction
                    required property var modelData
                    width: ListView.view.width
                    height: 35
                    enabled: appMenuAction.modelData.enabled
                    leftPadding: 13
                    rightPadding: 13
                    contentItem: Label {
                        text: appMenuAction.modelData.label
                        color: appMenuAction.enabled ? root.primaryText : root.secondaryText
                        font.pixelSize: 13
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    background: Rectangle {
                        radius: 9
                        color: appMenuAction.down ? "#3f78adff"
                              : appMenuAction.hovered ? "#2dffffff" : "transparent"
                    }
                    onClicked: globalMenu.activateMenuItem(appMenuAction.modelData.id)
                }
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            }
        }
    }

    Component {
        id: launcherComponent
        Item {
            id: launcherContent

            function prepare() {
                search.text = ""
                search.forceActiveFocus()
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 10
                radius: 32
                color: "#4d050813"
            }
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 2
                anchors.rightMargin: 2
                anchors.topMargin: 1
                anchors.bottomMargin: 4
                radius: 30
                gradient: Gradient {
                    GradientStop { position: 0; color: "#e2465067" }
                    GradientStop { position: 0.2; color: "#df293246" }
                    GradientStop { position: 1; color: "#e2131927" }
                }
                border.width: 1
                border.color: "#8bffffff"
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                height: 1
                color: "#b5ffffff"
            }

            Shortcut { sequence: "Escape"; onActivated: root.shellController.toggleLauncherWindow() }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 32
                spacing: 17

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: "Applications"
                        color: root.primaryText
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: "Drag an app to the Dock  •  " + root.shellController.applications.length + " apps"
                        color: root.secondaryText
                    }
                }

                TextField {
                    id: search
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    placeholderText: "Search applications"
                    color: root.primaryText
                    placeholderTextColor: "#91a0b6"
                    selectionColor: "#668bbcff"
                    leftPadding: 18
                    rightPadding: 18
                    background: Rectangle {
                        radius: 13
                        color: "#68202736"
                        border.width: 1
                        border.color: search.activeFocus ? "#a2a6c8ff" : "#3cffffff"
                    }
                    Keys.onEscapePressed: root.shellController.toggleLauncherWindow()
                }

                GridView {
                    id: appGrid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    cellWidth: 146
                    cellHeight: 116
                    model: root.shellController.filteredApplications(search.text)

                    delegate: ToolButton {
                        id: appButton
                        required property var modelData
                        width: appGrid.cellWidth - 10
                        height: appGrid.cellHeight - 10
                        onClicked: {
                            root.shellController.launchApplication(appButton.modelData)
                            root.shellController.toggleLauncherWindow()
                        }
                        DragHandler {
                            id: appDrag
                            target: null
                            acceptedButtons: Qt.LeftButton
                        }
                        Drag.active: appDrag.active
                        Drag.source: appButton
                        Drag.dragType: Drag.Automatic
                        Drag.supportedActions: Qt.CopyAction
                        Drag.keys: ["rustde-application"]
                        Drag.mimeData: {
                            "application/x-rustde-desktop-id": appButton.modelData.desktopId,
                            "text/plain": appButton.modelData.name
                        }
                        Drag.hotSpot.x: appButton.width / 2
                        Drag.hotSpot.y: appButton.height / 2
                        contentItem: Column {
                            spacing: 8
                            anchors.centerIn: parent
                            Item {
                                width: 54
                                height: 54
                                anchors.horizontalCenter: parent.horizontalCenter
                                Rectangle {
                                    anchors.fill: parent
                                    radius: 14
                                    gradient: Gradient {
                                        GradientStop { position: 0; color: "#647da8d8" }
                                        GradientStop { position: 1; color: "#3d334869" }
                                    }
                                    border.color: "#51ffffff"
                                }
                                Image {
                                    id: appIcon
                                    anchors.centerIn: parent
                                    width: 45
                                    height: 45
                                    sourceSize: Qt.size(90, 90)
                                    source: appButton.modelData.icon ? "image://theme/" + appButton.modelData.icon : ""
                                    smooth: true
                                }
                                Label {
                                    anchors.centerIn: parent
                                    visible: appIcon.status !== Image.Ready
                                    text: appButton.modelData.name.length ? appButton.modelData.name.charAt(0).toUpperCase() : "•"
                                    color: root.primaryText
                                    font.pixelSize: 23
                                    font.bold: true
                                }
                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    width: 18
                                    height: 18
                                    radius: 9
                                    visible: root.shellController.pinnedApplications.length >= 0
                                             && root.shellController.isPinned(appButton.modelData.desktopId)
                                    color: "#d94b87ff"
                                    border.color: "#c8ffffff"
                                    Label {
                                        anchors.centerIn: parent
                                        text: "✓"
                                        color: "white"
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                }
                            }
                            Label {
                                width: appGrid.cellWidth - 26
                                text: appButton.modelData.name
                                color: root.primaryText
                                font.pixelSize: 13
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                            }
                        }
                        background: Rectangle {
                            radius: 17
                            color: appButton.down ? "#35ffffff" : appButton.hovered ? "#24ffffff" : "transparent"
                            border.width: 1
                            border.color: appButton.activeFocus ? "#9fb6d5ff" : appButton.hovered ? "#32ffffff" : "transparent"
                        }
                    }
                }
            }
        }
    }
}
