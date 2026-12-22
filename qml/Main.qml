import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

ApplicationWindow {
    id: window
    visible: true
    width: 1480
    height: 920
    minimumWidth: 1160
    minimumHeight: 740
    title: "Solver Studio"
    color: Theme.bgCanvas

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // =====================================================================
        // LEFT NAVIGATION RAIL (Linear / Zed style)
        // =====================================================================
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 72
            color: Theme.bgRail

            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 16
                anchors.bottomMargin: 16
                spacing: 8

                // Brand Mark
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 34; height: 34; radius: 9
                    color: Theme.accent
                    Text {
                        anchors.centerIn: parent
                        text: "S"
                        color: "#FFFFFF"
                        font.family: Theme.fontSans
                        font.pixelSize: 16
                        font.weight: Font.Bold
                    }
                }

                Item { Layout.preferredHeight: 12 }

                // Primary Platform Navigation (only genuinely functional workspaces)
                Repeater {
                    model: [
                        { label: "Solver", glyph: "◈" },
                        { label: "Preflop", glyph: "❖" },
                        { label: "Hands", glyph: "▤" },
                        { label: "Train", glyph: "▶" },
                        { label: "Explore", glyph: "⊞" }
                    ]
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 52

                        property bool isActive: studio.navSection === index

                        // Left active accent bar
                        Rectangle {
                            visible: isActive
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3; height: 24; radius: 2
                            color: Theme.accent
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: 54; height: 46; radius: 8
                            color: isActive ? Theme.bgElevated : (navMa.containsMouse ? Theme.bgSurface : "transparent")

                            Column {
                                anchors.centerIn: parent
                                spacing: 3
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.glyph
                                    font.pixelSize: 16
                                    color: isActive ? Theme.accentHover : (navMa.containsMouse ? Theme.textPrimary : Theme.textMuted)
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.label
                                    font.family: Theme.fontSans
                                    font.pixelSize: 10
                                    font.weight: isActive ? Font.DemiBold : Font.Medium
                                    color: isActive ? Theme.textPrimary : (navMa.containsMouse ? Theme.textSecondary : Theme.textMuted)
                                }
                            }

                            MouseArea {
                                id: navMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: studio.navSection = index
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                // Diagnostics Log Trigger (tucked quietly at bottom of rail)
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 44; height: 34; radius: 8
                    color: diagMa.containsMouse ? Theme.bgElevated : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: ">_"
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: diagDrawer.opened ? Theme.accentHover : Theme.textMuted
                    }
                    MouseArea {
                        id: diagMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: diagDrawer.opened ? diagDrawer.close() : diagDrawer.open()
                    }
                }
            }
        }

        // =====================================================================
        // MAIN WORKSPACE COLUMN
        // =====================================================================
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Minimal, High-Clarity Top Header
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: Theme.bgCanvas

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: Theme.borderSubtle
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 24
                    anchors.rightMargin: 24
                    spacing: 16

                    // Context Title
                    Row {
                        spacing: 10
                        Text {
                            text: studio.navSection === 0
                                  ? (studio.treeCreated
                                     ? (studio.isPlo4 ? "Pot-Limit Omaha" : "No-Limit Hold'em")
                                     : "New Solver Tree")
                                  : ["Solver",
                                     studio.preflopAnalyzer.isNlhe
                                         ? "Preflop Analyzer · HU NLHE 100bb"
                                         : "Preflop Analyzer · HU PLO4 100bb",
                                     "Hand Histories",
                                     "GTO Trainer · HU NLHE / PLO4",
                                     "Tree & Range Explorer · NLHE & PLO4"][studio.navSection]
                            color: Theme.textPrimary
                            font.family: Theme.fontSans
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Rectangle {
                            visible: studio.navSection === 0 && studio.treeCreated
                            height: 22
                            width: stLbl.implicitWidth + 14
                            radius: 11
                            color: Theme.bgElevated
                            anchors.verticalCenter: parent.verticalCenter
                            Text {
                                id: stLbl
                                anchors.centerIn: parent
                                text: (studio.isPlo4 ? "PLO4" : "NLHE") + " · "
                                      + (studio.startStreet === 0 ? "Flop" : (studio.startStreet === 1 ? "Turn" : "River"))
                                color: Theme.accentHover
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }
                    }

                    // Clean Segmented Switcher: Setup | Explore (only inside active Solver)
                    Rectangle {
                        visible: studio.navSection === 0 && studio.treeCreated
                        height: 32
                        width: segRow.implicitWidth + 6
                        radius: 8
                        color: Theme.bgSurface

                        Row {
                            id: segRow
                            anchors.centerIn: parent
                            spacing: 2
                            Repeater {
                                model: [
                                    { label: "Spot Setup", enabled: true },
                                    { label: "Solution Explorer", enabled: studio.hasSolution }
                                ]
                                Rectangle {
                                    height: 26
                                    width: sTxt.implicitWidth + 24
                                    radius: 6
                                    color: studio.activeMode === index ? Theme.bgElevated : "transparent"
                                    Text {
                                        id: sTxt
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        font.pixelSize: 12
                                        font.weight: studio.activeMode === index ? Font.DemiBold : Font.Medium
                                        color: !modelData.enabled ? Theme.textMuted
                                             : (studio.activeMode === index ? Theme.textPrimary : Theme.textSecondary)
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: modelData.enabled
                                        cursorShape: modelData.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: studio.activeMode = index
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Subtle Status Indicator
                    Row {
                        visible: studio.navSection === 0 && studio.treeCreated
                        spacing: 8
                        Rectangle {
                            width: 7; height: 7; radius: 4
                            anchors.verticalCenter: parent.verticalCenter
                            color: studio.errorText.length > 0 ? Theme.danger
                                 : (studio.solving ? Theme.warning : (studio.hasSolution ? Theme.positive : Theme.textMuted))
                        }
                        Text {
                            text: studio.errorText.length > 0 ? studio.errorText
                                : (studio.solving ? ("Solving · Iter " + studio.iteration)
                                   : (studio.hasSolution
                                      ? (studio.hasExactExploitability
                                         ? ("Converged · " + studio.exploitabilityPct.toFixed(3) + "% pot · " + studio.elapsedMs.toFixed(0) + " ms")
                                         : ("Solved (" + studio.iteration + " iters) · " + studio.elapsedMs.toFixed(0) + " ms"))
                                      : "Ready to solve"))
                            color: studio.errorText.length > 0 ? Theme.danger : Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                        }
                    }

                    StyledButton {
                        visible: studio.navSection === 0 && studio.treeCreated
                        text: "+ New Tree"
                        implicitHeight: 30
                        implicitWidth: 96
                        onClicked: studio.returnToLauncher()
                    }
                }
            }

            // Content Switcher
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // SECTION 0: SOLVER
                Item {
                    anchors.fill: parent
                    visible: studio.navSection === 0

                    GameLauncherView {
                        anchors.fill: parent
                        visible: !studio.treeCreated
                    }

                    StackLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        visible: studio.treeCreated
                        currentIndex: studio.activeMode

                        TreeSetupView {}
                        BrowserView {}
                    }
                }

                // SECTION 1: PREFLOP ANALYZER
                PreflopView {
                    anchors.fill: parent
                    anchors.margins: 20
                    visible: studio.navSection === 1
                }

                // SECTION 2: HISTORICAL HANDS & REPLAYER
                HandsView {
                    anchors.fill: parent
                    anchors.margins: 20
                    visible: studio.navSection === 2
                }

                // SECTION 3: HU GTO TRAINER
                TrainerView {
                    anchors.fill: parent
                    anchors.margins: 20
                    visible: studio.navSection === 3
                }

                // SECTION 4: UNIFIED TREE & RANGE EXPLORER (NLHE 100/200bb + PLO4)
                UnifiedExplorerView {
                    anchors.fill: parent
                    anchors.margins: 16
                    visible: studio.navSection === 4
                }
            }
        }
    }

    // Separate Diagnostic Console Drawer (hidden by default — accessible via >_ icon)
    Drawer {
        id: diagDrawer
        edge: Qt.BottomEdge
        width: window.width
        height: 240
        dim: false

        background: Rectangle {
            color: Theme.bgRail
            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.borderDefault
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Text { text: "Engine Diagnostics & Solver Log"; color: Theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                StyledButton { text: "Clear"; implicitWidth: 56; implicitHeight: 24; onClicked: studio.clearLog() }
                StyledButton { text: "Close"; implicitWidth: 56; implicitHeight: 24; onClicked: diagDrawer.close() }
            }

            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: diagTxt.implicitHeight
                clip: true

                TextEdit {
                    id: diagTxt
                    width: parent.width
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    text: studio.solverLogText
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                }
            }
        }
    }
}
