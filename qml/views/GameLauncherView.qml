import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import SolverStudio

Item {
    id: launcher

    property bool selectedPlo4: false
    property int selectedStreet: 2   // 0=Flop, 1=Turn, 2=River
    property string selectedTemplate: "3bp"

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 740)
        spacing: 22

        // Title
        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 4
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "New Postflop Tree"
                color: Theme.textPrimary
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Select the game format to configure. Game format is locked once tree creation starts."
                color: Theme.textSecondary
                font.pixelSize: 13
            }
        }

        // Two Game Format Cards: NLHE vs PLO4
        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            // NLHE Card
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 164
                radius: 8
                color: !launcher.selectedPlo4 ? Theme.bgActive : (nlheMa.containsMouse ? Theme.bgHover : Theme.bgSurface)
                border.width: !launcher.selectedPlo4 ? 2 : 1
                border.color: !launcher.selectedPlo4 ? Theme.accent : Theme.borderSubtle

                MouseArea {
                    id: nlheMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: launcher.selectedPlo4 = false
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "No-Limit Hold'em"; color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            width: 48; height: 22; radius: 4
                            color: Qt.rgba(56/255, 189/255, 248/255, 0.18)
                            Text { anchors.centerIn: parent; text: "NLHE"; color: Theme.info; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "2 hole cards · 1,326 combos. Includes Pio-style 13×13 visual Range Selector with drag weights and 13×13 Strategy Matrix Browser."
                        color: Theme.textSecondary
                        font.pixelSize: 12
                    }

                    Item { Layout.fillHeight: true }
                    Text {
                        text: "Backend: C++23 CPU / CUDA GPU DCFR"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                }
            }

            // PLO4 Card
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 164
                radius: 8
                color: launcher.selectedPlo4 ? Theme.bgActive : (ploMa.containsMouse ? Theme.bgHover : Theme.bgSurface)
                border.width: launcher.selectedPlo4 ? 2 : 1
                border.color: launcher.selectedPlo4 ? Theme.accent : Theme.borderSubtle

                MouseArea {
                    id: ploMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: launcher.selectedPlo4 = true
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Pot-Limit Omaha"; color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            width: 48; height: 22; radius: 4
                            color: Qt.rgba(99/255, 102/255, 241/255, 0.22)
                            Text { anchors.centerIn: parent; text: "PLO4"; color: Theme.accentHover; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "4 hole cards · 270,725 combos. PPT / Monker range syntax, GPU-resident BF16 DCFR solver, and Hand-Category + Blocker Browser."
                        color: Theme.textSecondary
                        font.pixelSize: 12
                    }

                    Item { Layout.fillHeight: true }
                    Text {
                        text: "Backend: CUDA RTX 5070 Ti (Active Compaction)"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                }
            }
        }

        // Starting Street & Starting Template
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 82
            radius: 8
            color: Theme.bgSurface
            border.width: 1
            border.color: Theme.borderSubtle

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 24

                ColumnLayout {
                    spacing: 6
                    Text { text: "Starting Street"; color: Theme.textMuted; font.pixelSize: 11; font.weight: Font.DemiBold }
                    Row {
                        spacing: 4
                        Repeater {
                            model: ["Flop", "Turn", "River"]
                            StyledButton {
                                text: modelData
                                implicitWidth: 68; implicitHeight: 28
                                active: launcher.selectedStreet === index
                                onClicked: launcher.selectedStreet = index
                            }
                        }
                    }
                }

                Rectangle { width: 1; height: 42; color: Theme.borderSubtle }

                ColumnLayout {
                    spacing: 6
                    Text { text: "Starting Template"; color: Theme.textMuted; font.pixelSize: 11; font.weight: Font.DemiBold }
                    Row {
                        spacing: 4
                        Repeater {
                            model: [
                                { label: "3-Bet Pot", key: "3bp" },
                                { label: "Single Raised Pot", key: "srp" },
                                { label: "Blank Tree", key: "empty" }
                            ]
                            StyledButton {
                                text: modelData.label
                                implicitHeight: 28
                                active: launcher.selectedTemplate === modelData.key
                                onClicked: launcher.selectedTemplate = modelData.key
                            }
                        }
                    }
                }
            }
        }

        // Primary CTA
        StyledButton {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 240
            implicitHeight: 40
            primary: true
            text: "Create " + (launcher.selectedPlo4 ? "PLO4" : "NLHE") + " Tree →"
            onClicked: studio.createNewTree(launcher.selectedPlo4, launcher.selectedStreet, launcher.selectedTemplate)
        }
    }
}
