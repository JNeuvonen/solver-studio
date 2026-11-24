import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

ColumnLayout {
    id: root
    spacing: 20

    property bool showAdvanced: false
    property bool showRawRanges: false
    property int activeSizingStreet: studio.startStreet
    readonly property var ranks: ["A", "K", "Q", "J", "T", "9", "8", "7", "6", "5", "4", "3", "2"]
    readonly property var suits: [
        { code: "s", glyph: "♠", color: Theme.suitSpade },
        { code: "h", glyph: "♥", color: Theme.suitHeart },
        { code: "d", glyph: "♦", color: Theme.suitDiamond },
        { code: "c", glyph: "♣", color: Theme.suitClub }
    ]
    readonly property var betChipOptions: [25, 33, 50, 75, 100, 150]

    // Compact numeric pill for Pot / Stack / Advanced params
    component MetricInput: TextField {
        color: Theme.textPrimary
        font.family: Theme.fontMono
        font.pixelSize: 13
        font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignHCenter
        selectByMouse: true
        implicitWidth: 68
        implicitHeight: 30
        background: Rectangle {
            radius: 6
            color: Theme.bgElevated
            border.width: parent.activeFocus ? 1 : 0
            border.color: Theme.borderAccent
        }
    }

    // =========================================================================
    // 1. HERO VISUAL MATCHUP & BOARD BAR (Poker-Native, Zero Clutter)
    // =========================================================================
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 84
        radius: Theme.radiusLg
        color: Theme.bgSurface

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            spacing: 24

            // Visual Formation & Preset Selector
            ColumnLayout {
                spacing: 4
                Text { text: "FORMATION"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                ComboBox {
                    id: spotCombo
                    implicitWidth: 270
                    implicitHeight: 34
                    model: studio.spotPresets
                    textRole: "name"
                    onActivated: function(idx) {
                        if (idx >= 0 && idx < studio.spotPresets.length) {
                            studio.applySpotPreset(studio.spotPresets[idx].id)
                        }
                    }
                    contentItem: Text {
                        leftPadding: 10; rightPadding: 24
                        text: spotCombo.displayText
                        font.family: Theme.fontSans
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: Theme.textPrimary
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    background: Rectangle {
                        radius: 7
                        color: Theme.bgElevated
                    }
                    popup: Popup {
                        y: spotCombo.height + 4
                        width: spotCombo.width
                        padding: 4
                        background: Rectangle { color: Theme.bgElevated; border.width: 1; border.color: Theme.borderDefault; radius: 8 }
                        contentItem: ListView { clip: true; implicitHeight: Math.min(contentHeight, 240); model: spotCombo.delegateModel }
                    }
                    delegate: ItemDelegate {
                        width: spotCombo.width - 8; height: 32
                        highlighted: spotCombo.highlightedIndex === index
                        contentItem: Text { text: modelData.name; color: highlighted ? "#FFFFFF" : Theme.textPrimary; font.pixelSize: 12; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                        background: Rectangle { radius: 5; color: highlighted ? Theme.accent : "transparent" }
                    }
                }
            }

            // Visual Pot, Effective Stack & SPR
            RowLayout {
                spacing: 14

                ColumnLayout {
                    spacing: 4
                    Text { text: "POT"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    MetricInput {
                        text: Number(studio.pot.toFixed(1)).toString()
                        onEditingFinished: { var v = parseFloat(text); if (!isNaN(v) && v > 0) studio.pot = v }
                    }
                }

                ColumnLayout {
                    spacing: 4
                    Text { text: "EFF. STACK"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    MetricInput {
                        text: Number(studio.stack.toFixed(1)).toString()
                        onEditingFinished: { var v = parseFloat(text); if (!isNaN(v) && v > 0) studio.stack = v }
                    }
                }

                ColumnLayout {
                    spacing: 4
                    Text { text: "SPR"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Rectangle {
                        implicitWidth: 62; implicitHeight: 30; radius: 6
                        color: Qt.rgba(91/255, 110/255, 245/255, 0.14)
                        Text {
                            anchors.centerIn: parent
                            text: (studio.pot > 0 ? (studio.stack / studio.pot).toFixed(2) : "0.0")
                            color: Theme.accentHover
                            font.family: Theme.fontMono
                            font.pixelSize: 13
                            font.weight: Font.Bold
                        }
                    }
                }

                ColumnLayout {
                    spacing: 4
                    Text { text: "RAKE"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Rectangle {
                        implicitWidth: rakeTxt.implicitWidth + 16; implicitHeight: 30; radius: 6
                        color: Theme.bgElevated
                        Text {
                            id: rakeTxt
                            anchors.centerIn: parent
                            text: studio.rakePct > 0.01
                                  ? (studio.rakePct.toFixed(0) + "% / " + studio.rakeCap.toFixed(0) + "bb")
                                  : "No Rake"
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }
                }
            }

            Item { Layout.fillWidth: true }

            // Visual Board Cards (large tactile 4-color cards; click to open Deck Picker popover!)
            RowLayout {
                spacing: 12

                ColumnLayout {
                    spacing: 4
                    Text {
                        text: "BOARD  (" + (studio.startStreet === 0 ? "FLOP" : (studio.startStreet === 1 ? "TURN" : "RIVER")) + ")"
                        color: Theme.textMuted
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        font.letterSpacing: 0.8
                    }
                    Row {
                        spacing: 6
                        Repeater {
                            model: (studio.startStreet === 0 ? 3 : (studio.startStreet === 1 ? 4 : 5))
                            Item {
                                width: 42; height: 48
                                readonly property string tok: index < studio.boardCards.length ? studio.boardCards[index] : ""
                                readonly property string rCh: tok.length >= 1 ? tok.charAt(0).toUpperCase() : ""
                                readonly property string sCh: tok.length >= 2 ? tok.charAt(1).toLowerCase() : ""
                                readonly property color sCol: sCh === "h" ? Theme.suitHeart
                                                            : sCh === "d" ? Theme.suitDiamond
                                                            : sCh === "c" ? Theme.suitClub : Theme.suitSpade
                                readonly property string sGlyph: sCh === "h" ? "♥" : sCh === "d" ? "♦" : sCh === "c" ? "♣" : "♠"

                                Rectangle {
                                    anchors.fill: parent
                                    radius: 7
                                    color: tok.length > 0 ? Theme.bgElevated : Theme.bgCanvas
                                    border.width: 1
                                    border.color: tok.length > 0
                                                  ? Qt.rgba(sCol.r, sCol.g, sCol.b, 0.42)
                                                  : (cardSlotMa.containsMouse ? Theme.borderAccent : Theme.borderSubtle)

                                    Column {
                                        visible: tok.length > 0
                                        anchors.centerIn: parent
                                        spacing: -2
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: rCh
                                            color: sCol
                                            font.family: Theme.fontMono
                                            font.pixelSize: 17
                                            font.weight: Font.Bold
                                        }
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: sGlyph
                                            color: sCol
                                            font.pixelSize: 13
                                        }
                                    }

                                    Text {
                                        visible: tok.length === 0
                                        anchors.centerIn: parent
                                        text: "+"
                                        color: Theme.textMuted
                                        font.pixelSize: 18
                                    }

                                    MouseArea {
                                        id: cardSlotMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: deckPopup.open()
                                    }
                                }
                            }
                        }
                    }
                }

                // Street pills right next to the board
                ColumnLayout {
                    spacing: 4
                    Text { text: "STREET"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Row {
                        spacing: 4
                        Repeater {
                            model: ["Flop", "Turn", "River"]
                            StyledButton {
                                text: modelData
                                implicitWidth: 52; implicitHeight: 30
                                active: studio.startStreet === index
                                onClicked: {
                                    studio.startStreet = index
                                    root.activeSizingStreet = index
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // 2. MAIN TWO-COLUMN CANVAS: LEFT = VISUAL RANGES & SIZINGS, RIGHT = SOLVE & CONVERGENCE
    // =========================================================================
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 20

        // LEFT COLUMN (63%): Compact Interactive Range Visuals + All-Streets Bet Sizing Matrix
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 63
            spacing: 16

            // A. Side-by-Side Poker-Native Range Visualizations (compact height so Bet Sizes breathe!)
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 372
                Layout.maximumHeight: 390
                spacing: 16

                // OOP Range Card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusLg
                    color: Theme.bgSurface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                spacing: 2
                                Row {
                                    spacing: 8
                                    Text { text: "OOP Range"; color: Theme.textPrimary; font.pixelSize: 15; font.weight: Font.DemiBold }
                                    Rectangle {
                                        height: 18; width: 32; radius: 4
                                        color: Qt.rgba(99/255, 102/255, 241/255, 0.2)
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text { anchors.centerIn: parent; text: "BB"; color: Theme.accentHover; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                                    }
                                }
                                Text {
                                    text: studio.isPlo4
                                          ? ("~" + studio.estOopCombos.toLocaleString() + " active combos")
                                          : (studio.oopPreviewEditor.totalCombos.toFixed(1) + " combos  ·  " + studio.oopPreviewEditor.rangePercent.toFixed(1) + "%")
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                }
                            }
                            Item { Layout.fillWidth: true }
                            ComboBox {
                                id: oopPloPreset
                                visible: studio.isPlo4
                                implicitWidth: 148; implicitHeight: 28
                                model: studio.individualPresets
                                textRole: "name"
                                displayText: "Load Preset..."
                                onActivated: function(idx) {
                                    if (idx >= 0 && idx < studio.individualPresets.length) {
                                        studio.applyIndividualRange(false, studio.individualPresets[idx].range)
                                    }
                                }
                                contentItem: Text {
                                    leftPadding: 8; rightPadding: 18
                                    text: oopPloPreset.displayText
                                    color: Theme.textSecondary; font.pixelSize: 11; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                                }
                                background: Rectangle { radius: 5; color: Theme.bgElevated }
                            }
                            StyledButton {
                                visible: !studio.isPlo4
                                text: "Edit Range"
                                implicitWidth: 92; implicitHeight: 30
                                onClicked: studio.openRangeEditor("OOP")
                            }
                        }

                        // NLHE: Live GPU 13x13 Range Preview with crisp AA-22 card labels (click to edit!)
                        Item {
                            visible: !studio.isPlo4 && !root.showRawRanges
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            Item {
                                id: oopGridBox
                                readonly property real side: Math.min(parent.width, parent.height)
                                width: side; height: side
                                anchors.centerIn: parent

                                RangePickerItem {
                                    anchors.fill: parent
                                    editor: studio.oopPreviewEditor
                                    readOnly: true
                                }

                                Grid {
                                    anchors.fill: parent
                                    rows: 13; columns: 13
                                    Repeater {
                                        model: 169
                                        Item {
                                            width: oopGridBox.width / 13.0
                                            height: oopGridBox.height / 13.0
                                            readonly property int r: Math.floor(index / 13)
                                            readonly property int c: index % 13
                                            readonly property string lbl: r === c
                                                ? (root.ranks[r] + root.ranks[c])
                                                : (c > r ? (root.ranks[r] + root.ranks[c] + "s")
                                                         : (root.ranks[c] + root.ranks[r] + "o"))
                                            readonly property real wt: studio.oopPreviewEditor.cellWeights[index] || 0

                                            Text {
                                                anchors.centerIn: parent
                                                text: lbl
                                                color: wt > 0.01 ? "#F8FAFC" : "#4B5870"
                                                font.family: Theme.fontSans
                                                font.pixelSize: Math.max(8, Math.min(11, oopGridBox.width / 34))
                                                font.weight: wt > 0.01 ? Font.DemiBold : Font.Normal
                                                style: wt > 0.01 ? Text.Outline : Text.Normal
                                                styleColor: Qt.rgba(0, 0, 0, 0.45)
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: studio.openRangeEditor("OOP")
                                }
                            }
                        }

                        // PLO4 Composition Bars (poker-native visual breakdown!)
                        ColumnLayout {
                            visible: studio.isPlo4
                            Layout.fillWidth: true
                            spacing: 7

                            Repeater {
                                model: studio.oopPloStats
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Text { text: modelData.label; color: Theme.textSecondary; font.pixelSize: 11; Layout.preferredWidth: 126 }
                                    Rectangle {
                                        Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: Theme.bgCanvas
                                        Rectangle {
                                            width: parent.width * Math.min(1.0, modelData.pct / 100.0)
                                            height: parent.height; radius: 4; color: modelData.color
                                        }
                                    }
                                    Text {
                                        text: modelData.pct.toFixed(1) + "%"
                                        color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 11
                                        Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight
                                    }
                                }
                            }
                        }

                        // PLO4 or Advanced Raw Syntax Mode
                        Rectangle {
                            visible: studio.isPlo4 || root.showRawRanges
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 54
                            radius: Theme.radiusMd
                            color: Theme.bgElevated

                            Flickable {
                                anchors.fill: parent
                                anchors.margins: 12
                                contentWidth: width
                                contentHeight: oopRawEdit.implicitHeight
                                clip: true

                                TextEdit {
                                    id: oopRawEdit
                                    width: parent.width
                                    text: studio.oopRangeStr
                                    wrapMode: TextEdit.Wrap
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    selectByMouse: true
                                    onEditingFinished: {
                                        studio.oopRangeStr = text
                                        studio.estimateTree()
                                    }
                                }
                            }
                        }
                    }
                }

                // IP Range Card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusLg
                    color: Theme.bgSurface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                spacing: 2
                                Row {
                                    spacing: 8
                                    Text { text: "IP Range"; color: Theme.textPrimary; font.pixelSize: 15; font.weight: Font.DemiBold }
                                    Rectangle {
                                        height: 18; width: 38; radius: 4
                                        color: Qt.rgba(52/255, 211/255, 153/255, 0.18)
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text { anchors.centerIn: parent; text: "BTN"; color: Theme.positive; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                                    }
                                }
                                Text {
                                    text: studio.isPlo4
                                          ? ("~" + studio.estIpCombos.toLocaleString() + " active combos")
                                          : (studio.ipPreviewEditor.totalCombos.toFixed(1) + " combos  ·  " + studio.ipPreviewEditor.rangePercent.toFixed(1) + "%")
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                }
                            }
                            Item { Layout.fillWidth: true }
                            ComboBox {
                                id: ipPloPreset
                                visible: studio.isPlo4
                                implicitWidth: 148; implicitHeight: 28
                                model: studio.individualPresets
                                textRole: "name"
                                displayText: "Load Preset..."
                                onActivated: function(idx) {
                                    if (idx >= 0 && idx < studio.individualPresets.length) {
                                        studio.applyIndividualRange(true, studio.individualPresets[idx].range)
                                    }
                                }
                                contentItem: Text {
                                    leftPadding: 8; rightPadding: 18
                                    text: ipPloPreset.displayText
                                    color: Theme.textSecondary; font.pixelSize: 11; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                                }
                                background: Rectangle { radius: 5; color: Theme.bgElevated }
                            }
                            StyledButton {
                                visible: !studio.isPlo4
                                text: "Edit Range"
                                implicitWidth: 92; implicitHeight: 30
                                onClicked: studio.openRangeEditor("IP")
                            }
                        }

                        // NLHE: Live GPU 13x13 Range Preview with crisp AA-22 card labels
                        Item {
                            visible: !studio.isPlo4 && !root.showRawRanges
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            Item {
                                id: ipGridBox
                                readonly property real side: Math.min(parent.width, parent.height)
                                width: side; height: side
                                anchors.centerIn: parent

                                RangePickerItem {
                                    anchors.fill: parent
                                    editor: studio.ipPreviewEditor
                                    readOnly: true
                                }

                                Grid {
                                    anchors.fill: parent
                                    rows: 13; columns: 13
                                    Repeater {
                                        model: 169
                                        Item {
                                            width: ipGridBox.width / 13.0
                                            height: ipGridBox.height / 13.0
                                            readonly property int r: Math.floor(index / 13)
                                            readonly property int c: index % 13
                                            readonly property string lbl: r === c
                                                ? (root.ranks[r] + root.ranks[c])
                                                : (c > r ? (root.ranks[r] + root.ranks[c] + "s")
                                                         : (root.ranks[c] + root.ranks[r] + "o"))
                                            readonly property real wt: studio.ipPreviewEditor.cellWeights[index] || 0

                                            Text {
                                                anchors.centerIn: parent
                                                text: lbl
                                                color: wt > 0.01 ? "#F8FAFC" : "#4B5870"
                                                font.family: Theme.fontSans
                                                font.pixelSize: Math.max(8, Math.min(11, ipGridBox.width / 34))
                                                font.weight: wt > 0.01 ? Font.DemiBold : Font.Normal
                                                style: wt > 0.01 ? Text.Outline : Text.Normal
                                                styleColor: Qt.rgba(0, 0, 0, 0.45)
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: studio.openRangeEditor("IP")
                                }
                            }
                        }

                        // PLO4 Composition Bars (poker-native visual breakdown!)
                        ColumnLayout {
                            visible: studio.isPlo4
                            Layout.fillWidth: true
                            spacing: 7

                            Repeater {
                                model: studio.ipPloStats
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Text { text: modelData.label; color: Theme.textSecondary; font.pixelSize: 11; Layout.preferredWidth: 126 }
                                    Rectangle {
                                        Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: Theme.bgCanvas
                                        Rectangle {
                                            width: parent.width * Math.min(1.0, modelData.pct / 100.0)
                                            height: parent.height; radius: 4; color: modelData.color
                                        }
                                    }
                                    Text {
                                        text: modelData.pct.toFixed(1) + "%"
                                        color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 11
                                        Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight
                                    }
                                }
                            }
                        }

                        // PLO4 or Advanced Raw Syntax Mode
                        Rectangle {
                            visible: studio.isPlo4 || root.showRawRanges
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 54
                            radius: Theme.radiusMd
                            color: Theme.bgElevated

                            Flickable {
                                anchors.fill: parent
                                anchors.margins: 12
                                contentWidth: width
                                contentHeight: ipRawEdit.implicitHeight
                                clip: true

                                TextEdit {
                                    id: ipRawEdit
                                    width: parent.width
                                    text: studio.ipRangeStr
                                    wrapMode: TextEdit.Wrap
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    selectByMouse: true
                                    onEditingFinished: {
                                        studio.ipRangeStr = text
                                        studio.estimateTree()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // B. All-Streets Bet Sizes (Flop, Turn & River visible simultaneously!)
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.bgSurface

                ColumnLayout {
                    id: sizingCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Text { text: "Bet Sizes (% of pot)"; color: Theme.textPrimary; font.pixelSize: 14; font.weight: Font.DemiBold }
                        Text { text: "Type any custom % + Enter · Click × to remove"; color: Theme.textMuted; font.pixelSize: 11 }

                        Item { Layout.fillWidth: true }

                        StyledButton {
                            visible: !studio.isPlo4
                            text: root.showRawRanges ? "Visual Ranges" : "Raw Syntax"
                            implicitHeight: 26; implicitWidth: 96
                            active: root.showRawRanges
                            onClicked: root.showRawRanges = !root.showRawRanges
                        }

                        StyledButton {
                            text: root.showAdvanced ? "Advanced ▾" : "Advanced ▸"
                            implicitHeight: 26; implicitWidth: 98
                            active: root.showAdvanced
                            onClicked: root.showAdvanced = !root.showAdvanced
                        }
                    }

                    // Column headers
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Text { text: "STREET"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7; Layout.preferredWidth: 46 }
                        Text { text: "OOP BETS"; color: Theme.accentHover; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7; Layout.fillWidth: true; Layout.preferredWidth: 38 }
                        Text { text: "IP BETS"; color: Theme.positive; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7; Layout.fillWidth: true; Layout.preferredWidth: 38 }
                        Text { text: "RAISES"; color: Theme.warning; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.7; Layout.fillWidth: true; Layout.preferredWidth: 24 }
                    }

                    // Flop, Turn, River rows all visible at once!
                    Repeater {
                        model: [
                            { street: 0, label: "Flop" },
                            { street: 1, label: "Turn" },
                            { street: 2, label: "River" }
                        ]

                        Rectangle {
                            id: streetRowCard
                            property int st: modelData.street
                            property bool activeStreet: st >= studio.startStreet
                            Layout.fillWidth: true
                            Layout.preferredHeight: 42
                            radius: 8
                            color: activeStreet ? Theme.bgElevated : "transparent"
                            opacity: activeStreet ? 1.0 : 0.35

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 14

                                Text {
                                    text: modelData.label
                                    color: streetRowCard.activeStreet ? Theme.textPrimary : Theme.textMuted
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    Layout.preferredWidth: 44
                                }

                                // OOP Chips + inline "+ %"
                                Flow {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 38
                                    spacing: 5
                                    enabled: streetRowCard.activeStreet

                                    Repeater {
                                        model: (studio.oopFlopBets + studio.oopTurnBets + studio.oopRiverBets).length >= 0
                                               ? studio.betChipsFor(streetRowCard.st, false) : []
                                        Rectangle {
                                            height: 26
                                            width: oChipRow.implicitWidth + 14
                                            radius: 5
                                            color: Theme.bgActive
                                            border.width: 1
                                            border.color: Theme.borderAccent

                                            Row {
                                                id: oChipRow
                                                anchors.centerIn: parent
                                                spacing: 5
                                                Text { text: modelData + "%"; color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.DemiBold }
                                                Text {
                                                    text: "×"
                                                    color: rmOMa.containsMouse ? Theme.danger : Theme.textMuted
                                                    font.pixelSize: 12
                                                    MouseArea {
                                                        id: rmOMa
                                                        anchors.fill: parent; anchors.margins: -4
                                                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                        onClicked: studio.removeBetChip(streetRowCard.st, false, modelData)
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    TextField {
                                        width: 64; height: 26
                                        placeholderText: "+ %"
                                        placeholderTextColor: Theme.textMuted
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono; font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        background: Rectangle {
                                            radius: 5; color: Theme.bgCanvas
                                            border.width: 1; border.color: parent.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                                        }
                                        onAccepted: {
                                            var v = parseFloat(text)
                                            if (!isNaN(v) && v > 0) {
                                                studio.addBetChip(streetRowCard.st, false, v)
                                                text = ""
                                            }
                                        }
                                    }
                                }

                                // IP Chips + inline "+ %"
                                Flow {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 38
                                    spacing: 5
                                    enabled: streetRowCard.activeStreet

                                    Repeater {
                                        model: (studio.ipFlopBets + studio.ipTurnBets + studio.ipRiverBets).length >= 0
                                               ? studio.betChipsFor(streetRowCard.st, true) : []
                                        Rectangle {
                                            height: 26
                                            width: iChipRow.implicitWidth + 14
                                            radius: 5
                                            color: Theme.bgActive
                                            border.width: 1
                                            border.color: Qt.rgba(52/255, 211/255, 153/255, 0.55)

                                            Row {
                                                id: iChipRow
                                                anchors.centerIn: parent
                                                spacing: 5
                                                Text { text: modelData + "%"; color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.DemiBold }
                                                Text {
                                                    text: "×"
                                                    color: rmIMa.containsMouse ? Theme.danger : Theme.textMuted
                                                    font.pixelSize: 12
                                                    MouseArea {
                                                        id: rmIMa
                                                        anchors.fill: parent; anchors.margins: -4
                                                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                        onClicked: studio.removeBetChip(streetRowCard.st, true, modelData)
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    TextField {
                                        width: 56; height: 26
                                        placeholderText: "+ %"
                                        placeholderTextColor: Theme.textMuted
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono; font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        background: Rectangle {
                                            radius: 5; color: Theme.bgCanvas
                                            border.width: 1; border.color: parent.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                                        }
                                        onAccepted: {
                                            var v = parseFloat(text)
                                            if (!isNaN(v) && v > 0) {
                                                studio.addBetChip(streetRowCard.st, true, v)
                                                text = ""
                                            }
                                        }
                                    }
                                }

                                // Raise Chips + inline "+ %" per street
                                Flow {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 24
                                    spacing: 5
                                    enabled: streetRowCard.activeStreet

                                    Repeater {
                                        model: (studio.flopRaises + studio.turnRaises + studio.oopRaises).length >= 0
                                               ? studio.raiseChipsFor(streetRowCard.st) : []
                                        Rectangle {
                                            height: 26
                                            width: rChipRow.implicitWidth + 14
                                            radius: 5
                                            color: Theme.bgActive
                                            border.width: 1
                                            border.color: Qt.rgba(245/255, 158/255, 11/255, 0.55)

                                            Row {
                                                id: rChipRow
                                                anchors.centerIn: parent
                                                spacing: 5
                                                Text { text: modelData + "%"; color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.DemiBold }
                                                Text {
                                                    text: "×"
                                                    color: rmRMa.containsMouse ? Theme.danger : Theme.textMuted
                                                    font.pixelSize: 12
                                                    MouseArea {
                                                        id: rmRMa
                                                        anchors.fill: parent; anchors.margins: -4
                                                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                        onClicked: studio.removeRaiseChip(streetRowCard.st, modelData)
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    TextField {
                                        width: 56; height: 26
                                        placeholderText: "+ %"
                                        placeholderTextColor: Theme.textMuted
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono; font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        background: Rectangle {
                                            radius: 5; color: Theme.bgCanvas
                                            border.width: 1; border.color: parent.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                                        }
                                        onAccepted: {
                                            var v = parseFloat(text)
                                            if (!isNaN(v) && v > 0) {
                                                studio.addRaiseChip(streetRowCard.st, v)
                                                text = ""
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Progressive Disclosure: Advanced Tree & Solver Settings
                    GridLayout {
                        visible: root.showAdvanced
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        columns: 6
                        rowSpacing: 8
                        columnSpacing: 12

                        Text { text: "Raise %"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.oopRaises
                            onEditingFinished: { studio.oopRaises = text; studio.ipRaises = text; studio.estimateTree() }
                        }
                        Text { text: "All-in %"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.allinThresholdPct.toFixed(0)
                            onEditingFinished: { var v = parseFloat(text); if (!isNaN(v)) studio.allinThresholdPct = v }
                        }
                        Text { text: "Max Raises"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.maxRaises.toString()
                            onEditingFinished: { var v = parseInt(text); if (!isNaN(v)) studio.maxRaises = v }
                        }

                        Text { text: "Rake %"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.rakePct.toFixed(1)
                            onEditingFinished: { var v = parseFloat(text); if (!isNaN(v)) studio.rakePct = v }
                        }
                        Text { text: "Target dEV"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.targetAccuracyPct.toFixed(3)
                            onEditingFinished: { var v = parseFloat(text); if (!isNaN(v)) studio.targetAccuracyPct = v }
                        }
                        Text { text: "Max Iters"; color: Theme.textMuted; font.pixelSize: 11 }
                        MetricInput {
                            text: studio.maxIterations.toString()
                            onEditingFinished: { var v = parseInt(text); if (!isNaN(v)) studio.maxIterations = v }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }
        }

        // RIGHT COLUMN (37%): Solve Controls, Hero KPIs & GPU Convergence Visualization
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 37
            radius: Theme.radiusLg
            color: Theme.bgSurface

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 22
                spacing: 20

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        spacing: 2
                        Text { text: "Equilibrium Solver"; color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.DemiBold }
                        Text {
                            text: studio.estActiveCombos.toLocaleString() + " active combos  ·  " + studio.estActionNodes + " nodes  ·  ~" + studio.estMemoryMb.toFixed(1) + " MB"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }
                }

                // Primary Actions
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    StyledButton {
                        Layout.fillWidth: true
                        implicitHeight: 44
                        primary: true
                        enabled: !studio.solving
                        text: studio.solving ? ("Solving · Iter " + studio.iteration + "...") : "Solve Spot"
                        onClicked: {
                            if (studio.isPlo4 || root.showRawRanges) {
                                studio.oopRangeStr = oopRawEdit.text
                                studio.ipRangeStr = ipRawEdit.text
                            }
                            studio.startSolve()
                        }
                    }

                    StyledButton {
                        visible: studio.solving
                        implicitWidth: 84
                        implicitHeight: 44
                        text: "Stop"
                        onClicked: studio.stopSolve()
                    }

                    StyledButton {
                        visible: !studio.solving && studio.hasSolution
                        implicitWidth: 146
                        implicitHeight: 44
                        active: true
                        text: "Explore Solution →"
                        onClicked: studio.activeMode = 1
                    }
                }

                // Large Legible Solution KPI Grid
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    rowSpacing: 12
                    columnSpacing: 12

                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 76; radius: 10; color: Theme.bgElevated
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 14; spacing: 3
                            Text { text: "EXPLOITABILITY (dEV)"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                            Text {
                                text: studio.hasSolution ? (studio.exploitabilityPct.toFixed(3) + "%") : "—"
                                color: studio.hasSolution ? Theme.positive : Theme.textMuted
                                font.family: Theme.fontMono; font.pixelSize: 22; font.weight: Font.Bold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 76; radius: 10; color: Theme.bgElevated
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 14; spacing: 3
                            Text { text: "SOLVE TIME"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                            Text {
                                text: studio.hasSolution ? (studio.elapsedMs.toFixed(0) + " ms") : "—"
                                color: Theme.textPrimary
                                font.family: Theme.fontMono; font.pixelSize: 22; font.weight: Font.Bold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 68; radius: 10; color: Theme.bgElevated
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "OOP EV (BB)"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                            Text {
                                text: studio.hasSolution ? studio.oopEv.toFixed(2) : "—"
                                color: Theme.accentHover
                                font.family: Theme.fontMono; font.pixelSize: 18; font.weight: Font.DemiBold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 68; radius: 10; color: Theme.bgElevated
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "IP EV (BTN)"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                            Text {
                                text: studio.hasSolution ? studio.ipEv.toFixed(2) : "—"
                                color: Theme.positive
                                font.family: Theme.fontMono; font.pixelSize: 18; font.weight: Font.DemiBold
                            }
                        }
                    }
                }

                // Clean Solver Output Log (replaces convergence polygon)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgCanvas

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Solver Log"; color: Theme.textSecondary; font.pixelSize: 12; font.weight: Font.Medium }
                            Item { Layout.fillWidth: true }
                            StyledButton {
                                text: "Clear"
                                implicitWidth: 52; implicitHeight: 22
                                onClicked: studio.clearLog()
                            }
                        }

                        Flickable {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: width
                            contentHeight: solverLogEdit.implicitHeight
                            clip: true

                            TextEdit {
                                id: solverLogEdit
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
        }
    }

    // =========================================================================
    // POPOVER 52-CARD BOARD PICKER (only appears when clicking Board cards!)
    // =========================================================================
    Popup {
        id: deckPopup
        modal: true
        dim: true
        anchors.centerIn: Overlay.overlay
        width: 560
        padding: 18

        background: Rectangle {
            color: Theme.bgSurface
            radius: 12
            border.width: 1
            border.color: Theme.borderDefault
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Text { text: "Select Board Cards"; color: Theme.textPrimary; font.pixelSize: 14; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                StyledButton { text: "Clear"; implicitWidth: 60; implicitHeight: 26; onClicked: studio.clearBoard() }
                StyledButton { text: "Done"; primary: true; implicitWidth: 68; implicitHeight: 26; onClicked: deckPopup.close() }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: root.suits
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        property var suitObj: modelData
                        Repeater {
                            model: root.ranks
                            Rectangle {
                                property string tok: modelData + suitObj.code
                                property bool picked: studio.boardCards.indexOf(tok) >= 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                radius: 6
                                color: picked ? Theme.accent : (dpMa.containsMouse ? Theme.bgHover : Theme.bgElevated)

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData + suitObj.glyph
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                    color: picked ? "#FFFFFF" : suitObj.color
                                }

                                MouseArea {
                                    id: dpMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: studio.toggleBoardCard(tok)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    RangeSelectorDialog {
        id: rangeDialog
    }

    Connections {
        target: studio
        function onRangeDialogRequested() {
            rangeDialog.open()
        }
    }
}
