pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    required property string surfaceKind
    readonly property var shellController: controller

    function prepareLauncher() {
        if (surfaceLoader.item && surfaceLoader.item.prepare)
            surfaceLoader.item.prepare()
    }

    Loader {
        id: surfaceLoader
        anchors.fill: parent
        sourceComponent: root.surfaceKind === "wallpaper" ? wallpaperComponent
                         : root.surfaceKind === "panel" ? panelComponent
                         : launcherComponent
    }

    Component {
        id: wallpaperComponent
        Rectangle {
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#08111f" }
                GradientStop { position: 0.48; color: "#112d46" }
                GradientStop { position: 1.0; color: "#07566b" }
            }
        }
    }

    Component {
        id: panelComponent
        Rectangle {
            color: "#ed08111f"
            border.color: "#285d7588"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6

                ToolButton {
                    id: applicationsButton
                    text: "◈  Applications"
                    font.bold: true
                    palette.buttonText: "#edf8ff"
                    onClicked: root.shellController.toggleLauncherWindow()
                    background: Rectangle {
                        radius: 9
                        color: applicationsButton.hovered ? "#2867e8f9" : "transparent"
                    }
                }
                ToolButton {
                    id: filesButton
                    text: "▣"
                    palette.buttonText: "#edf8ff"
                    ToolTip.text: "Files"
                    ToolTip.visible: hovered
                    onClicked: root.shellController.openHome()
                    background: Rectangle { radius: 9; color: filesButton.hovered ? "#2867e8f9" : "transparent" }
                }
                ToolButton {
                    id: browserButton
                    text: "◎"
                    palette.buttonText: "#edf8ff"
                    ToolTip.text: "Web browser"
                    ToolTip.visible: hovered
                    onClicked: root.shellController.openBrowser()
                    background: Rectangle { radius: 9; color: browserButton.hovered ? "#2867e8f9" : "transparent" }
                }
                ToolButton {
                    id: terminalButton
                    text: ">_"
                    font.family: "monospace"
                    palette.buttonText: "#edf8ff"
                    ToolTip.text: "Terminal"
                    ToolTip.visible: hovered
                    onClicked: root.shellController.openTerminal()
                    background: Rectangle { radius: 9; color: terminalButton.hovered ? "#2867e8f9" : "transparent" }
                }

                Item { Layout.fillWidth: true }

                Label {
                    id: clock
                    color: "#edf8ff"
                    font.bold: true
                    text: Qt.formatDateTime(new Date(), "ddd dd MMM  hh:mm")
                    Timer {
                        interval: 1000
                        running: true
                        repeat: true
                        onTriggered: clock.text = Qt.formatDateTime(new Date(), "ddd dd MMM  hh:mm")
                    }
                }
                ToolButton {
                    id: sessionButton
                    text: "⏻"
                    font.pixelSize: 19
                    palette.buttonText: "#edf8ff"
                    onClicked: sessionMenu.open()
                    background: Rectangle { radius: 9; color: sessionButton.hovered ? "#2867e8f9" : "transparent" }

                    Menu {
                        id: sessionMenu
                        y: parent.height
                        MenuItem { text: "Log out"; onTriggered: root.shellController.logout() }
                        MenuItem { text: "Power off"; onTriggered: root.shellController.powerOff() }
                    }
                }
            }
        }
    }

    Component {
        id: launcherComponent
        Rectangle {
            id: launcherContent
            radius: 24
            antialiasing: true
            color: "#fa0a1525"
            border.color: "#395fb5c8"
            border.width: 1

            function prepare() {
                search.text = ""
                search.forceActiveFocus()
            }

            Shortcut {
                sequence: "Escape"
                onActivated: root.shellController.toggleLauncherWindow()
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 26
                spacing: 14

                Label {
                    text: "Applications"
                    color: "#f4fbff"
                    font.pixelSize: 27
                    font.bold: true
                }

                TextField {
                    id: search
                    Layout.fillWidth: true
                    placeholderText: "Search installed applications…"
                    color: "#f4fbff"
                    placeholderTextColor: "#8faabc"
                    leftPadding: 15
                    rightPadding: 15
                    background: Rectangle {
                        radius: 12
                        color: "#16283b"
                        border.color: search.activeFocus ? "#5dcce0" : "#315064"
                    }
                    Keys.onEscapePressed: root.shellController.toggleLauncherWindow()
                }

                GridView {
                    id: appGrid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    cellWidth: 146
                    cellHeight: 112
                    model: root.shellController.filteredApplications(search.text)

                    delegate: ToolButton {
                        id: appButton
                        required property var modelData
                        width: appGrid.cellWidth - 10
                        height: appGrid.cellHeight - 10
                        text: appButton.modelData.name
                        icon.name: appButton.modelData.icon
                        icon.width: 42
                        icon.height: 42
                        display: AbstractButton.TextUnderIcon
                        onClicked: {
                            root.shellController.launch(appButton.modelData.exec)
                            root.shellController.toggleLauncherWindow()
                        }
                        contentItem: Column {
                            spacing: 7
                            anchors.centerIn: parent
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 42
                                height: 42
                                source: appButton.modelData.icon ? "image://theme/" + appButton.modelData.icon : ""
                                visible: status === Image.Ready
                            }
                            Label {
                                width: appGrid.cellWidth - 28
                                text: appButton.modelData.name
                                color: "#f4fbff"
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                            }
                        }
                        background: Rectangle {
                            radius: 14
                            color: appButton.hovered ? "#2b67e8f9" : "#0dffffff"
                            border.color: appButton.activeFocus ? "#6bd9ea" : "transparent"
                        }
                    }
                }
            }
        }
    }
}
