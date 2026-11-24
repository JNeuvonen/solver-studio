import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

Dialog {
    id: dlg
    modal: true
    dim: true
    anchors.centerIn: Overlay.overlay
    width: 860
    height: 640
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property var rankChars: ["A", "K", "Q", "J", "T", "9", "8", "7", "6", "5", "4", "3", "2"]

    background: Rectangle {
        color: Theme.bgSurface
        radius: 8
        border.width: 1
        border.color: Theme.borderDefault
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Dialog Header
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            color: "#141821"
            radius: 8

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 8
                color: "#141821"
            }
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 14

                Text {
                    text: "Range Selector — " + studio.rangeEditor.targetRole + " (NLHE)"
                    color: Theme.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                Text {
                    text: "Left-drag: paint weight   ·   Right-drag: erase"
                    color: Theme.textMuted
                    font.pixelSize: 11
                }
            }
        }

        // Body: 13x13 Interactive Grid + Right Controls
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 14
            spacing: 14

            // LEFT: Square 13x13 Interactive Range Matrix
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Item {
                    id: gridSquare
                    readonly property real side: Math.min(parent.width, parent.height)
                    width: side
                    height: side
                    anchors.centerIn: parent

                    RangePickerItem {
                        anchors.fill: parent
                        editor: studio.rangeEditor
                    }

                    // Crisp hand labels + weight % overlay (mouse transparent)
                    Grid {
                        anchors.fill: parent
                        rows: 13
                        columns: 13
                        Repeater {
                            model: 169
                            Item {
                                width: gridSquare.width / 13.0
                                height: gridSquare.height / 13.0
                                readonly property int r: Math.floor(index / 13)
                                readonly property int c: index % 13
                                readonly property string lbl: r === c
                                    ? (dlg.rankChars[r] + dlg.rankChars[c])
                                    : (c > r ? (dlg.rankChars[r] + dlg.rankChars[c] + "s")
                                             : (dlg.rankChars[c] + dlg.rankChars[r] + "o"))
                                readonly property real wt: studio.rangeEditor.cellWeights[index] || 0

                                Text {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.leftMargin: 4
                                    anchors.topMargin: 2
                                    text: lbl
                                    color: wt > 0.01 ? "#FFFFFF" : Theme.textSecondary
                                    font.family: Theme.fontSans
                                    font.pixelSize: 10
                                    font.weight: wt > 0.01 ? Font.DemiBold : Font.Normal
                                }

                                Text {
                                    visible: wt > 0.01 && wt < 0.995
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.rightMargin: 3
                                    anchors.bottomMargin: 2
                                    text: Math.round(wt * 100) + "%"
                                    color: "#E2E8F0"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 8
                                }
                            }
                        }
                    }
                }
            }

            // RIGHT: Weight Brush, Stats, Quick Actions & Preflop Presets
            ColumnLayout {
                Layout.preferredWidth: 270
                Layout.minimumWidth: 260
                Layout.maximumWidth: 280
                Layout.fillHeight: true
                spacing: 12

                // Range Summary KPI
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 62
                    radius: 6
                    color: Theme.bgElevated
                    border.width: 1
                    border.color: Theme.borderSubtle

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        ColumnLayout {
                            spacing: 2
                            Text { text: "SELECTED RANGE"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold }
                            Text {
                                text: studio.rangeEditor.rangePercent.toFixed(1) + "%"
                                color: Theme.accentHover
                                font.family: Theme.fontMono
                                font.pixelSize: 20
                                font.weight: Font.Bold
                            }
                        }
                        Item { Layout.fillWidth: true }
                        ColumnLayout {
                            spacing: 2
                            Text { text: "COMBOS"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.alignment: Qt.AlignRight }
                            Text {
                                text: studio.rangeEditor.totalCombos.toFixed(1) + " / 1326"
                                color: Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                Layout.alignment: Qt.AlignRight
                            }
                        }
                    }
                }

                // Weight Brush Slider + Quick Weights (exact PioSOLVER style)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 112
                    radius: 6
                    color: Theme.bgElevated
                    border.width: 1
                    border.color: Theme.borderSubtle

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Paint Weight"; color: Theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: Math.round(studio.rangeEditor.brushWeight * 100) + "%"
                                color: Theme.accentHover
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                font.weight: Font.Bold
                            }
                        }

                        Slider {
                            id: weightSlider
                            Layout.fillWidth: true
                            from: 0.0
                            to: 1.0
                            stepSize: 0.05
                            value: studio.rangeEditor.brushWeight
                            onMoved: studio.rangeEditor.brushWeight = value

                            background: Rectangle {
                                x: weightSlider.leftPadding
                                y: weightSlider.topPadding + weightSlider.availableHeight / 2 - height / 2
                                width: weightSlider.availableWidth
                                height: 5
                                radius: 3
                                color: Theme.bgCanvas
                                Rectangle {
                                    width: weightSlider.visualPosition * parent.width
                                    height: parent.height
                                    radius: 3
                                    color: Theme.accent
                                }
                            }
                            handle: Rectangle {
                                x: weightSlider.leftPadding + weightSlider.visualPosition * (weightSlider.availableWidth - width)
                                y: weightSlider.topPadding + weightSlider.availableHeight / 2 - height / 2
                                width: 14; height: 14; radius: 7
                                color: "#FFFFFF"
                                border.color: Theme.accent
                                border.width: 2
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Repeater {
                                model: [1.0, 0.75, 0.5, 0.25, 0.0]
                                StyledButton {
                                    Layout.fillWidth: true
                                    implicitWidth: 40
                                    implicitHeight: 24
                                    text: Math.round(modelData * 100) + "%"
                                    active: Math.abs(studio.rangeEditor.brushWeight - modelData) < 0.01
                                    onClicked: studio.rangeEditor.brushWeight = modelData
                                }
                            }
                        }
                    }
                }

                // Quick Operations
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    StyledButton { Layout.fillWidth: true; implicitHeight: 26; text: "Select All"; onClicked: studio.rangeEditor.selectAll() }
                    StyledButton { Layout.fillWidth: true; implicitHeight: 26; text: "Clear"; onClicked: studio.rangeEditor.clearAll() }
                    StyledButton { Layout.fillWidth: true; implicitHeight: 26; text: "Invert"; onClicked: studio.rangeEditor.invertWeights() }
                }

                // PioSOLVER-style Saved Range Preset Library + Save Custom
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 6
                    color: Theme.bgElevated
                    border.width: 1
                    border.color: Theme.borderSubtle

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        Text { text: "Range Presets (click to load)"; color: Theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }

                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 4
                            model: studio.individualPresets

                            delegate: Rectangle {
                                width: ListView.view.width
                                height: 32
                                radius: 4
                                color: presetMa.containsMouse ? Theme.bgHover : Theme.bgSurface
                                border.width: 1
                                border.color: Theme.borderSubtle

                                MouseArea {
                                    id: presetMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: studio.rangeEditor.applyFromText(modelData.range)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 6

                                    Rectangle {
                                        height: 18
                                        width: catLbl.implicitWidth + 8
                                        radius: 3
                                        color: modelData.category === "Custom"
                                               ? Qt.rgba(52/255, 211/255, 153/255, 0.18)
                                               : Qt.rgba(99/255, 102/255, 241/255, 0.18)
                                        Text {
                                            id: catLbl
                                            anchors.centerIn: parent
                                            text: modelData.category === "HUNL 100bb" ? "HUNL"
                                                : (modelData.category === "6-Max 100bb" ? "6Max" : modelData.category)
                                            color: modelData.category === "Custom" ? Theme.positive : Theme.accentHover
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.name
                                        color: Theme.textPrimary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        // Save Custom Range to ~/.config/SolverStudio/custom_ranges.json
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            TextField {
                                id: customNameField
                                Layout.fillWidth: true
                                implicitHeight: 26
                                placeholderText: "Save range as..."
                                placeholderTextColor: Theme.textMuted
                                color: Theme.textPrimary
                                font.pixelSize: 11
                                background: Rectangle {
                                    radius: 4
                                    color: Theme.bgCanvas
                                    border.width: 1
                                    border.color: customNameField.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                                }
                            }
                            StyledButton {
                                text: "Save"
                                implicitWidth: 52
                                implicitHeight: 26
                                onClicked: {
                                    if (customNameField.text.trim().length > 0) {
                                        studio.saveCustomRangePreset(customNameField.text)
                                        customNameField.text = ""
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Bottom: Live Synced Pio Text String + OK / Cancel
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 92
            color: "#141821"

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                TextField {
                    id: rangeTextField
                    Layout.fillWidth: true
                    implicitHeight: 28
                    text: studio.rangeEditor.rangeString
                    color: Theme.textPrimary
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    selectByMouse: true
                    background: Rectangle {
                        radius: 4
                        color: Theme.bgElevated
                        border.width: 1
                        border.color: rangeTextField.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                    }
                    onEditingFinished: studio.rangeEditor.applyFromText(text)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    StyledButton {
                        text: "Cancel"
                        implicitWidth: 84
                        implicitHeight: 30
                        onClicked: dlg.close()
                    }
                    StyledButton {
                        text: "OK"
                        primary: true
                        implicitWidth: 96
                        implicitHeight: 30
                        onClicked: {
                            studio.commitRangeEditor()
                            dlg.close()
                        }
                    }
                }
            }
        }
    }
}
