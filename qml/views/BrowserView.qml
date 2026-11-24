import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

ColumnLayout {
    id: root
    spacing: 16

    property int nlheDisplayMode: 0  // 0 = Strategy, 1 = Weight-Scaled, 2 = EV
    property bool showWhyDiff: false
    readonly property var rankChars: ["A", "K", "Q", "J", "T", "9", "8", "7", "6", "5", "4", "3", "2"]

    // 1. TOP ACTION TREE STRIP
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 54
        color: Theme.bgSurface
        radius: Theme.radiusLg

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 12

            // Board Cards + Runout Drill-Down trigger on Flop/Turn
            Row {
                spacing: 4
                Repeater {
                    model: studio.boardCards
                    CardBadge { card: modelData }
                }
                StyledButton {
                    visible: studio.canDrillDownStreet
                    text: studio.startStreet === 0 ? "+ Deal Turn" : "+ Deal River"
                    implicitHeight: 30
                    implicitWidth: 96
                    active: true
                    onClicked: runoutPopup.open()
                }
            }

            Rectangle { width: 1; height: 24; color: Theme.borderSubtle }

            // Clickable Game Tree Path
            Row {
                spacing: 6
                Repeater {
                    model: studio.breadcrumbs
                    Row {
                        spacing: 6
                        Text {
                            visible: index > 0
                            text: "›"
                            color: Theme.textMuted
                            font.pixelSize: 15
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Rectangle {
                            height: 28
                            width: crumbLbl.implicitWidth + 18
                            radius: Theme.radiusSm
                            color: index === studio.breadcrumbs.length - 1 ? Theme.bgActive : (cm.containsMouse ? Theme.bgHover : Theme.bgElevated)
                            border.width: 1
                            border.color: index === studio.breadcrumbs.length - 1 ? Theme.borderAccent : Theme.borderSubtle

                            Text {
                                id: crumbLbl
                                anchors.centerIn: parent
                                text: index === 0 ? modelData.label : (modelData.actor + " " + modelData.label)
                                color: index === studio.breadcrumbs.length - 1 ? Theme.textPrimary : Theme.textSecondary
                                font.pixelSize: 12
                                font.weight: index === studio.breadcrumbs.length - 1 ? Font.DemiBold : Font.Medium
                            }

                            MouseArea {
                                id: cm
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: studio.navigateToBreadcrumb(modelData.depth)
                            }
                        }
                    }
                }
            }

            Item { Layout.fillWidth: true }

            // Spot Context (Acting Player, Pot, SPR, EV)
            Row {
                spacing: 14
                Rectangle {
                    height: 24; width: actorTxt.implicitWidth + 14; radius: 4
                    color: studio.actingPlayer === "OOP" ? Qt.rgba(99/255, 102/255, 241/255, 0.2) : Qt.rgba(52/255, 211/255, 153/255, 0.2)
                    Text {
                        id: actorTxt
                        anchors.centerIn: parent
                        text: studio.actingPlayer + " to act"
                        color: studio.actingPlayer === "OOP" ? Theme.accentHover : Theme.positive
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }
                Text {
                    text: "Pot " + Number(studio.nodePot.toFixed(1)).toString() + "   ·   SPR " + studio.nodeSpr.toFixed(2)
                          + "   ·   " + studio.totalNodeCombos.toFixed(studio.isPlo4 ? 0 : 1) + " combos"
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 12
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    // 2. MAIN TWO-COLUMN BROWSER
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 16

        // LEFT / CENTER: NLHE 13x13 Matrix OR PLO4 Hand-Category Strategy Breakdown
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 64
            color: Theme.bgSurface
            radius: Theme.radiusLg

            // --- NLHE 13x13 MATRIX VIEW ---
            ColumnLayout {
                visible: !studio.isPlo4
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: studio.actingPlayer + " Strategy Matrix"
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Row {
                        spacing: 4
                        Repeater {
                            model: ["Strategy", "Weight-Scaled", "EV"]
                            StyledButton {
                                text: modelData
                                implicitHeight: 26
                                active: root.nlheDisplayMode === index
                                onClicked: root.nlheDisplayMode = index
                            }
                        }
                    }
                }

                // Square 13x13 GPU Matrix + Crisp Rank Overlay Labels
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Item {
                        id: squareBox
                        readonly property real side: Math.min(parent.width, parent.height)
                        width: side
                        height: side
                        anchors.centerIn: parent

                        NlheMatrixItem {
                            id: nlheMatrix
                            anchors.fill: parent
                            controller: studio
                            displayMode: root.nlheDisplayMode
                        }

                        // Crisp AA..22 hand labels overlaid on top of the GPU bars (mouse transparent)
                        Grid {
                            anchors.fill: parent
                            rows: 13
                            columns: 13
                            Repeater {
                                model: 169
                                Item {
                                    width: squareBox.width / 13.0
                                    height: squareBox.height / 13.0
                                    readonly property int r: Math.floor(index / 13)
                                    readonly property int c: index % 13
                                    readonly property string lbl: r === c
                                        ? (root.rankChars[r] + root.rankChars[c])
                                        : (c > r ? (root.rankChars[r] + root.rankChars[c] + "s")
                                                 : (root.rankChars[c] + root.rankChars[r] + "o"))

                                    Text {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.leftMargin: 5
                                        anchors.topMargin: 3
                                        text: lbl
                                        color: "#F1F5F9"
                                        font.family: Theme.fontSans
                                        font.pixelSize: Math.max(9, Math.min(12, squareBox.width / 56))
                                        font.weight: Font.DemiBold
                                        style: Text.Outline
                                        styleColor: Qt.rgba(0, 0, 0, 0.55)
                                    }
                                }
                            }
                        }
                    }
                }

                // Hover Readout Strip
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    radius: Theme.radiusSm
                    color: Theme.bgElevated
                    border.width: 1
                    border.color: Theme.borderSubtle

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 12

                        Text {
                            visible: !studio.hoveredCellInfo.valid
                            text: "Hover any hand for exact frequencies · Click to inspect individual suit combos on the right"
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }

                        Text {
                            visible: !!studio.hoveredCellInfo.valid
                            text: (studio.hoveredCellInfo.label || "")
                                  + "  ·  " + (studio.hoveredCellInfo.combos || 0).toFixed(1) + " combos"
                                  + "  ·  EV " + (studio.hoveredCellInfo.ev || 0).toFixed(1)
                            color: Theme.textPrimary
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        Row {
                            visible: !!studio.hoveredCellInfo.valid
                            spacing: 10
                            Repeater {
                                model: studio.hoveredCellInfo.actions || []
                                Row {
                                    spacing: 4
                                    Rectangle { width: 8; height: 8; radius: 2; color: modelData.color; anchors.verticalCenter: parent.verticalCenter }
                                    Text {
                                        text: modelData.label + " " + (modelData.freq * 100).toFixed(0) + "%"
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

            // --- PLO4 MADE-HAND STRATEGY BREAKDOWN (Vision / GTO Wizard PLO style) ---
            ColumnLayout {
                visible: studio.isPlo4
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: studio.actingPlayer + " Strategy by Hand Category"
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    // Draw filter pills on Flop/Turn, Blocker filter pills on River
                    Row {
                        spacing: 6
                        visible: studio.startStreet < 2
                        Repeater {
                            model: [
                                { label: "Nut FD", id: 6 },
                                { label: "Non-Nut FD", id: 5 },
                                { label: "Wrap / OESD", id: 3 },
                                { label: "No Draw", id: 0 }
                            ]
                            StyledButton {
                                text: modelData.label
                                implicitHeight: 26
                                active: studio.selectedDrawBucket === modelData.id
                                onClicked: studio.selectDrawCategory(modelData.id)
                            }
                        }
                    }

                    Row {
                        spacing: 6
                        visible: studio.startStreet === 2
                        StyledButton {
                            text: "Blocks Nut Flush"
                            implicitHeight: 26
                            active: (studio.blockerMask & 1) !== 0
                            onClicked: studio.toggleBlockerFlag(1)
                        }
                        StyledButton {
                            text: "Blocks Top Set"
                            implicitHeight: 26
                            active: (studio.blockerMask & 4) !== 0
                            onClicked: studio.toggleBlockerFlag(4)
                        }
                        StyledButton {
                            text: "Blocks Nut Str"
                            implicitHeight: 26
                            active: (studio.blockerMask & 8) !== 0
                            onClicked: studio.toggleBlockerFlag(8)
                        }
                    }
                }

                // Table header
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    spacing: 12
                    Text { text: "HAND CATEGORY"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 120 }
                    Text { text: "RANGE %"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 72; horizontalAlignment: Text.AlignRight }
                    Text { text: "COMBOS"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 68; horizontalAlignment: Text.AlignRight }
                    Text { text: "STRATEGY DISTRIBUTION"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.fillWidth: true }
                    Text { text: "AVG EV"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold; Layout.preferredWidth: 64; horizontalAlignment: Text.AlignRight }
                }

                // Clean Horizontal Category Bars (only populated categories!)
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: studio.categoryRows

                    delegate: Rectangle {
                        id: catRow
                        width: ListView.view.width
                        height: 44
                        radius: Theme.radiusSm
                        property var rowColors: modelData.colors
                        property bool isSelected: studio.selectedMadeBucket === modelData.madeBucket
                        color: isSelected ? Theme.bgActive : (catMouse.containsMouse ? Theme.bgHover : Theme.bgElevated)
                        border.width: 1
                        border.color: isSelected ? Theme.borderAccent : Theme.borderSubtle

                        MouseArea {
                            id: catMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: studio.selectMadeCategory(modelData.madeBucket)
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 12

                            Text {
                                text: modelData.name
                                color: Theme.textPrimary
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                Layout.preferredWidth: 120
                            }
                            Text {
                                text: (modelData.rangeShare * 100).toFixed(1) + "%"
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                Layout.preferredWidth: 72
                                horizontalAlignment: Text.AlignRight
                            }
                            Text {
                                text: Math.round(modelData.combos).toLocaleString()
                                color: Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                Layout.preferredWidth: 68
                                horizontalAlignment: Text.AlignRight
                            }

                            // Crisp Stacked Strategy Bar with inline percentages
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 24
                                radius: 4
                                color: Theme.bgCanvas
                                clip: true

                                Row {
                                    anchors.fill: parent
                                    Repeater {
                                        model: modelData.freqs
                                        Rectangle {
                                            width: parent.width * modelData
                                            height: parent.height
                                            color: catRow.rowColors[index]
                                            visible: modelData > 0.002

                                            Text {
                                                anchors.centerIn: parent
                                                visible: parent.width >= 38
                                                text: (modelData * 100).toFixed(0) + "%"
                                                color: "#FFFFFF"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                }
                            }

                            Text {
                                text: studio.hasExactComboEvs ? modelData.ev.toFixed(1) : "—"
                                color: studio.hasExactComboEvs ? Theme.positive : Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.preferredWidth: 64
                                horizontalAlignment: Text.AlignRight
                            }
                        }
                    }
                }
            }
        }

        // RIGHT SIDEBAR
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 36
            spacing: 14

            // A. Action Summary Cards (click to step down the game tree!)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: actionCol.implicitHeight + 28
                color: Theme.bgSurface
                radius: Theme.radiusLg

                ColumnLayout {
                    id: actionCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    Text {
                        text: "Actions  (click to follow branch)"
                        color: Theme.textMuted
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }

                    Repeater {
                        model: studio.currentActions
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            radius: Theme.radiusSm
                            color: actTileMouse.containsMouse && !modelData.isTerminal ? Theme.bgHover : Theme.bgElevated
                            border.width: 1
                            border.color: Theme.borderSubtle
                            clip: true

                            // Subtle proportional color bar fill behind the tile
                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: parent.width * modelData.freq
                                color: Qt.rgba(Qt.color(modelData.color).r,
                                               Qt.color(modelData.color).g,
                                               Qt.color(modelData.color).b, 0.24)
                            }
                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 4
                                color: modelData.color
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 8

                                Text {
                                    text: modelData.label
                                    color: Theme.textPrimary
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    visible: !modelData.isTerminal
                                    text: "→"
                                    color: Theme.textMuted
                                    font.pixelSize: 12
                                }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: (modelData.freq * 100).toFixed(1) + "%"
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                }
                                Text {
                                    text: studio.hasExactComboEvs ? ("EV " + modelData.ev.toFixed(1)) : ""
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    Layout.preferredWidth: studio.hasExactComboEvs ? 58 : 0
                                    horizontalAlignment: Text.AlignRight
                                }
                            }

                            MouseArea {
                                id: actTileMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: modelData.isTerminal ? Qt.ArrowCursor : Qt.PointingHandCursor
                                onClicked: {
                                    if (!modelData.isTerminal) studio.navigateToAction(index)
                                }
                            }
                        }
                    }
                }
            }

            // B. Selected Hand Per-Action EV & "Why?" 1-Card Neighbor Diff Inspector
            Rectangle {
                Layout.fillWidth: true
                visible: !!studio.selectedComboDetail.valid
                Layout.preferredHeight: detailCol.implicitHeight + 24
                color: Theme.bgSurface
                radius: Theme.radiusLg

                ColumnLayout {
                    id: detailCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Row {
                            spacing: 3
                            Repeater {
                                model: studio.selectedComboDetail.cards || []
                                CardBadge { card: modelData; compact: true }
                            }
                        }
                        Text {
                            text: studio.selectedComboDetail.made || ""
                            color: Theme.textSecondary
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        Item { Layout.fillWidth: true }
                        StyledButton {
                            visible: studio.whyNeighbors.length > 0
                            text: root.showWhyDiff ? "Action EVs" : "Why?"
                            implicitHeight: 22; implicitWidth: 74
                            active: root.showWhyDiff
                            onClicked: root.showWhyDiff = !root.showWhyDiff
                        }
                        Text {
                            visible: studio.hasExactComboEvs
                            text: "EV " + (studio.selectedComboDetail.ev || 0).toFixed(2)
                            color: Theme.positive
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                    }

                    Row {
                        visible: !root.showWhyDiff
                        Layout.fillWidth: true
                        Layout.preferredHeight: 44
                        spacing: 6
                        property int actCount: (studio.selectedComboDetail.actions || []).length
                        Repeater {
                            model: studio.selectedComboDetail.actions || []
                            Rectangle {
                                width: parent.actCount > 0 ? Math.max(54, (parent.width - parent.spacing * (parent.actCount - 1)) / parent.actCount) : 64
                                height: 42
                                radius: Theme.radiusSm
                                color: Theme.bgElevated
                                border.width: 1
                                border.color: Qt.rgba(Qt.color(modelData.color).r,
                                                      Qt.color(modelData.color).g,
                                                      Qt.color(modelData.color).b, 0.45)

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 1
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.label + " " + (modelData.freq * 100).toFixed(0) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        font.weight: Font.DemiBold
                                    }
                                    Text {
                                        visible: studio.hasExactComboEvs
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: "EV " + modelData.ev.toFixed(1)
                                        color: Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                }
                            }
                        }
                    }

                    // "Why?" 1-Card Neighbor Strategic Drivers (River)
                    ColumnLayout {
                        visible: root.showWhyDiff && studio.whyNeighbors.length > 0
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: studio.whyNeighbors
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                radius: 4
                                color: Theme.bgElevated
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8; anchors.rightMargin: 8
                                    spacing: 8
                                    Text { text: modelData.swap; color: Theme.info; font.family: Theme.fontMono; font.pixelSize: 10; Layout.preferredWidth: 56 }
                                    Text { Layout.fillWidth: true; text: modelData.reasons; color: Theme.textSecondary; font.pixelSize: 10; elide: Text.ElideRight }
                                    Text {
                                        text: (modelData.evDelta >= 0 ? "+" : "") + modelData.evDelta.toFixed(1)
                                        color: modelData.evDelta >= 0 ? Theme.positive : Theme.danger
                                        font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                    }

                    // 1-Click River Node-Locking Bar (when a category or NLHE cell is selected)
                    RowLayout {
                        visible: studio.canNodeLock && (studio.selectedMadeBucket >= 0 || (studio.selectedNlheRow >= 0 && studio.selectedNlheCol >= 0) || studio.isNodeLocked)
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: studio.isNodeLocked ? "NODE-LOCKED" : "Lock:"
                            color: studio.isNodeLocked ? Theme.warning : Theme.textMuted
                            font.pixelSize: 10; font.weight: Font.Bold
                        }
                        Repeater {
                            model: (studio.selectedMadeBucket >= 0 || (studio.selectedNlheRow >= 0 && studio.selectedNlheCol >= 0)) ? studio.currentActions : []
                            StyledButton {
                                text: modelData.label
                                implicitHeight: 22; implicitWidth: 62
                                onClicked: studio.applyNodeLock(index)
                            }
                        }
                        Item { Layout.fillWidth: true }
                        StyledButton {
                            visible: studio.isNodeLocked
                            text: "Unlock"
                            implicitHeight: 22; implicitWidth: 58
                            onClicked: studio.clearNodeLock()
                        }
                    }
                }
            }

            // C. Virtualized Combos Table (Suit Combos in NLHE, Filtered Hands in PLO4)
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.bgSurface
                radius: Theme.radiusLg

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: studio.activeFilterSummary
                            color: Theme.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Text {
                            text: studio.comboTableModel.totalFiltered.toLocaleString() + " hands"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                        StyledButton {
                            visible: studio.activeFilterSummary !== "All Hands in Range"
                            text: "Reset"
                            implicitHeight: 22
                            implicitWidth: 50
                            onClicked: studio.clearFilters()
                        }
                    }

                    TextField {
                        id: searchBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        placeholderText: studio.isPlo4 ? "Search combos (e.g. AsKs, AcAh, Qs)..." : "Search suit combos (e.g. As, Kh)..."
                        placeholderTextColor: Theme.textMuted
                        color: Theme.textPrimary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        text: studio.searchQuery
                        onTextChanged: studio.searchQuery = text
                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: Theme.bgElevated
                            border.width: 1
                            border.color: searchBox.activeFocus ? Theme.borderAccent : Theme.borderSubtle
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        model: studio.comboTableModel

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 30
                            radius: 4
                            color: rowMa.containsMouse ? Theme.bgHover : Theme.bgElevated

                            MouseArea {
                                id: rowMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: studio.selectCombo(sortedIdx)
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                Text {
                                    text: handStr
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    Layout.preferredWidth: studio.isPlo4 ? 72 : 42
                                }

                                // Mini stacked strategy bar
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 12
                                    radius: 3
                                    color: Theme.bgCanvas
                                    clip: true

                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: freqs
                                            Rectangle {
                                                width: parent.width * modelData
                                                height: parent.height
                                                color: colors[index]
                                            }
                                        }
                                    }
                                }

                                Text {
                                    text: studio.hasExactComboEvs ? ev.toFixed(1) : "—"
                                    color: studio.hasExactComboEvs ? Theme.textSecondary : Theme.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    Layout.preferredWidth: 44
                                    horizontalAlignment: Text.AlignRight
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 4x13 Runout Card Drill-Down Popover (Flop -> Turn, Turn -> River)
    Popup {
        id: runoutPopup
        modal: true
        dim: true
        anchors.centerIn: Overlay.overlay
        width: 560
        padding: 18

        readonly property var suits: [
            { code: "s", glyph: "♠", color: Theme.suitSpade },
            { code: "h", glyph: "♥", color: Theme.suitHeart },
            { code: "d", glyph: "♦", color: Theme.suitDiamond },
            { code: "c", glyph: "♣", color: Theme.suitClub }
        ]

        background: Rectangle {
            color: Theme.bgSurface
            radius: Theme.radiusLg
            border.width: 1
            border.color: Theme.borderDefault
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: studio.startStreet === 0 ? "Deal Turn Card & Solve Subgame" : "Deal River Card & Solve Subgame"
                    color: Theme.textPrimary; font.pixelSize: 14; font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                StyledButton { text: "Cancel"; implicitWidth: 68; implicitHeight: 26; onClicked: runoutPopup.close() }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: runoutPopup.suits
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        property var suitObj: modelData
                        Repeater {
                            model: root.rankChars
                            Rectangle {
                                property string tok: modelData + suitObj.code
                                property bool dead: studio.boardCards.indexOf(tok) >= 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                radius: Theme.radiusSm
                                opacity: dead ? 0.22 : 1.0
                                color: dead ? Theme.bgCanvas : (roMa.containsMouse ? Theme.accent : Theme.bgElevated)

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData + suitObj.glyph
                                    font.family: Theme.fontMono; font.pixelSize: 12; font.weight: Font.Bold
                                    color: roMa.containsMouse && !dead ? "#FFFFFF" : suitObj.color
                                }

                                MouseArea {
                                    id: roMa
                                    anchors.fill: parent
                                    enabled: !dead
                                    hoverEnabled: true
                                    cursorShape: dead ? Qt.ArrowCursor : Qt.PointingHandCursor
                                    onClicked: {
                                        runoutPopup.close()
                                        studio.drillDownNextStreet(tok)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
