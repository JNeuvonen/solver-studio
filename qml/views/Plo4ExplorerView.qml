import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

Item {
    id: root
    property var ex: studio.plo4Explorer
    property bool flopPickerOpen: false
    property bool syntaxHelpOpen: false
    property int catTab: 0  // 0=Made, 1=Draws, 2=Blockers

    function suitColor(cardStr) {
        if (!cardStr || cardStr.length < 2) return "#E5E7EB"
        var s = cardStr.charAt(cardStr.length - 1)
        if (s === 's') return "#94A3B8"
        if (s === 'h') return "#F87171"
        if (s === 'd') return "#60A5FA"
        if (s === 'c') return "#4ADE80"
        return "#E5E7EB"
    }

    function suitSymbol(cardStr) {
        if (!cardStr || cardStr.length < 2) return ""
        var s = cardStr.charAt(cardStr.length - 1)
        if (s === 's') return "♠"
        if (s === 'h') return "♥"
        if (s === 'd') return "♦"
        if (s === 'c') return "♣"
        return s
    }

    function suitIdxColor(s) {
        if (s === 3) return "#94A3B8"
        if (s === 2) return "#F87171"
        if (s === 1) return "#60A5FA"
        return "#4ADE80"
    }

    function suitIdxSym(s) {
        if (s === 3) return "♠"
        if (s === 2) return "♥"
        if (s === 1) return "♦"
        return "♣"
    }

    Component.onCompleted: ex.ensureLoaded()
    onVisibleChanged: {
        if (visible) ex.ensureLoaded()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // =====================================================================
        // 1. TOP RIBBON: PACK SELECTOR + BOARD + POT/SPR + FLOP PICKER TOGGLE
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            radius: 10
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 10

                // Pack selector pills
                Row {
                    Layout.preferredWidth: implicitWidth
                    spacing: 4
                    Repeater {
                        model: [
                            { idx: 0, label: "Preflop" },
                            { idx: 1, label: "SRP (6bb)" },
                            { idx: 2, label: "3BP (18bb)" },
                            { idx: 3, label: "4BP (54bb)" }
                        ]
                        Rectangle {
                            height: 30
                            width: pLbl.implicitWidth + 18
                            radius: 6
                            color: ex.packType === modelData.idx ? Theme.accent : (pMa.containsMouse ? Theme.bgElevated : Theme.bgCanvas)
                            border.color: ex.packType === modelData.idx ? Theme.accentHover : Theme.borderSubtle
                            border.width: 1
                            Text {
                                id: pLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                color: ex.packType === modelData.idx ? "#FFFFFF" : Theme.textSecondary
                                font.family: Theme.fontSans
                                font.pixelSize: 12
                                font.weight: ex.packType === modelData.idx ? Font.DemiBold : Font.Medium
                            }
                            MouseArea {
                                id: pMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    ex.packType = modelData.idx
                                    if (modelData.idx === 0) root.flopPickerOpen = false
                                }
                            }
                        }
                    }
                }

                // Flop picker button (postflop only)
                Rectangle {
                    visible: ex.packType > 0
                    Layout.preferredWidth: fpRow.implicitWidth + 18
                    Layout.preferredHeight: 30
                    radius: 6
                    color: root.flopPickerOpen ? Theme.bgElevated : Theme.bgCanvas
                    border.color: root.flopPickerOpen ? Theme.accent : Theme.borderSubtle
                    border.width: 1
                    Row {
                        id: fpRow
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            text: "Flops (" + ex.flopList.length + ")"
                            color: Theme.textPrimary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: root.flopPickerOpen ? "▲" : "▼"
                            color: Theme.textMuted
                            font.pixelSize: 9
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            ex.refreshFlopList()
                            root.flopPickerOpen = !root.flopPickerOpen
                        }
                    }
                }

                // Board cards
                Row {
                    visible: ex.boardCards.length > 0
                    Layout.preferredWidth: implicitWidth
                    spacing: 4
                    Repeater {
                        model: ex.boardCards
                        Rectangle {
                            width: 34; height: 30; radius: 5
                            color: "#0F172A"
                            border.color: root.suitColor(modelData)
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: modelData.charAt(0) + root.suitSymbol(modelData)
                                color: root.suitColor(modelData)
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                font.weight: Font.Bold
                            }
                        }
                    }
                }

                // Node metrics pills
                Rectangle {
                    Layout.preferredHeight: 26
                    Layout.preferredWidth: mRow.implicitWidth + 16
                    radius: 6
                    color: Theme.bgCanvas
                    Row {
                        id: mRow
                        anchors.centerIn: parent
                        spacing: 10
                        Text {
                            text: ex.actingPlayer
                            color: Theme.accentHover
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.Bold
                        }
                        Text {
                            text: "Pot " + ex.potBb.toFixed(1) + "bb"
                            color: Theme.textPrimary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                        Text {
                            text: "Eff " + ex.effStackBb.toFixed(1) + "bb"
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                        Text {
                            text: "SPR " + ex.spr.toFixed(2)
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: ex.statusText
                    color: ex.busy ? Theme.warning : Theme.textMuted
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.maximumWidth: 340
                }
            }
        }

        // =====================================================================
        // 1B. COLLAPSIBLE FLOP BROWSER DRAWER
        // =====================================================================
        Rectangle {
            visible: root.flopPickerOpen && ex.packType > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 148
            radius: 10
            color: Theme.bgSurface
            border.color: Theme.accent
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TextField {
                        id: flopSearchBox
                        Layout.preferredWidth: 260
                        Layout.preferredHeight: 28
                        placeholderText: "Filter flop (e.g. As, paired, monotone, straight)..."
                        text: ex.flopFilter
                        onTextChanged: ex.flopFilter = text
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        background: Rectangle {
                            radius: 6; color: Theme.bgCanvas
                            border.color: flopSearchBox.activeFocus ? Theme.accent : Theme.borderSubtle
                        }
                    }
                    Row {
                        spacing: 4
                        Repeater {
                            model: ["", "paired", "monotone", "straight", "broadway", "ace_high"]
                            Rectangle {
                                height: 24; width: ftLbl.implicitWidth + 14; radius: 5
                                color: ex.flopFilter === modelData ? Theme.accent : Theme.bgCanvas
                                Text {
                                    id: ftLbl; anchors.centerIn: parent
                                    text: modelData === "" ? "All" : modelData
                                    color: ex.flopFilter === modelData ? "#FFFFFF" : Theme.textSecondary
                                    font.family: Theme.fontMono; font.pixelSize: 10
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: ex.flopFilter = modelData
                                }
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: "Click a flop to load"
                        color: Theme.textMuted; font.pixelSize: 11
                    }
                }

                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: flopFlow.width
                    contentHeight: flopFlow.implicitHeight
                    clip: true

                    Flow {
                        id: flopFlow
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: ex.flopList
                            Rectangle {
                                width: 138; height: 34; radius: 6
                                property bool isSel: ex.flopIndex === modelData.index
                                color: isSel ? "#1E293B" : (fMa.containsMouse ? Theme.bgElevated : Theme.bgCanvas)
                                border.color: isSel ? Theme.accent : Theme.borderSubtle
                                border.width: isSel ? 1.5 : 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6; anchors.rightMargin: 6
                                    spacing: 4
                                    Row {
                                        spacing: 2
                                        Repeater {
                                            model: modelData.boardCards
                                            Text {
                                                text: modelData.charAt(0) + root.suitSymbol(modelData)
                                                color: root.suitColor(modelData)
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        visible: modelData.cachedTurns > 0
                                        text: modelData.cachedTurns + "T"
                                        color: "#4ADE80"
                                        font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: modelData.hasEv
                                        text: "EV"
                                        color: "#38BDF8"
                                        font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                    }
                                }
                                MouseArea {
                                    id: fMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        ex.flopIndex = modelData.index
                                        root.flopPickerOpen = false
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // 2. MONKER HORIZONTAL TREE BREADCRUMBS + ACTION BUTTONS / RUNOUT GRID
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: ex.atStreetExit ? 136 : 86
            radius: 10
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                // Breadcrumb trail
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Flickable {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        contentWidth: crumbRow.implicitWidth
                        clip: true
                        Row {
                            id: crumbRow
                            spacing: 4
                            Repeater {
                                model: ex.breadcrumbs
                                Row {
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
                                        width: cTxt.implicitWidth + 16
                                        radius: 5
                                        color: modelData.active ? Theme.accent : (cMa.containsMouse ? Theme.bgElevated : Theme.bgCanvas)
                                        border.color: modelData.active ? Theme.accentHover : Theme.borderSubtle
                                        Text {
                                            id: cTxt
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: modelData.active ? "#FFFFFF" : Theme.textSecondary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: modelData.active ? Font.Bold : Font.Medium
                                        }
                                        MouseArea {
                                            id: cMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: ex.jumpToBreadcrumb(modelData.index)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Child action buttons (when at an Action node)
                Row {
                    id: childActionsRow
                    visible: !ex.atStreetExit && ex.childActions.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    spacing: 6
                    Repeater {
                        id: childActionsRep
                        model: ex.childActions
                        Rectangle {
                            width: Math.max(80, (childActionsRow.width - 6 * Math.max(0, childActionsRep.count - 1)) / Math.max(1, childActionsRep.count))
                            height: 36
                            radius: 6
                            color: aMa.containsMouse ? Theme.bgElevated : Theme.bgCanvas
                            border.color: modelData.color
                            border.width: 1

                            // Proportional fill background
                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: Math.max(4, parent.width * Math.min(1.0, modelData.freqPct / 100.0))
                                radius: 5
                                color: modelData.color
                                opacity: 0.22
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10; anchors.rightMargin: 10
                                Text {
                                    text: modelData.label
                                    color: Theme.textPrimary
                                    font.family: Theme.fontSans
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                                Item { Layout.fillWidth: true }
                                Column {
                                    Text {
                                        anchors.right: parent.right
                                        text: modelData.freqPct.toFixed(1) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 12
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: modelData.hasEv
                                        anchors.right: parent.right
                                        text: (modelData.evBb >= 0 ? "+" : "") + modelData.evBb.toFixed(2) + "bb"
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 9
                                    }
                                }
                            }

                            MouseArea {
                                id: aMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ex.takeAction(modelData.index)
                            }
                        }
                    }
                }

                // 52-card Runout Picker (when at a Flop or Turn exit)
                RowLayout {
                    visible: ex.atStreetExit
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 10

                    Grid {
                        columns: 13
                        rowSpacing: 3
                        columnSpacing: 3
                        Repeater {
                            model: ex.runoutCards
                            Rectangle {
                                width: 42; height: 20; radius: 4
                                opacity: modelData.dead ? 0.2 : 1.0
                                color: modelData.selected ? "#7C3AED"
                                     : (modelData.cached ? "#14532D" : Theme.bgCanvas)
                                border.color: modelData.selected ? "#C4B5FD"
                                            : (modelData.cached ? "#22C55E" : Theme.borderSubtle)
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.rank + root.suitIdxSym(modelData.suit)
                                    color: modelData.cached ? "#DCFCE7" : root.suitIdxColor(modelData.suit)
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !modelData.dead && !ex.busy
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: ex.selectRunoutCard(modelData.cardIdx)
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: "Green = cached instant load · Dark = click to solve on GPU"
                            color: Theme.textSecondary
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        Rectangle {
                            visible: ex.pendingUncachedCard >= 0
                            height: 32
                            width: solveBtnLbl.implicitWidth + 24
                            radius: 6
                            color: ex.busy ? Theme.bgElevated : Theme.accent
                            Text {
                                id: solveBtnLbl
                                anchors.centerIn: parent
                                text: ex.busy ? "Solving on GPU..." : ex.pendingUncachedLabel
                                color: "#FFFFFF"
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !ex.busy
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: ex.solvePendingRunout()
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // 3. MONKER HAND SEARCH + QUICK FILTERS + FILTERED SUBSET STRATEGY BAR
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 82
            radius: 10
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: monkerSearch
                        Layout.preferredWidth: 360
                        Layout.preferredHeight: 30
                        placeholderText: "Monker PLO4: (AK)(QJ), JJ+, ss, $B, 9876+, :nfd !pair..."
                        onTextChanged: searchTimer.restart()
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        background: Rectangle {
                            radius: 6
                            color: Theme.bgCanvas
                            border.color: monkerSearch.activeFocus ? Theme.accent : Theme.borderSubtle
                        }
                        Connections {
                            target: ex
                            function onFilterChanged() {
                                if (!monkerSearch.activeFocus && monkerSearch.text !== ex.searchQuery) {
                                    monkerSearch.text = ex.searchQuery
                                }
                            }
                        }
                        Timer {
                            id: searchTimer
                            interval: 120
                            onTriggered: ex.searchQuery = monkerSearch.text
                        }
                    }

                    Rectangle {
                        height: 26; width: 26; radius: 5
                        color: root.syntaxHelpOpen ? Theme.accent : Theme.bgCanvas
                        border.color: root.syntaxHelpOpen ? Theme.accentHover : Theme.borderSubtle
                        Text {
                            anchors.centerIn: parent; text: "?"
                            color: root.syntaxHelpOpen ? "#FFFFFF" : Theme.textSecondary
                            font.family: Theme.fontMono; font.pixelSize: 12; font.weight: Font.Bold
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: root.syntaxHelpOpen = !root.syntaxHelpOpen
                        }
                    }

                    // Quick Monker syntax presets
                    Row {
                        spacing: 4
                        Repeater {
                            model: ex.street === 0
                                   ? ["AA", "JJ+", "(AK)(QJ)", "ds", "$0g", "9876+"]
                                   : ["AA", "ss", "(AK)", ":nfd", ":wrap", ":set", ":2p", ":bnf"]
                            Rectangle {
                                required property var modelData
                                height: 26; width: qpLbl.implicitWidth + 14; radius: 5
                                color: ex.searchQuery === modelData ? Theme.accent : Theme.bgCanvas
                                border.color: Theme.borderSubtle
                                Text {
                                    id: qpLbl; anchors.centerIn: parent
                                    text: modelData
                                    color: ex.searchQuery === modelData ? "#FFFFFF" : Theme.textSecondary
                                    font.family: Theme.fontMono; font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        monkerSearch.text = modelData
                                        ex.applyQuickPreset(modelData)
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: ex.searchQuery.length > 0 || ex.selectedMade >= 0 || ex.selectedDraw >= 0 || ex.selectedBlocker > 0
                        height: 26; width: 56; radius: 5
                        color: "#3F1D2B"
                        border.color: "#F43F5E"
                        Text {
                            anchors.centerIn: parent; text: "Clear"
                            color: "#FDA4AF"; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                monkerSearch.text = ""
                                ex.clearFilters()
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Collapse suits toggle (postflop)
                    Rectangle {
                        visible: ex.street > 0
                        height: 26; width: colLbl.implicitWidth + 16; radius: 5
                        color: ex.collapsed ? Theme.accent : Theme.bgCanvas
                        border.color: ex.collapsed ? Theme.accentHover : Theme.borderSubtle
                        Text {
                            id: colLbl; anchors.centerIn: parent
                            text: ex.collapsed ? "Grouped: ON" : "Exact Combos"
                            color: ex.collapsed ? "#FFFFFF" : Theme.textSecondary
                            font.family: Theme.fontMono; font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: ex.collapsed = !ex.collapsed
                        }
                    }

                    // Sort controls
                    Row {
                        spacing: 4
                        Text {
                            text: "Sort:"
                            color: Theme.textMuted; font.pixelSize: 11
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Repeater {
                            model: {
                                var arr = [{ id: -2, lbl: "Weight" }]
                                if (ex.hasEvs) arr.push({ id: -1, lbl: "EV" })
                                for (var i = 0; i < ex.childActions.length; ++i) {
                                    arr.push({ id: i, lbl: ex.childActions[i].label })
                                }
                                return arr
                            }
                            Rectangle {
                                height: 24; width: sLbl.implicitWidth + 12; radius: 5
                                color: ex.sortMode === modelData.id ? Theme.bgElevated : Theme.bgCanvas
                                border.color: ex.sortMode === modelData.id ? Theme.accent : Theme.borderSubtle
                                Text {
                                    id: sLbl; anchors.centerIn: parent
                                    text: modelData.lbl
                                    color: ex.sortMode === modelData.id ? Theme.textPrimary : Theme.textMuted
                                    font.family: Theme.fontMono; font.pixelSize: 10
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: ex.sortMode = modelData.id
                                }
                            }
                        }
                    }
                }

                // Live Filtered Subset Summary Bar
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        text: "Filtered: " + ex.filteredPct.toFixed(1) + "% (" + ex.filteredCombos.toFixed(0) + " / " + ex.totalCombos.toFixed(0) + " combos)"
                              + (ex.hasEvs ? ("  ·  Avg EV " + (ex.filteredAvgEv >= 0 ? "+" : "") + ex.filteredAvgEv.toFixed(2) + "bb") : "")
                        color: Theme.textSecondary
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
                                model: ex.filteredActions
                                Rectangle {
                                    width: Math.max(0, parent.width * (modelData.freqPct / 100.0))
                                    height: parent.height
                                    color: modelData.color
                                    Text {
                                        visible: parent.width >= 48
                                        anchors.centerIn: parent
                                        text: modelData.label + " " + modelData.freqPct.toFixed(0) + "%"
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
            }
        }

        // =====================================================================
        // 3A. MONKER PLO4 SYNTAX CHEAT-SHEET (collapsible via '?')
        // =====================================================================
        Rectangle {
            visible: root.syntaxHelpOpen
            Layout.fillWidth: true
            Layout.preferredHeight: 62
            radius: 8
            color: "#0F172A"
            border.color: "#38BDF8"
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Text {
                        text: "MONKER SYNTAX:"
                        color: "#38BDF8"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                    }
                    Text {
                        text: "Suits: (AK), (AK)(QJ), ss, As  ·  Ranges: JJ+, TT-66, AT+, 9876+, [A-T]  ·  Logic: , OR  |  space/: AND  |  ! NOT"
                        color: Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 10
                        elide: Text.ElideRight; Layout.fillWidth: true
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Text {
                        text: "MACROS & TAGS:"
                        color: "#A78BFA"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                    }
                    Text {
                        text: "$B(T-A) $M(7-T) $Z(2-6) $W(wheel) $0g/$1g/$2g $ds $ss $rb $np $op  ·  Board: :set :2p :tp :ovp :str :fl :nfd :fd :wrap :oesd :bnf :bns"
                        color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 10
                        elide: Text.ElideRight; Layout.fillWidth: true
                    }
                }
            }
        }

        // =====================================================================
        // 3B. HERO HAND SPOTLIGHT (when opened from Trainer / Hand Review)
        // =====================================================================
        Rectangle {
            visible: ex.heroHandSummary && ex.heroHandSummary.handStr !== undefined
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            radius: 8
            color: "#172554"
            border.color: "#38BDF8"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 12
                spacing: 12
                Text {
                    text: "HERO HAND"
                    color: "#7DD3FC"
                    font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                }
                Row {
                    spacing: 3
                    Repeater {
                        model: ex.heroHandSummary.cardsList || []
                        Rectangle {
                            width: 28; height: 22; radius: 4
                            color: "#0F172A"
                            border.color: root.suitColor(modelData)
                            Text {
                                anchors.centerIn: parent
                                text: modelData.charAt(0) + root.suitSymbol(modelData)
                                color: root.suitColor(modelData)
                                font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                            }
                        }
                    }
                }
                Text {
                    visible: ex.street > 0
                    text: (ex.heroHandSummary.madeCat || "") + (ex.heroHandSummary.drawCat && ex.heroHandSummary.drawCat !== "No Draw" ? (" + " + ex.heroHandSummary.drawCat) : "")
                    color: "#E0F2FE"; font.pixelSize: 11; font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                Row {
                    spacing: 8
                    Repeater {
                        model: ex.heroHandSummary.freqs || []
                        Text {
                            text: modelData.label + " " + modelData.pct.toFixed(1) + "%"
                                  + (ex.hasEvs ? (" (" + (modelData.ev >= 0 ? "+" : "") + modelData.ev.toFixed(2) + ")") : "")
                            color: modelData.color
                            font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                        }
                    }
                }
            }
        }

        // =====================================================================
        // 4. MAIN SPLIT: LEFT CATEGORY/DRAW/BLOCKER PANEL + RIGHT COMBO TABLE
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            // LEFT PANEL: MADE / DRAWS / BLOCKERS BREAKDOWN
            Rectangle {
                Layout.preferredWidth: 330
                Layout.fillHeight: true
                radius: 10
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    // Category Tabs
                    Row {
                        id: catTabsRow
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        spacing: 4
                        Repeater {
                            id: catTabsRep
                            model: ex.street === 0
                                   ? [{ id: 0, lbl: "Preflop Classes" }]
                                   : (ex.street < 3
                                      ? [{ id: 0, lbl: "Made Hands" }, { id: 1, lbl: "Draws" }, { id: 2, lbl: "Blockers" }]
                                      : [{ id: 0, lbl: "Made Hands" }, { id: 2, lbl: "Blockers" }])
                            Rectangle {
                                width: Math.max(60, (catTabsRow.width - 4 * Math.max(0, catTabsRep.count - 1)) / Math.max(1, catTabsRep.count))
                                height: 28; radius: 6
                                property bool act: root.catTab === modelData.id || (ex.street === 0 && modelData.id === 0)
                                color: act ? Theme.bgElevated : Theme.bgCanvas
                                border.color: act ? Theme.accent : Theme.borderSubtle
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    color: act ? Theme.textPrimary : Theme.textMuted
                                    font.family: Theme.fontSans; font.pixelSize: 11; font.weight: act ? Font.DemiBold : Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: root.catTab = modelData.id
                                }
                            }
                        }
                    }

                    // Category rows list
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 4
                        model: (ex.street === 0 || root.catTab === 0) ? ex.madeRows
                             : (root.catTab === 1 ? ex.drawRows : ex.blockerRows)

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 44
                            radius: 6
                            color: modelData.selected ? "#1E293B" : (catMa.containsMouse ? Theme.bgElevated : Theme.bgCanvas)
                            border.color: modelData.selected ? Theme.accent : Theme.borderSubtle
                            border.width: modelData.selected ? 1.5 : 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 6
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: modelData.name
                                        color: Theme.textPrimary
                                        font.family: Theme.fontSans
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: modelData.pct.toFixed(1) + "%"
                                        color: Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                    }
                                    Text {
                                        visible: modelData.hasEv
                                        text: (modelData.avgEv >= 0 ? "+" : "") + modelData.avgEv.toFixed(2)
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                }

                                // Stacked action bar
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 8
                                    radius: 3
                                    color: "#0F172A"
                                    clip: true
                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: modelData.freqs
                                            Rectangle {
                                                width: Math.max(0, parent.width * (modelData.pct / 100.0))
                                                height: parent.height
                                                color: modelData.color
                                            }
                                        }
                                    }
                                }
                            }

                            MouseArea {
                                id: catMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (ex.street === 0 || root.catTab === 0) ex.selectedMade = modelData.id
                                    else if (root.catTab === 1) ex.selectedDraw = modelData.id
                                    else ex.selectedBlocker = modelData.id
                                }
                            }
                        }
                    }
                }
            }

            // RIGHT PANEL: VIRTUALIZED 60 FPS MONKER COMBO TABLE
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    // Table Header
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        Layout.rightMargin: 8
                        spacing: 10
                        Text { Layout.preferredWidth: 152; text: "HAND"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { Layout.preferredWidth: 56; text: "WEIGHT"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { Layout.preferredWidth: 210; text: "STRATEGY"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { Layout.fillWidth: true; text: ex.hasEvs ? "FREQS & ACTION EVs (bb)" : "ACTION FREQS"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { visible: ex.street > 0; Layout.preferredWidth: 140; text: "CATEGORY"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSubtle }

                    ListView {
                        id: comboList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        model: ex.comboTableModel
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            id: comboRow
                            required property int index
                            required property var cardsList
                            required property double weight
                            required property int comboCount
                            required property var freqs
                            required property string madeCat
                            required property string drawCat
                            required property bool isHeroHand

                            width: comboList.width - 6
                            height: 36
                            radius: 6
                            color: comboRow.isHeroHand ? "#1E3A5F" : (comboRow.index % 2 === 0 ? Theme.bgCanvas : "#111622")
                            border.color: comboRow.isHeroHand ? "#38BDF8" : "transparent"
                            border.width: comboRow.isHeroHand ? 1.5 : 0

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8; anchors.rightMargin: 8
                                spacing: 10

                                // 4-color Hand Cards
                                Row {
                                    Layout.preferredWidth: 152
                                    spacing: 3
                                    Repeater {
                                        model: comboRow.cardsList
                                        Rectangle {
                                            width: 28; height: 22; radius: 4
                                            color: "#0B1120"
                                            border.color: root.suitColor(modelData)
                                            border.width: 1
                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.charAt(0) + root.suitSymbol(modelData)
                                                color: root.suitColor(modelData)
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                    Text {
                                        visible: comboRow.comboCount > 1
                                        text: "×" + comboRow.comboCount
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }

                                // Weight
                                Text {
                                    Layout.preferredWidth: 56
                                    text: comboRow.weight.toFixed(2)
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }

                                // Monker Proportional Action Bar
                                Rectangle {
                                    Layout.preferredWidth: 210
                                    Layout.preferredHeight: 16
                                    radius: 4
                                    color: "#0F172A"
                                    clip: true
                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: comboRow.freqs
                                            Rectangle {
                                                width: Math.max(0, parent.width * (modelData.pct / 100.0))
                                                height: parent.height
                                                color: modelData.color
                                            }
                                        }
                                    }
                                }

                                // Per-action Freq % + EV
                                Row {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    clip: true
                                    Repeater {
                                        model: comboRow.freqs
                                        Text {
                                            visible: modelData.pct >= 0.5 || modelData.hasEv
                                            text: modelData.pct.toFixed(0) + "%"
                                                  + (modelData.hasEv ? ("(" + (modelData.ev >= 0 ? "+" : "") + modelData.ev.toFixed(1) + ")") : "")
                                            color: modelData.pct >= 15.0 ? modelData.color : Theme.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: modelData.pct >= 30.0 ? Font.Bold : Font.Normal
                                        }
                                    }
                                }

                                // Made / Draw / Blocker tag
                                Text {
                                    visible: ex.street > 0
                                    Layout.preferredWidth: 140
                                    text: comboRow.madeCat
                                          + (comboRow.drawCat && comboRow.drawCat !== "No Draw" ? (" · " + comboRow.drawCat) : "")
                                    color: Theme.textMuted
                                    font.family: Theme.fontSans
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
