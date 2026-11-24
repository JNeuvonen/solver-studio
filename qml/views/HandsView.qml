import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

ColumnLayout {
    id: root
    spacing: 16

    // Top Session Summary Strip
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 68
        radius: Theme.radiusLg
        color: Theme.bgSurface

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            spacing: 28

            ColumnLayout {
                spacing: 2
                Text { text: "IMPORTED HANDS"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7 }
                Text {
                    text: studio.handHistoryModel.handCount.toString()
                    color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 18; font.weight: Font.Bold
                }
            }

            ColumnLayout {
                spacing: 2
                Text { text: "SESSION NET"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7 }
                Text {
                    text: (studio.handHistoryModel.netWonBb >= 0 ? "+" : "") + studio.handHistoryModel.netWonBb.toFixed(1) + " bb"
                    color: studio.handHistoryModel.netWonBb >= 0 ? Theme.positive : Theme.danger
                    font.family: Theme.fontMono; font.pixelSize: 18; font.weight: Font.Bold
                }
            }

            Item { Layout.fillWidth: true }

            Text {
                text: "Offline Post-Session Review · Click any hand to replay & send to GPU Solver"
                color: Theme.textMuted; font.pixelSize: 12
            }
        }
    }

    // Main Split: Left = Hand List, Right = Replayer + Solver Bridge
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 16

        // LEFT: Historical Hands List
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 52
            radius: Theme.radiusLg
            color: Theme.bgSurface

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 10; Layout.rightMargin: 10
                    spacing: 12
                    Text { text: "HAND"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 84 }
                    Text { text: "GAME"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 52 }
                    Text { text: "POT"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 42 }
                    Text { text: "HERO HAND"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 88 }
                    Text { text: "BOARD"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.fillWidth: true }
                    Text { text: "NET (BB)"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 74; horizontalAlignment: Text.AlignRight }
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: studio.handHistoryModel

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 46
                        radius: Theme.radiusMd
                        property bool isSel: studio.handHistoryModel.selectedRow === index
                        color: isSel ? Theme.bgActive : (hMa.containsMouse ? Theme.bgHover : Theme.bgElevated)
                        border.width: isSel ? 1 : 0
                        border.color: Theme.borderAccent

                        MouseArea {
                            id: hMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: studio.handHistoryModel.selectedRow = index
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10; anchors.rightMargin: 10
                            spacing: 12

                            Text { text: handId; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 84 }
                            Rectangle {
                                Layout.preferredWidth: 46; height: 20; radius: 4
                                color: variant === "PLO4" ? Qt.rgba(91/255, 110/255, 245/255, 0.2) : Qt.rgba(75/255, 163/255, 227/255, 0.18)
                                Text {
                                    anchors.centerIn: parent; text: variant
                                    color: variant === "PLO4" ? Theme.accentHover : Theme.info
                                    font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                                }
                            }
                            Text { text: potType; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 42 }
                            Text { text: heroCards; color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.preferredWidth: 88 }
                            Text { text: boardStr; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                            Text {
                                text: (netBb >= 0 ? "+" : "") + netBb.toFixed(1)
                                color: netBb >= 0 ? Theme.positive : Theme.danger
                                font.family: Theme.fontMono; font.pixelSize: 12; font.weight: Font.Bold
                                Layout.preferredWidth: 74; horizontalAlignment: Text.AlignRight
                            }
                        }
                    }
                }
            }
        }

        // RIGHT: Hand Replayer & Canonical Solver Bridge
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 48
            radius: Theme.radiusLg
            color: Theme.bgSurface

            ColumnLayout {
                visible: !!studio.handHistoryModel.selectedHand.valid
                anchors.fill: parent
                anchors.margins: 18
                spacing: 14

                // Hand Header & Match Classification Badge (honest: never claims exact when approximate!)
                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: (studio.handHistoryModel.selectedHand.handId || "") + "  ·  " + (studio.handHistoryModel.selectedHand.stakes || "")
                            color: Theme.textPrimary; font.pixelSize: 15; font.weight: Font.DemiBold
                        }
                        Text {
                            text: (studio.handHistoryModel.selectedHand.timestamp || "")
                            color: Theme.textMuted; font.pixelSize: 11
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        height: 24; width: mqTxt.implicitWidth + 16; radius: 4
                        color: Qt.rgba(229/255, 169/255, 59/255, 0.16)
                        Text {
                            id: mqTxt
                            anchors.centerIn: parent
                            text: studio.handHistoryModel.selectedHand.matchQuality || ""
                            color: Theme.warning; font.pixelSize: 11; font.weight: Font.Medium
                        }
                    }
                }

                // Visual Cards Strip (Hero + Board)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 74
                    radius: Theme.radiusMd
                    color: Theme.bgElevated

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14; anchors.rightMargin: 14
                        spacing: 20

                        ColumnLayout {
                            spacing: 4
                            Text { text: "HERO (" + (studio.handHistoryModel.selectedHand.heroPos || "") + ")"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold }
                            Row {
                                spacing: 4
                                Repeater {
                                    model: studio.handHistoryModel.selectedHand.heroCards || []
                                    CardBadge { card: modelData }
                                }
                            }
                        }

                        Rectangle { width: 1; height: 40; color: Theme.borderSubtle }

                        ColumnLayout {
                            spacing: 4
                            Text { text: "BOARD"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold }
                            Row {
                                spacing: 4
                                Repeater {
                                    model: studio.handHistoryModel.selectedHand.boardCards || []
                                    CardBadge { card: modelData }
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        ColumnLayout {
                            spacing: 2
                            Text { text: "FINAL POT"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.alignment: Qt.AlignRight }
                            Text {
                                text: (studio.handHistoryModel.selectedHand.finalPotBb || 0).toFixed(1) + " bb"
                                color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 15; font.weight: Font.Bold
                                Layout.alignment: Qt.AlignRight
                            }
                        }
                    }
                }

                // Action Sequence Timeline
                Text { text: "Action Replay"; color: Theme.textSecondary; font.pixelSize: 12; font.weight: Font.DemiBold }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: studio.handHistoryModel.selectedActions

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 30
                        radius: 4
                        color: Theme.bgElevated

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10; anchors.rightMargin: 10
                            spacing: 10

                            Text { text: modelData.street; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; Layout.preferredWidth: 54 }
                            Text {
                                text: modelData.player
                                color: modelData.isHero ? Theme.accentHover : Theme.textSecondary
                                font.pixelSize: 12; font.weight: modelData.isHero ? Font.DemiBold : Font.Normal
                                Layout.preferredWidth: 62
                            }
                            Text {
                                text: modelData.action + (modelData.amountBb > 0.01 ? (" " + modelData.amountBb.toFixed(1) + " bb") : "")
                                color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 12
                                Layout.fillWidth: true
                            }
                            Text {
                                text: "Pot " + modelData.potAfterBb.toFixed(1) + " bb"
                                color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 11
                            }
                        }
                    }
                }

                // 1-Click Send to Solver by Street
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    StyledButton {
                        Layout.fillWidth: true; implicitHeight: 36; primary: true
                        text: "Solve Flop in Solver →"
                        onClicked: studio.openHistoricalHandInSolver(studio.handHistoryModel.selectedRow, 0)
                    }
                    StyledButton {
                        implicitWidth: 116; implicitHeight: 36
                        text: "Solve Turn →"
                        onClicked: studio.openHistoricalHandInSolver(studio.handHistoryModel.selectedRow, 1)
                    }
                    StyledButton {
                        implicitWidth: 116; implicitHeight: 36
                        text: "Solve River →"
                        onClicked: studio.openHistoricalHandInSolver(studio.handHistoryModel.selectedRow, 2)
                    }
                }
            }
        }
    }
}
