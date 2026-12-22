import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

Item {
    id: root
    property var pf: studio.preflopAnalyzer
    property var inspectedCell: null

    focus: true
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Backspace && pf.canStepBack) {
            pf.stepBack()
            event.accepted = true
        }
    }

    Connections {
        target: pf
        function onViewChanged() { root.inspectedCell = null }
    }

    function suitColor(cardStr) {
        if (!cardStr || cardStr.length < 2) return Theme.textPrimary
        var s = cardStr.charAt(1)
        if (s === "h") return Theme.suitHeart
        if (s === "d") return Theme.suitDiamond
        if (s === "c") return Theme.suitClub
        return Theme.suitSpade
    }

    function suitGlyph(cardStr) {
        if (!cardStr || cardStr.length < 2) return ""
        var s = cardStr.charAt(1)
        if (s === "s") return "♠"
        if (s === "h") return "♥"
        if (s === "d") return "♦"
        if (s === "c") return "♣"
        return s
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // =====================================================================
        // LIBRARY BAR: Game Format + Stack Depth Tabs (All Sims in One Window)
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 10

                // Game Format Pills (NLHE Heads-Up / PLO4 Heads-Up)
                Row {
                    spacing: 5
                    Repeater {
                        model: pf.libraryFormats
                        Rectangle {
                            height: 28
                            width: fmtLbl.implicitWidth + 18
                            radius: Theme.radiusMd
                            color: pf.selectedFormat === modelData ? "#1E7E57" : Theme.bgElevated
                            border.color: pf.selectedFormat === modelData ? "#34C78A" : Theme.borderDefault
                            border.width: 1
                            Text {
                                id: fmtLbl
                                anchors.centerIn: parent
                                text: modelData
                                color: pf.selectedFormat === modelData ? "#FFFFFF" : Theme.textSecondary
                                font.family: Theme.fontSans
                                font.pixelSize: 12
                                font.weight: pf.selectedFormat === modelData ? Font.Bold : Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: pf.selectedFormat = modelData
                            }
                        }
                    }
                }

                Rectangle { width: 1; height: 22; color: Theme.borderSubtle }

                // Stack Depth / Variant Tabs for the selected Format
                Row {
                    spacing: 6
                    Repeater {
                        model: pf.librarySims
                        Rectangle {
                            height: 32
                            width: simCol.implicitWidth + 20
                            radius: Theme.radiusMd
                            color: modelData.active ? "#253459" : Theme.bgCanvas
                            border.color: modelData.active ? Theme.accent : Theme.borderSubtle
                            border.width: modelData.active ? 1.5 : 1
                            Row {
                                id: simCol
                                anchors.centerIn: parent
                                spacing: 7
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.label
                                    color: modelData.active ? "#FFFFFF" : Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    font.weight: modelData.active ? Font.Black : Font.DemiBold
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.sublabel
                                    color: modelData.active ? "#93C5FD" : Theme.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: pf.selectSim(modelData.loadPath)
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                StyledButton {
                    text: "↻ Refresh"
                    implicitWidth: 92
                    implicitHeight: 28
                    onClicked: {
                        var cur = pf.filePath
                        pf.rescanLibrary()
                        if (cur.length > 0) pf.selectSim(cur)
                    }
                }
            }
        }

        // =====================================================================
        // DECISION NODE BAR: HU Node Switcher OR 8-Max Multiway Seat + Spot Bar
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: pf.isMultiway ? 92 : 50
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    // 8-Max Multiway Seat Strip (UTG -> UTG1 -> LJ -> HJ -> CO -> BTN -> SB -> BB)
                    Row {
                        visible: pf.isMultiway
                        spacing: 5
                        Repeater {
                            model: pf.mttSeats
                            Rectangle {
                                required property var modelData
                                height: 32
                                width: seatRow.implicitWidth + 18
                                radius: Theme.radiusMd
                                color: modelData.active ? "#1E7E57" : Theme.bgElevated
                                border.color: modelData.active ? "#34C78A" : Theme.borderDefault
                                border.width: modelData.active ? 1.5 : 1

                                Row {
                                    id: seatRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Text {
                                        text: modelData.seat
                                        color: modelData.active ? "#FFFFFF" : Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 12
                                        font.weight: Font.Bold
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Rectangle {
                                        height: 16
                                        width: cntTxt.implicitWidth + 8
                                        radius: 8
                                        color: modelData.active ? "#14533A" : Theme.bgCanvas
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text {
                                            id: cntTxt
                                            anchors.centerIn: parent
                                            text: modelData.count
                                            color: modelData.active ? "#A7F3D0" : Theme.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pf.jumpToSeatRfi(modelData.seat)
                                }
                            }
                        }
                    }

                    // HU Decision node selector pills
                    Row {
                        visible: !pf.isMultiway
                        spacing: 6
                        Repeater {
                            model: pf.decisionNodes
                            Rectangle {
                                height: 30
                                width: nodeRow.implicitWidth + 20
                                radius: Theme.radiusMd
                                color: pf.selectedNodeIndex === modelData.index ? Theme.accent : Theme.bgElevated
                                border.color: pf.selectedNodeIndex === modelData.index ? Theme.accentHover : Theme.borderDefault
                                border.width: 1

                                Row {
                                    id: nodeRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Text {
                                        text: modelData.player
                                        color: pf.selectedNodeIndex === modelData.index ? "#FFFFFF" : Theme.accentHover
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Text {
                                        text: modelData.label
                                        color: pf.selectedNodeIndex === modelData.index ? "#FFFFFF" : Theme.textPrimary
                                        font.family: Theme.fontSans
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pf.selectedNodeIndex = modelData.index
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Strategy Mode: Avg vs Current Iter
                    Rectangle {
                        visible: pf.hasCurrentStrategy
                        height: 30
                        width: modeRow.implicitWidth + 6
                        radius: Theme.radiusMd
                        color: Theme.bgCanvas
                        border.color: Theme.borderSubtle
                        border.width: 1

                        Row {
                            id: modeRow
                            anchors.centerIn: parent
                            spacing: 2
                            Repeater {
                                model: ["Avg Strategy", "Current Iter"]
                                Rectangle {
                                    height: 24
                                    width: mLbl.implicitWidth + 16
                                    radius: 4
                                    color: (pf.showCurrentStrategy ? 1 : 0) === index ? Theme.bgElevated : "transparent"
                                    Text {
                                        id: mLbl
                                        anchors.centerIn: parent
                                        text: modelData
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                        color: (pf.showCurrentStrategy ? 1 : 0) === index ? Theme.textPrimary : Theme.textMuted
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: pf.showCurrentStrategy = (index === 1)
                                    }
                                }
                            }
                        }
                    }

                    // Checkpoint path input + reload
                    Rectangle {
                        Layout.preferredWidth: 260
                        height: 30
                        radius: Theme.radiusMd
                        color: Theme.bgCanvas
                        border.color: Theme.borderDefault
                        border.width: 1

                        TextInput {
                            id: pathInput
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: TextInput.AlignVCenter
                            text: pf.filePath
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            clip: true
                            onAccepted: pf.loadCheckpoint(text)
                        }
                    }

                    StyledButton {
                        text: "Load"
                        implicitWidth: 58
                        implicitHeight: 30
                        onClicked: pf.loadCheckpoint(pathInput.text)
                    }
                }

                // Tier 2 (Multiway only): Filtered Spot Pills for the active Seat
                Flickable {
                    visible: pf.isMultiway
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    contentWidth: spotRow.implicitWidth
                    contentHeight: 32
                    clip: true
                    flickableDirection: Flickable.HorizontalFlick

                    Row {
                        id: spotRow
                        spacing: 6
                        Repeater {
                            model: pf.seatNodes
                            Rectangle {
                                required property var modelData
                                height: 30
                                width: spInner.implicitWidth + 18
                                radius: Theme.radiusMd
                                color: pf.selectedNodeIndex === modelData.index ? Theme.accent : Theme.bgCanvas
                                border.color: pf.selectedNodeIndex === modelData.index ? Theme.accentHover : Theme.borderSubtle
                                border.width: 1

                                Row {
                                    id: spInner
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Rectangle {
                                        visible: (modelData.badge || "").length > 0
                                        height: 17
                                        width: bdgTxt.implicitWidth + 10
                                        radius: 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: modelData.badge === "3-Way" ? "#7C2D12"
                                             : (modelData.badge === "vs Limp" ? "#14532D"
                                             : (modelData.badge === "RFI" ? "#1E3A5F" : "#27272A"))
                                        Text {
                                            id: bdgTxt
                                            anchors.centerIn: parent
                                            text: modelData.badge || ""
                                            color: modelData.badge === "3-Way" ? "#FDBA74"
                                                 : (modelData.badge === "vs Limp" ? "#86EFAC"
                                                 : (modelData.badge === "RFI" ? "#93C5FD" : "#D4D4D8"))
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }
                                    Text {
                                        text: modelData.label
                                        color: pf.selectedNodeIndex === modelData.index ? "#FFFFFF" : Theme.textPrimary
                                        font.family: Theme.fontSans
                                        font.pixelSize: 12
                                        font.weight: pf.selectedNodeIndex === modelData.index ? Font.DemiBold : Font.Normal
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pf.selectedNodeIndex = modelData.index
                                }
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // MONKER-STYLE INTERACTIVE PREFLOP TREE BAR (Breadcrumbs + Clickable Actions)
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: pf.isNlhe ? 104 : 62
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 8

                // Row 1: Monker-style Action History Breadcrumb Trail + Back / Reset
                RowLayout {
                    visible: pf.isNlhe
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    spacing: 8

                    Rectangle {
                        height: 26
                        width: 66
                        radius: Theme.radiusSm
                        color: pf.canStepBack ? Theme.bgElevated : Theme.bgCanvas
                        border.color: pf.canStepBack ? Theme.borderDefault : Theme.borderSubtle
                        border.width: 1
                        opacity: pf.canStepBack ? 1.0 : 0.45
                        Text {
                            anchors.centerIn: parent
                            text: "← Back"
                            color: Theme.textPrimary
                            font.family: Theme.fontSans
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: pf.canStepBack
                            cursorShape: pf.canStepBack ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: pf.stepBack()
                        }
                    }

                    Rectangle {
                        height: 26
                        width: 54
                        radius: Theme.radiusSm
                        color: Theme.bgElevated
                        border.color: Theme.borderSubtle
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "Root"
                            color: Theme.textSecondary
                            font.family: Theme.fontSans
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pf.resetToRoot()
                        }
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        contentWidth: crumbRow.implicitWidth
                        contentHeight: 26
                        clip: true
                        flickableDirection: Flickable.HorizontalFlick

                        Row {
                            id: crumbRow
                            spacing: 4
                            Repeater {
                                model: pf.treeBreadcrumbs
                                Row {
                                    required property var modelData
                                    required property int index
                                    spacing: 4
                                    Text {
                                        visible: index > 0
                                        text: "›"
                                        color: Theme.textMuted
                                        font.pixelSize: 13
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Rectangle {
                                        height: 24
                                        width: cInner.implicitWidth + 14
                                        radius: 5
                                        color: modelData.isCurrent ? "#1E3A5F" : Theme.bgCanvas
                                        border.color: modelData.isCurrent ? "#3B82F6" : Theme.borderSubtle
                                        border.width: 1
                                        Row {
                                            id: cInner
                                            anchors.centerIn: parent
                                            spacing: 5
                                            Text {
                                                text: modelData.seat
                                                color: modelData.isCurrent ? "#93C5FD" : Theme.textPrimary
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            Text {
                                                text: modelData.actionLabel
                                                color: modelData.isCurrent ? "#FFFFFF" : modelData.actionColor
                                                font.family: Theme.fontSans
                                                font.pixelSize: 10
                                                font.weight: modelData.isCurrent ? Font.Bold : Font.DemiBold
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: modelData.isCurrent ? Qt.ArrowCursor : Qt.PointingHandCursor
                                            onClicked: {
                                                if (!modelData.isCurrent) pf.jumpToBreadcrumb(modelData.crumbIndex)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Row 2: Active Node Info + Clickable Monker-Style Action Buttons
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16

                    Column {
                        spacing: 2
                        Text {
                            text: pf.activeNodeTitle + " · " + pf.activePlayer
                            color: Theme.textPrimary
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: pf.statusText + " · Active Reach: " + pf.activeReachPct.toFixed(1) + "%"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Row {
                        spacing: 10
                        Repeater {
                            model: pf.currentActions
                            Rectangle {
                                id: actBtn
                                required property var modelData
                                readonly property bool navigable: (modelData.childIndex !== undefined && modelData.childIndex >= 0)
                                height: 48
                                width: Math.max(134, actCol.implicitWidth + 28)
                                radius: Theme.radiusMd
                                color: (navigable && actMa.containsMouse) ? "#253459" : Theme.bgElevated
                                border.color: (navigable && actMa.containsMouse) ? modelData.color
                                            : (navigable ? Theme.borderDefault : Theme.borderSubtle)
                                border.width: (navigable && actMa.containsMouse) ? 1.5 : 1

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: 4
                                    radius: 2
                                    color: modelData.color
                                }

                                Column {
                                    id: actCol
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    spacing: 1
                                    Row {
                                        spacing: 6
                                        Text {
                                            text: modelData.label
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Rectangle {
                                            visible: (modelData.terminalHint || "").length > 0
                                            height: 15
                                            width: hTxt.implicitWidth + 8
                                            radius: 4
                                            color: actBtn.navigable ? "#1E3A5F" : Theme.bgCanvas
                                            anchors.verticalCenter: parent.verticalCenter
                                            Text {
                                                id: hTxt
                                                anchors.centerIn: parent
                                                text: modelData.terminalHint || ""
                                                color: actBtn.navigable ? "#93C5FD" : Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 9
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                    Text {
                                        text: modelData.pct.toFixed(1) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 15
                                        font.weight: Font.Bold
                                    }
                                }

                                MouseArea {
                                    id: actMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: actBtn.navigable ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (actBtn.navigable) pf.takeTreeAction(modelData.actionIdx)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // MAIN SPLIT: LEFT (Category & Suit Breakdown) | RIGHT (16,432 Hands)
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14

            // LEFT PANEL: NLHE 13x13 Strategy Matrix OR PLO4 Archetype Breakdown
            Rectangle {
                Layout.preferredWidth: pf.isNlhe ? 560 : 420
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                // NLHE 13x13 Matrix Panel
                ColumnLayout {
                    visible: pf.isNlhe
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "NLHE 13×13 Strategy Matrix"
                            color: Theme.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Row {
                            spacing: 5
                            Repeater {
                                model: [
                                    { id: 0, label: "All" },
                                    { id: 1, label: "Pairs" },
                                    { id: 2, label: "Suited" },
                                    { id: 3, label: "Offsuit" }
                                ]
                                Rectangle {
                                    height: 22
                                    width: nlheSfLbl.implicitWidth + 12
                                    radius: 11
                                    color: pf.selectedSuitFilter === modelData.id ? Theme.accent : Theme.bgElevated
                                    Text {
                                        id: nlheSfLbl
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                        color: pf.selectedSuitFilter === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: pf.selectedSuitFilter = modelData.id
                                    }
                                }
                            }
                        }
                    }

                    // Square 13x13 Matrix Container
                    Item {
                        id: matrixContainer
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        property real gridSize: Math.min(width, height)
                        property real cellGap: 2
                        property real cellSize: Math.max(18, Math.floor((gridSize - 12 * cellGap) / 13))

                        Grid {
                            anchors.centerIn: parent
                            columns: 13
                            spacing: matrixContainer.cellGap

                            Repeater {
                                model: pf.nlheMatrixCells

                                Rectangle {
                                    id: cellRect
                                    property var cellData: modelData
                                    width: matrixContainer.cellSize
                                    height: matrixContainer.cellSize
                                    radius: 3
                                    color: "#1E2430"
                                    clip: true
                                    border.width: cellMa.containsMouse ? 1.5 : 0
                                    border.color: "#FFFFFF"

                                    // Reach-scaled bottom-anchored stacked action bars
                                    Item {
                                        visible: cellData.reach >= 0.005
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: Math.max(2, Math.round(parent.height * cellData.reach))

                                        Row {
                                            anchors.fill: parent
                                            Repeater {
                                                model: cellData.probs
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * (modelData / 100.0)
                                                    color: cellRect.cellData.colors[index]
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: cellData.hand
                                        color: cellData.reach >= 0.05 ? "#F2F5FA" : Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(9, Math.min(12, Math.floor(matrixContainer.cellSize * 0.30)))
                                        font.weight: Font.Bold
                                    }

                                    MouseArea {
                                        id: cellMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onEntered: root.inspectedCell = cellData
                                        onClicked: {
                                            root.inspectedCell = cellData
                                            searchBox.text = cellData.hand
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Bottom Hovered Hand Inspector Strip
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.color: Theme.borderDefault
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 12

                            Text {
                                visible: !root.inspectedCell
                                text: "Hover any cell to inspect frequencies · Click to filter"
                                color: Theme.textMuted
                                font.pixelSize: 11
                            }

                            Text {
                                visible: !!root.inspectedCell
                                text: root.inspectedCell ? root.inspectedCell.hand : ""
                                color: Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 15
                                font.weight: Font.Bold
                            }

                            Text {
                                visible: !!root.inspectedCell
                                text: root.inspectedCell
                                      ? ("Reach " + root.inspectedCell.reachPct.toFixed(1) + "% · " + root.inspectedCell.combos + " combos")
                                      : ""
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }

                            Item { Layout.fillWidth: true }

                            Row {
                                visible: !!root.inspectedCell
                                spacing: 10
                                Repeater {
                                    model: root.inspectedCell ? root.inspectedCell.probs : []
                                    Row {
                                        spacing: 4
                                        Rectangle {
                                            width: 8; height: 8; radius: 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: root.inspectedCell ? root.inspectedCell.colors[index] : "#888"
                                        }
                                        Text {
                                            text: (root.inspectedCell ? root.inspectedCell.labels[index] : "") + " " + modelData.toFixed(1) + "%"
                                            color: Theme.textPrimary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // PLO4 Archetype Breakdown Panel
                ColumnLayout {
                    visible: !pf.isNlhe
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "PLO4 Hand Categories"
                            color: Theme.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: "Click to filter"
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }
                    }

                    // Suitness Filter Pills
                    Row {
                        spacing: 6
                        Repeater {
                            model: [
                                { id: 0, label: "All Suits" },
                                { id: 1, label: "Double-Suited" },
                                { id: 2, label: "Single-Suited" },
                                { id: 3, label: "3/4-Suit" },
                                { id: 4, label: "Rainbow" }
                            ]
                            Rectangle {
                                height: 24
                                width: sfLbl.implicitWidth + 14
                                radius: 12
                                color: pf.selectedSuitFilter === modelData.id ? Theme.accent : Theme.bgElevated
                                Text {
                                    id: sfLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    color: pf.selectedSuitFilter === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pf.selectedSuitFilter = modelData.id
                                }
                            }
                        }
                    }

                    // Category Rows List
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 5
                        model: pf.categoryRows

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 44
                            radius: Theme.radiusMd
                            color: pf.selectedCategory === modelData.bucket
                                   ? Theme.bgActive
                                   : (catMa.containsMouse ? Theme.bgHover : Theme.bgElevated)
                            border.color: pf.selectedCategory === modelData.bucket ? Theme.accent : "transparent"
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                anchors.topMargin: 5
                                anchors.bottomMargin: 5
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: modelData.label
                                        color: Theme.textPrimary
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: modelData.sharePct.toFixed(1) + "% range"
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                }

                                // Stacked horizontal action frequency bar
                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 12
                                    radius: 3
                                    color: Theme.bgCanvas
                                    clip: true

                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: modelData.probs
                                            Rectangle {
                                                height: parent.height
                                                width: parent.width * (modelData / 100.0)
                                                color: parent.parent.parent.parent.modelData ? "" : "#4A6FA5"
                                                Component.onCompleted: {
                                                    // Use modelData from parent delegate
                                                    color = delegateRoot.colors[index]
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            property var delegateRoot: modelData

                            MouseArea {
                                id: catMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: pf.selectedCategory = (pf.selectedCategory === modelData.bucket ? 0 : modelData.bucket)
                            }
                        }
                    }
                }
            }

            // RIGHT PANEL: Virtualized 16,432 Canonical Hands Browser
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    // Search & Sort Controls
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            Layout.preferredWidth: pf.isNlhe ? 230 : 310
                            height: 30
                            radius: Theme.radiusMd
                            color: Theme.bgCanvas
                            border.color: searchBox.activeFocus ? Theme.accent : Theme.borderDefault
                            border.width: 1

                            TextInput {
                                id: searchBox
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 24
                                verticalAlignment: TextInput.AlignVCenter
                                color: Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                onTextChanged: pfSearchTimer.restart()

                                Connections {
                                    target: pf
                                    function onViewChanged() {
                                        if (!searchBox.activeFocus && searchBox.text !== pf.searchQuery) {
                                            searchBox.text = pf.searchQuery
                                        }
                                    }
                                }
                                Timer {
                                    id: pfSearchTimer
                                    interval: 100
                                    onTriggered: pf.searchQuery = searchBox.text
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: pf.isNlhe ? "Search hand (AA, AKs, JTo, 77)..." : "Monker PLO4: (AK)(QJ), JJ+, $0g, AA:ds..."
                                    color: Theme.textMuted
                                    font.family: Theme.fontSans
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                    visible: searchBox.text.length === 0
                                }
                            }

                            Text {
                                visible: searchBox.text.length > 0
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: "✕"
                                color: Theme.textMuted
                                font.pixelSize: 11
                                font.weight: Font.Bold
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        searchBox.text = ""
                                        pf.searchQuery = ""
                                    }
                                }
                            }
                        }

                        // Collapsible Monker PLO4 Syntax Guide ('?')
                        Rectangle {
                            id: pfHelpBtn
                            property bool helpOpen: false
                            visible: !pf.isNlhe
                            height: 26; width: 26; radius: Theme.radiusSm
                            color: pfHelpBtn.helpOpen ? Theme.accent : Theme.bgElevated
                            border.color: pfHelpBtn.helpOpen ? Theme.accentHover : Theme.borderSubtle
                            Text {
                                anchors.centerIn: parent; text: "?"
                                color: pfHelpBtn.helpOpen ? "#FFFFFF" : Theme.textSecondary
                                font.family: Theme.fontMono; font.pixelSize: 12; font.weight: Font.Bold
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: pfHelpBtn.helpOpen = !pfHelpBtn.helpOpen
                            }
                        }

                        // Quick Monker PLO4 presets
                        Row {
                            visible: !pf.isNlhe
                            spacing: 4
                            Repeater {
                                model: ["AA", "JJ+", "(AK)(QJ)", "ds", "$0g", "9876+"]
                                Rectangle {
                                    required property var modelData
                                    height: 24; width: pfQpLbl.implicitWidth + 12; radius: Theme.radiusSm
                                    color: pf.searchQuery === modelData ? Theme.accent : Theme.bgElevated
                                    border.color: pf.searchQuery === modelData ? Theme.accentHover : Theme.borderSubtle
                                    Text {
                                        id: pfQpLbl; anchors.centerIn: parent
                                        text: modelData
                                        color: pf.searchQuery === modelData ? "#FFFFFF" : Theme.textSecondary
                                        font.family: Theme.fontMono; font.pixelSize: 10
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            searchBox.text = modelData
                                            pf.searchQuery = modelData
                                        }
                                    }
                                }
                            }
                        }

                        Row {
                            spacing: 4
                            Repeater {
                                model: [
                                    { id: 0, label: "Raise/3B %" },
                                    { id: 1, label: "Call %" },
                                    { id: 2, label: "Fold %" },
                                    { id: 3, label: "Combos" },
                                    { id: 4, label: "Rank" }
                                ]
                                Rectangle {
                                    height: 26
                                    width: sLbl.implicitWidth + 14
                                    radius: Theme.radiusSm
                                    color: pf.sortMode === modelData.id ? Theme.bgActive : Theme.bgElevated
                                    border.color: pf.sortMode === modelData.id ? Theme.accent : Theme.borderSubtle
                                    border.width: 1
                                    Text {
                                        id: sLbl
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        font.pixelSize: 11
                                        color: pf.sortMode === modelData.id ? Theme.textPrimary : Theme.textSecondary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: pf.sortMode = modelData.id
                                    }
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: pf.filteredHandCount + " canonical hands"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }

                    // Collapsible Monker PLO4 Syntax Cheat-Sheet
                    Rectangle {
                        visible: !pf.isNlhe && pfHelpBtn.helpOpen
                        Layout.fillWidth: true
                        Layout.preferredHeight: 50
                        radius: Theme.radiusMd
                        color: "#0F172A"
                        border.color: "#38BDF8"
                        border.width: 1
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 2
                            Text {
                                text: "MONKER PLO4:  (AK), (AK)(QJ) suited groups  ·  JJ+, TT-66, AT+, 9876+, [A-T], *  ·  , OR  |  space/: AND  |  ! NOT"
                                color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 10
                                elide: Text.ElideRight; Layout.fillWidth: true
                            }
                            Text {
                                text: "MACROS:  $B(T-A)  $M(7-T)  $Z(2-6)  $W(A2345)  $0g/$1g/$2g  $ds  $ss  $rb  $np  $op  $2p  $3k  (e.g. AA:ds, (AK)(QJ) !pair)"
                                color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 10
                                elide: Text.ElideRight; Layout.fillWidth: true
                            }
                        }
                    }

                    // Live Filtered Subset Strategy Bar (PLO4)
                    RowLayout {
                        visible: !pf.isNlhe && (pf.searchQuery.length > 0 || pf.selectedCategory > 0 || pf.selectedSuitFilter > 0) && pf.filteredActions.length > 0
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            text: "Filtered: " + pf.filteredPct.toFixed(1) + "% (" + pf.filteredCombos.toFixed(0) + " combos)"
                            color: "#7DD3FC"
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 16
                            radius: 4
                            color: Theme.bgCanvas
                            clip: true
                            Row {
                                anchors.fill: parent
                                Repeater {
                                    model: pf.filteredActions
                                    Rectangle {
                                        width: Math.max(0, parent.width * (modelData.pct / 100.0))
                                        height: parent.height
                                        color: modelData.color
                                        Text {
                                            visible: parent.width >= 48
                                            anchors.centerIn: parent
                                            text: modelData.label + " " + modelData.pct.toFixed(0) + "%"
                                            color: "#FFFFFF"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Table Header
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        Text { Layout.preferredWidth: 165; text: "CANONICAL HAND"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.DemiBold }
                        Text { Layout.preferredWidth: 110; text: "CATEGORY"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.DemiBold }
                        Text { Layout.preferredWidth: 70; text: "COMBOS"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.DemiBold }
                        Text { Layout.fillWidth: true; text: "STRATEGY DISTRIBUTION"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.DemiBold }
                        Text { Layout.preferredWidth: 220; text: "ACTION FREQUENCIES"; color: Theme.textMuted; font.pixelSize: 10; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignRight }
                    }

                    // Virtualized Hand List
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        model: pf.handListModel
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 34
                            radius: Theme.radiusSm
                            color: index % 2 === 0 ? Theme.bgElevated : Theme.bgCanvas

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                // 4-color poker cards + suit tag
                                Row {
                                    Layout.preferredWidth: 165
                                    spacing: 4
                                    Repeater {
                                        model: cards
                                        Rectangle {
                                            width: 28; height: 22; radius: 4
                                            color: Theme.bgSurface
                                            border.color: Theme.borderDefault
                                            border.width: 1
                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.charAt(0) + root.suitGlyph(modelData)
                                                color: root.suitColor(modelData)
                                                font.family: Theme.fontMono
                                                font.pixelSize: 12
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                    Text {
                                        text: suitTag
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }

                                Text {
                                    Layout.preferredWidth: 110
                                    text: category
                                    color: Theme.textSecondary
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.preferredWidth: 70
                                    text: combos + " (" + reachPct.toFixed(0) + "%)"
                                    color: Theme.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }

                                // Stacked Strategy Bar
                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 14
                                    radius: 3
                                    color: Theme.bgSurface
                                    clip: true

                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: actionProbs
                                            Rectangle {
                                                height: parent.height
                                                width: parent.width * (modelData / 100.0)
                                                color: actionColors[index]
                                            }
                                        }
                                    }
                                }

                                // Exact Per-Action Percentages (Left-to-Right, matching bar order)
                                Item {
                                    Layout.preferredWidth: 220
                                    Layout.fillHeight: true
                                    Row {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 10
                                        Repeater {
                                            model: actionProbs
                                            Text {
                                                property string shortLbl: {
                                                    var l = actionLabels[index] || ""
                                                    if (l.indexOf("Fold") === 0) return "F"
                                                    if (l.indexOf("Call") === 0) return "C"
                                                    if (l.indexOf("Check") === 0) return "X"
                                                    if (l.indexOf("AllIn") === 0) return "AI"
                                                    return "R"
                                                }
                                                text: shortLbl + " " + modelData.toFixed(0) + "%"
                                                color: modelData >= 5.0 ? actionColors[index] : Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                font.weight: modelData >= 50.0 ? Font.Bold : Font.Normal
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
    }
}
