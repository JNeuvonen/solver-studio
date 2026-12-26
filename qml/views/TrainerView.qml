import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

Item {
    id: root
    Component.onCompleted: Qt.callLater(function() { root.forceActiveFocus() })
    onVisibleChanged: if (visible) Qt.callLater(function() { root.forceActiveFocus() })
    property var tr: studio.trainer
    property var inspectedDecision: null
    property var hoveredRangeCell: null
    property var lockedRangeCell: null
    property var activeRangeCell: lockedRangeCell ? lockedRangeCell : hoveredRangeCell
    property bool leakFinderOpen: false
    property int leakPotFilter: -1
    property bool resultsGraphOpen: false
    property int resultsModeFilter: 1
    property bool hudStatsOpen: false
    property int hudModeFilter: 1
    property bool handReviewOpen: false
    property int handReviewIdx: 0
    property int handReviewStep: 0
    property bool simExplorerOpen: false
    property var explorerFlopList: []
    property int explorerHoverCell: -1
    property string explorerViewMode: "strategy"
    property var explorerCombos: []
    property var explorerLeftCombos: []
    property var explorerRightCombos: []
    focus: visible

    function openLeakFinder() {
        tr.refreshLeakReport(root.leakPotFilter)
        root.leakFinderOpen = true
    }

    function closeLeakFinder() {
        root.leakFinderOpen = false
        root.forceActiveFocus()
    }

    function openResultsGraph() {
        if (tr.trainerMode === 2) root.resultsModeFilter = 2
        tr.refreshResultsReport(root.resultsModeFilter)
        root.resultsGraphOpen = true
    }

    function closeResultsGraph() {
        root.resultsGraphOpen = false
        root.forceActiveFocus()
    }

    function openHudStats() {
        if (tr.trainerMode === 2) root.hudModeFilter = 2
        tr.refreshHudStats(root.hudModeFilter)
        root.hudStatsOpen = true
    }

    function closeHudStats() {
        root.hudStatsOpen = false
        root.forceActiveFocus()
    }

    function selectReviewHand(idx) {
        if (!tr.handReviews || tr.handReviews.length === 0) return
        root.handReviewIdx = Math.max(0, Math.min(idx || 0, tr.handReviews.length - 1))
        var r = tr.handReviews[root.handReviewIdx]
        var st = (r && r.steps) ? r.steps : []
        // Jump directly to first exploit-shift step if present, otherwise end of hand.
        var jump = Math.max(0, st.length - 1)
        for (var i = 0; i < st.length; ++i) {
            if (st[i].shifted) { jump = i; break }
        }
        root.handReviewStep = jump
    }

    function openHandReview(idx) {
        if (!tr.handReviews || tr.handReviews.length === 0) return
        root.selectReviewHand(idx || 0)
        root.handReviewOpen = true
    }

    function closeHandReview() {
        root.handReviewOpen = false
        root.forceActiveFocus()
    }

    function updateExplorerCombos(cellIdx) {
        if (cellIdx < 0 || cellIdx >= 169) {
            root.explorerCombos = []
            root.explorerLeftCombos = []
            root.explorerRightCombos = []
            return
        }
        if (simExplorerOverlay.isCompare) {
            root.explorerLeftCombos = tr.explorerCombosForCellInPot(Number(simExplorerOverlay.st.leftPt), cellIdx)
            root.explorerRightCombos = tr.explorerCombosForCellInPot(Number(simExplorerOverlay.st.rightPt), cellIdx)
        } else {
            root.explorerCombos = tr.explorerCombosForCell(cellIdx)
        }
    }

    function isPlo4Active() {
        return (tr.potType >= 5 && tr.potType <= 7) || tr.trainerMode === 2 || tr.trainerMode === 3
    }

    function openSimExplorer(compareMode) {
        if (root.isPlo4Active()) {
            root.openPlo4ExplorerForCurrentNode()
            return
        }
        if ((tr.trainerMode === 1 || tr.trainerMode === 4 || tr.trainerMode === 5) && tr.streetLabel === "PREFLOP") {
            tr.openExplorerPreflop(tr.trainerMode === 4 ? 200 : (tr.trainerMode === 5 ? 50 : 100), 0)
        } else {
            tr.openExplorer(-1, -1, !!compareMode)
        }
        studio.openUnifiedExplorer(0, true)
    }

    function openPlo4ExplorerForCurrentNode() {
        var ctx = tr.currentPlo4ExplorerContext()
        studio.plo4Explorer.openFromTrainer(
            ctx.potType, ctx.flopIdx, ctx.street,
            ctx.flopPath, ctx.turnCard, ctx.turnPath,
            ctx.riverCard, ctx.riverPath, ctx.heroHand,
            ctx.preflopNodeId)
        studio.openUnifiedExplorer(1, true)
    }

    function openSimExplorerFromDecision(historyIdx) {
        if (root.isPlo4Active()) {
            root.openPlo4ExplorerForCurrentNode()
            return
        }
        tr.openExplorerFromDecision(historyIdx)
        studio.openUnifiedExplorer(0, true)
    }

    function closeSimExplorer() {
        root.simExplorerOpen = false
        root.forceActiveFocus()
    }

    function openRangeInspector(dec, historyIdx) {
        if (root.isPlo4Active()) {
            root.openPlo4ExplorerForCurrentNode()
            return
        }
        root.openSimExplorerFromDecision(historyIdx !== undefined ? historyIdx : 0)
    }

    function closeRangeInspector() {
        root.inspectedDecision = null
        root.hoveredRangeCell = null
        root.lockedRangeCell = null
        root.forceActiveFocus()
    }

    // Crisp 4-color deck on ivory playing cards (maximum readability at speed)
    function cardSuitColor(cardStr) {
        if (!cardStr || cardStr.length < 2) return "#1B2028"
        var s = cardStr.charAt(1)
        if (s === "h") return "#C92A3E"  // Deep Crimson Hearts
        if (s === "d") return "#1D6FD8"  // Royal Blue Diamonds
        if (s === "c") return "#1B8A5A"  // Emerald Clubs
        return "#1E242E"                 // Jet Black Spades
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

    function parseCardList(str) {
        if (!str || str === "Preflop") return []
        var clean = str.replace(/\s+/g, "")
        var out = []
        for (var i = 0; i + 1 < clean.length; i += 2) {
            out.push(clean.substr(i, 2))
        }
        return out
    }

    // Reusable 4-color mini card strip (for Range Inspector, Feedback bar, and Recent Decisions)
    component MiniCardRow: Row {
        property string cardsText: ""
        property int cardW: 26
        property int cardH: 20
        property int fontPx: 11
        property bool goldBorder: false
        spacing: 3
        Repeater {
            model: root.parseCardList(parent.cardsText)
            Rectangle {
                width: parent.cardW
                height: parent.cardH
                radius: 4
                color: "#F5F7FA"
                border.color: parent.goldBorder ? "#F0B93A" : "#CBD3DF"
                border.width: parent.goldBorder ? 1.5 : 1
                Text {
                    anchors.centerIn: parent
                    text: modelData.charAt(0) + root.suitGlyph(modelData)
                    color: root.cardSuitColor(modelData)
                    font.family: Theme.fontMono
                    font.pixelSize: parent.parent.fontPx
                    font.weight: Font.Black
                }
            }
        }
    }

    // Reusable crisp playing card component
    component PlayingCard: Rectangle {
        property string card: ""
        property bool faceDown: false
        property bool emptySlot: false
        width: 68; height: 96; radius: 8
        color: emptySlot ? "#181E2720" : (faceDown ? "#1C2538" : "#F5F7FA")
        border.color: emptySlot ? "#33475C44" : (faceDown ? "#384B6E" : "#CBD3DF")
        border.width: emptySlot ? 1.5 : 1.5

        // Face-down patterned inner frame
        Rectangle {
            visible: parent.faceDown && !parent.emptySlot
            anchors.fill: parent
            anchors.margins: 5
            radius: 5
            color: "#151D2E"
            border.color: "#2E4060"
            border.width: 1
            Text {
                anchors.centerIn: parent
                text: "❖"
                color: "#3F5885"
                font.pixelSize: 22
            }
        }

        // Top-left corner index
        Column {
            visible: !parent.faceDown && !parent.emptySlot && parent.card.length >= 2
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.leftMargin: 6
            anchors.topMargin: 4
            spacing: -3
            Text {
                text: parent.parent.card.charAt(0)
                color: root.cardSuitColor(parent.parent.card)
                font.family: Theme.fontMono
                font.pixelSize: Math.round(parent.parent.height * 0.24)
                font.weight: Font.Black
            }
            Text {
                text: root.suitGlyph(parent.parent.card)
                color: root.cardSuitColor(parent.parent.card)
                font.pixelSize: Math.round(parent.parent.height * 0.19)
            }
        }

        // Center large suit pip
        Text {
            visible: !parent.faceDown && !parent.emptySlot && parent.card.length >= 2
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 8
            anchors.horizontalCenterOffset: 4
            text: root.suitGlyph(parent.card)
            color: root.cardSuitColor(parent.card)
            font.pixelSize: Math.round(parent.height * 0.42)
        }
    }

    // Gold Dealer Button puck
    component DealerButton: Rectangle {
        width: 26; height: 26; radius: 13
        color: "#F0B93A"
        border.color: "#FFF1C2"
        border.width: 1.5
        Text {
            anchors.centerIn: parent
            text: "D"
            color: "#1A1405"
            font.family: Theme.fontSans
            font.pixelSize: 12
            font.weight: Font.Black
        }
    }

    // Prominent Felt Bet Chip Stack + Color-Coded Action Badge (PokerStars / GTO Wizard style)
    component FeltActionCluster: Row {
        property string actionText: ""
        property string actionColor: "#2F9E66"
        property double betAmount: 0
        visible: actionText.length > 0 || betAmount > 0.05
        spacing: 8

        // Bold color-coded action pill
        Rectangle {
            visible: parent.actionText.length > 0
            height: 28
            width: actPillTxt.implicitWidth + 22
            radius: 14
            color: parent.actionColor
            border.color: "#66FFFFFF"
            border.width: 1
            anchors.verticalCenter: parent.verticalCenter
            Text {
                id: actPillTxt
                anchors.centerIn: parent
                text: parent.parent.actionText
                color: "#FFFFFF"
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.weight: Font.Black
            }
        }

        // Stacked poker chip + bb amount pill (separate from center pot!)
        Rectangle {
            visible: parent.betAmount > 0.05
            height: 30
            width: chipRow.implicitWidth + 20
            radius: 15
            color: "#E60B1218"
            border.color: "#F0B93A"
            border.width: 1.5
            anchors.verticalCenter: parent.verticalCenter
            Row {
                id: chipRow
                anchors.centerIn: parent
                spacing: 7
                // Mini stacked chip icon
                Item {
                    width: 16; height: 18
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle { x: 0; y: 6; width: 16; height: 10; radius: 5; color: "#C98A1A"; border.color: "#FFF1C2"; border.width: 1 }
                    Rectangle { x: 0; y: 3; width: 16; height: 10; radius: 5; color: "#E5A93B"; border.color: "#FFF1C2"; border.width: 1 }
                    Rectangle { x: 0; y: 0; width: 16; height: 10; radius: 5; color: "#F6C85F"; border.color: "#FFF6D6"; border.width: 1 }
                }
                Text {
                    text: parent.parent.parent.betAmount.toFixed(1) + " bb"
                    color: "#FFF7E0"
                    font.family: Theme.fontMono
                    font.pixelSize: 13
                    font.weight: Font.Black
                }
            }
        }
    }

    Keys.onPressed: function(event) {
        if (!visible) return
        if (root.simExplorerOpen) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_E) {
                root.closeSimExplorer()
                event.accepted = true
            }
            return
        }
        if (root.handReviewOpen) {
            var curRev = (tr.handReviews && root.handReviewIdx < tr.handReviews.length) ? tr.handReviews[root.handReviewIdx] : null
            var curSteps = (curRev && curRev.steps) ? curRev.steps : []
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_P) {
                root.closeHandReview()
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_A) {
                if (root.handReviewStep > 0) root.handReviewStep -= 1
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_D) {
                if (root.handReviewStep + 1 < curSteps.length) root.handReviewStep += 1
                event.accepted = true
            } else if (event.key === Qt.Key_Up && root.handReviewIdx + 1 < tr.handReviews.length) {
                root.selectReviewHand(root.handReviewIdx + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down && root.handReviewIdx > 0) {
                root.selectReviewHand(root.handReviewIdx - 1)
                event.accepted = true
            }
            return
        }
        if (root.hudStatsOpen) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_H) {
                root.closeHudStats()
                event.accepted = true
            }
            return
        }
        if (root.resultsGraphOpen) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_G) {
                root.closeResultsGraph()
                event.accepted = true
            }
            return
        }
        if (root.leakFinderOpen) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_L) {
                root.closeLeakFinder()
                event.accepted = true
            }
            return
        }
        if (event.key === Qt.Key_E) {
            root.openSimExplorer(false)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_P) {
            root.openHandReview(0)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_H) {
            root.openHudStats()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_G) {
            root.openResultsGraph()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_L) {
            root.openLeakFinder()
            event.accepted = true
            return
        }
        if (root.inspectedDecision) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_V) {
                root.closeRangeInspector()
                event.accepted = true
            }
            return
        }
        if (event.key === Qt.Key_Z && tr.decisionHistory.length > 0 && !tr.busy) {
            tr.undoDecision(0)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_V && tr.hasFeedback) {
            root.openRangeInspector(tr.lastFeedback)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Space) {
            if (tr.waitingForHero && !tr.busy) {
                tr.takeHeroHotkey("R")
                event.accepted = true
                return
            }
            if (!tr.handActive || tr.handFinished) {
                tr.startNewHand()
                event.accepted = true
                return
            }
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (!tr.handActive || tr.handFinished) {
                tr.startNewHand()
                event.accepted = true
                return
            }
        }
        if (tr.waitingForHero && !tr.busy) {
            if (event.key === Qt.Key_Q || event.key === Qt.Key_F) {
                tr.takeHeroHotkey("Q"); event.accepted = true; return
            }
            if (event.key === Qt.Key_R || event.key === Qt.Key_C) {
                tr.takeHeroHotkey("R"); event.accepted = true; return
            }
            if (event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                tr.takeHeroHotkey(String(event.key - Qt.Key_0)); event.accepted = true; return
            }
            if (event.key === Qt.Key_G) {
                tr.rerollRng(); event.accepted = true; return
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        // =====================================================================
        // TOP BAR: Mode & Pot Selector + Hero Pos + Cache Status
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 12

                // Real Poker 100bb + Drill Pot Pills
                Row {
                    spacing: 5
                    Rectangle {
                        height: 28
                        width: rp50Lbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 5 ? "#B45309" : Theme.bgElevated
                        border.color: tr.trainerMode === 5 ? "#F59E0B" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: rp50Lbl
                            anchors.centerIn: parent
                            text: "Real Poker 50bb"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 5 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 5 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 5 }
                        }
                    }

                    Rectangle {
                        height: 28
                        width: rpLbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 1 ? "#1E7E57" : Theme.bgElevated
                        border.color: tr.trainerMode === 1 ? "#34C78A" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: rpLbl
                            anchors.centerIn: parent
                            text: "Real Poker 100bb"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 1 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 1 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 1 }
                        }
                    }

                    Rectangle {
                        height: 28
                        width: rp100lLbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 6 ? "#0F766E" : Theme.bgElevated
                        border.color: tr.trainerMode === 6 ? "#2DD4BF" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: rp100lLbl
                            anchors.centerIn: parent
                            text: "Real Poker 100bb Limp"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 6 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 6 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 6 }
                        }
                    }

                    Rectangle {
                        height: 28
                        width: rp200Lbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 4 ? "#1E6F7E" : Theme.bgElevated
                        border.color: tr.trainerMode === 4 ? "#38BDF8" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: rp200Lbl
                            anchors.centerIn: parent
                            text: "Real Poker 200bb"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 4 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 4 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 4 }
                        }
                    }

                    Rectangle {
                        height: 28
                        width: plo4RpLbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 2 ? "#7C3AED" : Theme.bgElevated
                        border.color: tr.trainerMode === 2 ? "#A78BFA" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: plo4RpLbl
                            anchors.centerIn: parent
                            text: "PLO4 Real 100bb"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 2 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 2 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 2 }
                        }
                    }

                    Rectangle {
                        height: 28
                        width: plo4PfLbl.implicitWidth + 20
                        radius: Theme.radiusMd
                        color: tr.trainerMode === 3 ? "#0D9488" : Theme.bgElevated
                        border.color: tr.trainerMode === 3 ? "#2DD4BF" : Theme.borderDefault
                        border.width: 1
                        Text {
                            id: plo4PfLbl
                            anchors.centerIn: parent
                            text: "PLO4 Preflop"
                            font.pixelSize: 12
                            font.weight: tr.trainerMode === 3 ? Font.Bold : Font.Medium
                            color: tr.trainerMode === 3 ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.trainerMode = 3 }
                        }
                    }

                    Rectangle {
                        visible: tr.trainerMode === 2 || tr.trainerMode === 3
                        height: 26
                        width: mkLbl.implicitWidth + 14
                        radius: 5
                        color: tr.plo4PreflopMonker ? "#1D4ED8" : Theme.bgCanvas
                        border.color: tr.plo4PreflopMonker ? "#60A5FA" : Theme.borderSubtle
                        Text {
                            id: mkLbl
                            anchors.centerIn: parent
                            text: tr.plo4PreflopMonker ? "Monker 5k" : "No-Limp 74f"
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: tr.plo4PreflopMonker ? "#FFFFFF" : Theme.textSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.plo4PreflopMonker = !tr.plo4PreflopMonker }
                        }
                    }

                    Row {
                        visible: tr.trainerMode === 3
                        spacing: 4
                        Repeater {
                            model: [
                                { id: 4, lbl: "Full Pre" },
                                { id: 0, lbl: "BTN Open" },
                                { id: 1, lbl: "BB vs Open" },
                                { id: 5, lbl: "BB vs Limp" },
                                { id: 6, lbl: "BTN vs Iso" },
                                { id: 2, lbl: "BTN vs 3B" },
                                { id: 3, lbl: "BB vs 4B" }
                            ]
                            Rectangle {
                                height: 26
                                width: pfsLbl.implicitWidth + 14
                                radius: 5
                                color: tr.plo4PreflopSpot === modelData.id ? "#14B8A6" : Theme.bgCanvas
                                border.color: tr.plo4PreflopSpot === modelData.id ? "#5EEAD4" : Theme.borderSubtle
                                Text {
                                    id: pfsLbl
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    font.weight: tr.plo4PreflopSpot === modelData.id ? Font.Bold : Font.Medium
                                    color: tr.plo4PreflopSpot === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { root.forceActiveFocus(); tr.plo4PreflopSpot = modelData.id }
                                }
                            }
                        }
                    }

                    Row {
                        visible: tr.trainerMode === 3
                        spacing: 4
                        Repeater {
                            model: [
                                { id: 0, lbl: "All 100%" },
                                { id: 1, lbl: "Bot 50%" },
                                { id: 2, lbl: "Bot 30%" },
                                { id: 3, lbl: "Top 50%" },
                                { id: 4, lbl: "Mixed" }
                            ]
                            Rectangle {
                                height: 26
                                width: pfbLbl.implicitWidth + 12
                                radius: 5
                                color: tr.plo4PreflopBand === modelData.id ? "#D97706" : Theme.bgCanvas
                                border.color: tr.plo4PreflopBand === modelData.id ? "#FCD34D" : Theme.borderSubtle
                                Text {
                                    id: pfbLbl
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: tr.plo4PreflopBand === modelData.id ? Font.Bold : Font.Medium
                                    color: tr.plo4PreflopBand === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { root.forceActiveFocus(); tr.plo4PreflopBand = modelData.id }
                                }
                            }
                        }
                    }

                    Repeater {
                        model: [
                            { id: 0, label: "Drill · 3BP" },
                            { id: 4, label: "Drill · 3BP 200bb" },
                            { id: 1, label: "Drill · SRP" },
                            { id: 9, label: "Drill · SRP 200bb" },
                            { id: 2, label: "Drill · 4BP" },
                            { id: 10, label: "Drill · 4BP 200bb" },
                            { id: 6, label: "PLO4 · SRP" },
                            { id: 5, label: "PLO4 · 3BP" },
                            { id: 7, label: "PLO4 · 4BP" }
                        ]
                        Rectangle {
                            height: 28
                            width: ptLbl.implicitWidth + 18
                            radius: Theme.radiusMd
                            color: (tr.trainerMode === 0 && tr.potType === modelData.id) ? Theme.accent : Theme.bgElevated
                            border.color: (tr.trainerMode === 0 && tr.potType === modelData.id) ? Theme.accentHover : Theme.borderDefault
                            border.width: 1
                            Text {
                                id: ptLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                font.pixelSize: 12
                                font.weight: (tr.trainerMode === 0 && tr.potType === modelData.id) ? Font.DemiBold : Font.Medium
                                color: (tr.trainerMode === 0 && tr.potType === modelData.id) ? "#FFFFFF" : Theme.textSecondary
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.forceActiveFocus()
                                    if (tr.trainerMode !== 0) tr.trainerMode = 0
                                    tr.potType = modelData.id
                                }
                            }
                        }
                    }
                }

                Rectangle { width: 1; height: 20; color: Theme.borderSubtle }

                // Hero Position
                Row {
                    spacing: 4
                    Text {
                        text: "Hero:"
                        color: Theme.textMuted
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                        rightPadding: 4
                    }
                    Repeater {
                        model: [
                            { id: 0, label: "Random" },
                            { id: 1, label: "BTN (IP)" },
                            { id: 2, label: "BB (OOP)" }
                        ]
                        Rectangle {
                            height: 26
                            width: hpLbl.implicitWidth + 14
                            radius: Theme.radiusSm
                            color: tr.heroPosition === modelData.id ? Theme.bgActive : Theme.bgCanvas
                            border.color: tr.heroPosition === modelData.id ? Theme.accent : Theme.borderSubtle
                            border.width: 1
                            Text {
                                id: hpLbl
                                anchors.centerIn: parent
                                text: modelData.label
                                font.pixelSize: 11
                                color: tr.heroPosition === modelData.id ? Theme.textPrimary : Theme.textSecondary
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { root.forceActiveFocus(); tr.heroPosition = modelData.id }
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    height: 26
                    width: rgLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.rngGrading ? "#362B16" : Theme.bgCanvas
                    border.color: tr.rngGrading ? "#F0B93A" : Theme.borderSubtle
                    border.width: 1
                    Text {
                        id: rgLbl
                        anchors.centerIn: parent
                        text: tr.rngGrading ? "RNG Grade: ON" : "RNG Grade: OFF"
                        color: tr.rngGrading ? "#FBD38D" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.rngGrading = !tr.rngGrading }
                    }
                }

                Rectangle {
                    height: 26
                    width: drLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.dualRngMode ? "#3B1E14" : Theme.bgCanvas
                    border.color: tr.dualRngMode ? "#F97316" : Theme.borderSubtle
                    border.width: 1
                    Text {
                        id: drLbl
                        anchors.centerIn: parent
                        text: tr.dualRngMode ? "RNG: Dual (L/R)" : "RNG: Single"
                        color: tr.dualRngMode ? "#FDBA74" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.dualRngMode = !tr.dualRngMode }
                    }
                }

                Rectangle {
                    height: 26
                    width: btLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.bufferTurns ? "#1B2F4A" : Theme.bgCanvas
                    border.color: tr.bufferTurns ? "#4BA3E3" : Theme.borderSubtle
                    border.width: 1
                    Text {
                        id: btLbl
                        anchors.centerIn: parent
                        text: tr.bufferTurns ? ("5-Turn Buffer: " + tr.bufferedTurnCount) : "Turn Buffer: OFF"
                        color: tr.bufferTurns ? "#93C5FD" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.bufferTurns = !tr.bufferTurns }
                    }
                }

                Rectangle {
                    height: 26
                    width: adLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.autoDeal ? "#1C3B2E" : Theme.bgCanvas
                    border.color: tr.autoDeal ? Theme.positive : Theme.borderSubtle
                    border.width: 1
                    Text {
                        id: adLbl
                        anchors.centerIn: parent
                        text: tr.autoDeal ? "Auto-Deal: ON" : "Auto-Deal: OFF"
                        color: tr.autoDeal ? "#6EE7B7" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.autoDeal = !tr.autoDeal }
                    }
                }

                Rectangle {
                    height: 26
                    width: expLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.exploitVillain ? "#4A1D24" : Theme.bgCanvas
                    border.color: tr.exploitVillain ? "#F43F5E" : Theme.borderSubtle
                    border.width: 1
                    ToolTip.visible: expMa.containsMouse
                    ToolTip.delay: 250
                    ToolTip.text: tr.exploitVillain
                                  ? ("Experimental Nodelock Turn + River Max-Exploit ON\n" + tr.exploitSummary)
                                  : ("Experimental: Villain nodelocks turn + river to max-exploit your showdown/public leaks.\n" + tr.exploitSummary)
                    Text {
                        id: expLbl
                        anchors.centerIn: parent
                        text: tr.exploitVillain ? "Exploit (Exp): ON" : "Exploit (Exp): OFF"
                        color: tr.exploitVillain ? "#FDA4AF" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        id: expMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.exploitVillain = !tr.exploitVillain }
                    }
                }

                Rectangle {
                    height: 26
                    width: coLbl.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: tr.cachedOnly ? "#1C3B2E" : Theme.bgCanvas
                    border.color: tr.cachedOnly ? Theme.positive : Theme.borderSubtle
                    border.width: 1
                    Text {
                        id: coLbl
                        anchors.centerIn: parent
                        text: tr.cachedOnly ? "Cached Only: ON" : "Cached Only: OFF"
                        color: tr.cachedOnly ? "#6EE7B7" : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { root.forceActiveFocus(); tr.cachedOnly = !tr.cachedOnly }
                    }
                }

                Text {
                    text: tr.cachedFlopCount + "/" + tr.totalFlopPool + " flops"
                    color: Theme.positive
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                }

                StyledButton {
                    text: tr.handActive ? "Deal Next (Space)" : "Start Drilling"
                    primary: true
                    implicitWidth: 146
                    implicitHeight: 30
                    onClicked: {
                        root.forceActiveFocus()
                        tr.startNewHand()
                    }
                }
            }
        }

        // =====================================================================
        // SPOT / NODE DRILL PICKER BAR (Visible in Drill Mode)
        // =====================================================================
        Rectangle {
            visible: tr.trainerMode === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            radius: Theme.radiusMd
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 6

                Text {
                    text: "SPOT:"
                    color: Theme.textMuted
                    font.family: Theme.fontMono
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }

                Repeater {
                    model: [
                        { id: 0, label: "Full Hand" },
                        { id: 1, label: "Flop Only" },
                        { id: 2, label: "Turn Only" },
                        { id: 3, label: "River Only" },
                        { id: 4, label: "Facing C-Bet" },
                        { id: 5, label: "Facing Turn Bet" },
                        { id: 6, label: "Facing River Bet" },
                        { id: 7, label: "River Check-Raise" }
                    ]
                    Rectangle {
                        height: 24
                        width: spLbl.implicitWidth + 14
                        radius: 12
                        color: tr.drillSpot === modelData.id ? "#2B3A67" : Theme.bgCanvas
                        border.color: tr.drillSpot === modelData.id ? Theme.accent : Theme.borderSubtle
                        border.width: 1
                        Text {
                            id: spLbl
                            anchors.centerIn: parent
                            text: modelData.label
                            color: tr.drillSpot === modelData.id ? "#FFFFFF" : Theme.textSecondary
                            font.pixelSize: 11
                            font.weight: tr.drillSpot === modelData.id ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { root.forceActiveFocus(); tr.drillSpot = modelData.id }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
        }

        // =====================================================================
        // MAIN SPLIT: LEFT (Oval Poker Table + Feedback + Action Dock) | RIGHT (Stats)
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                // POKER TABLE STAGE
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusLg
                    color: "#0E1117"
                    border.color: Theme.borderSubtle
                    border.width: 1
                    clip: true

                    // Start Screen
                    Column {
                        visible: !tr.handActive && !tr.busy
                        anchors.centerIn: parent
                        spacing: 14
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "HU NLHE 100bb GTO Trainer"
                            color: Theme.textPrimary
                            font.pixelSize: 22
                            font.weight: Font.Bold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: tr.statusBanner
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                        }
                        StyledButton {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Deal First " + tr.potTypeLabel + " Hand"
                            primary: true
                            implicitWidth: 260
                            implicitHeight: 40
                            onClicked: { root.forceActiveFocus(); tr.startNewHand() }
                        }
                    }

                    // REAL OVAL POKER TABLE
                    Item {
                        visible: tr.handActive
                        anchors.fill: parent
                        anchors.margins: 18

                        // Outer Table Rail (Dark Slate-Wood Rim)
                        Rectangle {
                            id: tableRail
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 16, 860)
                            height: Math.min(parent.height - 96, 430)
                            radius: height / 2
                            color: "#222933"
                            border.color: "#36404F"
                            border.width: 3

                            // Inner Emerald-Slate Poker Felt
                            Rectangle {
                                id: tableFelt
                                anchors.fill: parent
                                anchors.margins: 16
                                radius: height / 2
                                gradient: Gradient {
                                    GradientStop { position: 0.0; color: "#193E31" }
                                    GradientStop { position: 0.5; color: "#133227" }
                                    GradientStop { position: 1.0; color: "#0E261D" }
                                }
                                border.color: "#295C49"
                                border.width: 2

                                // Subtle inner betting line ring
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 18
                                    radius: height / 2
                                    color: "transparent"
                                    border.color: "#22FFFFFF"
                                    border.width: 1
                                }

                                // Villain's prominent action badge + separate bet chip stack (top-center of felt)
                                FeltActionCluster {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 34
                                    actionText: tr.villainLastAction
                                    actionColor: tr.villainLastActionColor.length > 0 ? tr.villainLastActionColor : "#2F9E66"
                                    betAmount: tr.villainStreetBet
                                }

                                // CENTER: Start-of-Street Pot (separate from active bets!) + 5-Card Board + Result
                                Column {
                                    anchors.centerIn: parent
                                    spacing: 12

                                    // Pot Chip Stack Pill (start-of-street pot only, like PokerStars)
                                    Rectangle {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        height: 30
                                        width: potBadgeRow.implicitWidth + 28
                                        radius: 15
                                        color: "#D90B1411"
                                        border.color: "#2E6A54"
                                        border.width: 1
                                        Row {
                                            id: potBadgeRow
                                            anchors.centerIn: parent
                                            spacing: 10
                                            Text {
                                                visible: tr.isRedrilling
                                                text: "RE-DRILL"
                                                color: "#F0B93A"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Black
                                            }
                                            Text {
                                                text: tr.streetLabel
                                                color: "#6EE7B7"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Black
                                            }
                                            Rectangle { width: 1; height: 12; color: "#33FFFFFF"; anchors.verticalCenter: parent.verticalCenter }
                                            Text {
                                                text: "POT  " + (tr.streetPot > 0.05 ? tr.streetPot : tr.currentPot).toFixed(1) + " bb"
                                                color: "#FFFFFF"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 14
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }

                                    // 5-Card Board Row (3 Flop + Turn + River slots)
                                    Row {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        spacing: 8
                                        Repeater {
                                            model: 5
                                            PlayingCard {
                                                width: 66; height: 92
                                                emptySlot: index >= tr.boardCards.length
                                                card: index < tr.boardCards.length ? tr.boardCards[index] : ""
                                            }
                                        }
                                    }

                                    // Hand Result Banner on Felt
                                    Rectangle {
                                        visible: tr.handFinished
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        height: 28
                                        width: resTxt.implicitWidth + 24
                                        radius: 14
                                        color: "#E611161E"
                                        border.color: Theme.positive
                                        border.width: 1
                                        Text {
                                            id: resTxt
                                            anchors.centerIn: parent
                                            text: tr.handResultText
                                            color: "#A7F3D0"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                // Hero's prominent action badge + separate bet chip stack (bottom-center of felt)
                                FeltActionCluster {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 34
                                    actionText: tr.heroLastAction
                                    actionColor: tr.heroLastActionColor.length > 0 ? tr.heroLastActionColor : "#2F9E66"
                                    betAmount: tr.heroStreetBet
                                }
                            }
                        }

                        // VILLAIN SEAT POD (Top center overlapping rail)
                        Row {
                            anchors.horizontalCenter: tableRail.horizontalCenter
                            anchors.top: tableRail.top
                            anchors.topMargin: -22
                            spacing: 10

                            DealerButton {
                                visible: !tr.heroIsBtn
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Rectangle {
                                height: 64
                                width: 290
                                radius: 12
                                color: "#191E28"
                                border.color: "#364152"
                                border.width: 1.5

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Column {
                                        spacing: 2
                                        Row {
                                            spacing: 6
                                            Text {
                                                text: "VILLAIN"
                                                color: Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                            Rectangle {
                                                height: 16; width: vpLbl.implicitWidth + 10; radius: 4
                                                color: "#263042"
                                                Text {
                                                    id: vpLbl
                                                    anchors.centerIn: parent
                                                    text: tr.heroIsBtn ? "BB" : "BTN"
                                                    color: "#9FB1FF"
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 9
                                                    font.weight: Font.Bold
                                                }
                                            }
                                        }
                                        Text {
                                            text: tr.villainStack.toFixed(1) + " bb"
                                            color: Theme.textPrimary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 16
                                            font.weight: Font.Bold
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    Row {
                                        spacing: 5
                                        Repeater {
                                            model: tr.revealVillain ? tr.villainCards : ["?", "?"]
                                            PlayingCard {
                                                width: 40; height: 54; radius: 5
                                                faceDown: !tr.revealVillain
                                                card: tr.revealVillain ? modelData : ""
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // HERO SEAT POD + LIVE 0-99 RNG WIDGET (Bottom center overlapping rail)
                        Row {
                            anchors.horizontalCenter: tableRail.horizontalCenter
                            anchors.bottom: tableRail.bottom
                            anchors.bottomMargin: -30
                            spacing: 12

                            DealerButton {
                                visible: tr.heroIsBtn
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Rectangle {
                                height: 84
                                width: tr.heroCards.length > 2 ? 430 : 320
                                radius: 14
                                color: "#191E28"
                                border.color: tr.waitingForHero ? "#5B6EF5" : "#364152"
                                border.width: tr.waitingForHero ? 2 : 1.5

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 14
                                    spacing: 12

                                    Column {
                                        spacing: 3
                                        Row {
                                            spacing: 6
                                            Text {
                                                text: "HERO"
                                                color: "#8EA0FF"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                            Rectangle {
                                                height: 16; width: hpBadge.implicitWidth + 10; radius: 4
                                                color: "#2B3760"
                                                Text {
                                                    id: hpBadge
                                                    anchors.centerIn: parent
                                                    text: tr.heroIsBtn ? "BTN (IP)" : "BB (OOP)"
                                                    color: "#D4DCFF"
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 9
                                                    font.weight: Font.Bold
                                                }
                                            }
                                        }
                                        Text {
                                            text: tr.heroStack.toFixed(1) + " bb"
                                            color: Theme.textPrimary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 17
                                            font.weight: Font.Bold
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    Row {
                                        spacing: 6
                                        Repeater {
                                            model: tr.heroCards
                                            PlayingCard {
                                                width: 54; height: 74; radius: 6
                                                card: modelData
                                            }
                                        }
                                    }
                                }
                            }

                            // LIVE 0-99 SINGLE OR DUAL (L=Pass/Agg, R=Sizing) RNG RANDOMIZER ON TABLE
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: tr.dualRngMode ? 138 : 68
                                height: 68; radius: 12
                                color: rngMa.containsMouse ? "#252D3D" : "#181E29"
                                border.color: tr.waitingForHero ? "#E5A93B" : "#30394A"
                                border.width: 1.5

                                Row {
                                    anchors.centerIn: parent
                                    spacing: tr.dualRngMode ? 10 : 0

                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 0
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: tr.dualRngMode ? "ACT" : "RNG"
                                            color: "#E5A93B"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: (tr.rngValue < 10 ? "0" : "") + tr.rngValue
                                            color: "#FFFFFF"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 24
                                            font.weight: Font.Black
                                        }
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: tr.dualRngMode ? "Pass/Agg" : "[G]"
                                            color: Theme.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 8
                                        }
                                    }

                                    Rectangle {
                                        visible: tr.dualRngMode
                                        width: 1; height: 44
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: "#30394A"
                                    }

                                    Column {
                                        visible: tr.dualRngMode
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 0
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: "SIZE"
                                            color: "#F97316"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: (tr.rngSizeValue < 10 ? "0" : "") + tr.rngSizeValue
                                            color: "#FDBA74"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 24
                                            font.weight: Font.Black
                                        }
                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: "[G]"
                                            color: Theme.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 8
                                        }
                                    }
                                }

                                MouseArea {
                                    id: rngMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { root.forceActiveFocus(); tr.rerollRng() }
                                }
                            }
                        }

                        // Compact Street Action History (top-left corner of stage)
                        Row {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            spacing: 5
                            Repeater {
                                model: tr.actionLog
                                Rectangle {
                                    height: 22
                                    width: aLogTxt.implicitWidth + 12
                                    radius: 4
                                    color: "#CC151A22"
                                    border.color: modelData.color
                                    border.width: 1
                                    Text {
                                        id: aLogTxt
                                        anchors.centerIn: parent
                                        text: modelData.pos + " " + modelData.action
                                        color: "#E8EAF0"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                }
                            }
                        }
                    }

                    // Solving Overlay
                    Rectangle {
                        visible: tr.busy
                        anchors.fill: parent
                        color: "#B80E1117"
                        Rectangle {
                            anchors.centerIn: parent
                            height: 44
                            width: busyLbl.implicitWidth + 36
                            radius: 22
                            color: "#1B212E"
                            border.color: Theme.accent
                            border.width: 1
                            Text {
                                id: busyLbl
                                anchors.centerIn: parent
                                text: tr.busyText
                                color: Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                            }
                        }
                    }
                }

                // =============================================================
                // COLOR-CODED ACTION DOCK (Pio / GTO Wizard Gradient Buttons)
                // =============================================================
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 62
                    radius: Theme.radiusLg
                    color: Theme.bgSurface
                    border.color: Theme.borderSubtle
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 8

                        Item { Layout.fillWidth: true }

                        Repeater {
                            model: tr.waitingForHero ? tr.legalActions : []
                            Rectangle {
                                height: 46
                                width: Math.max(98, actCol.implicitWidth + 28)
                                radius: 8
                                color: actMa.containsMouse ? Qt.lighter(modelData.color, 1.18) : modelData.color
                                border.color: "#44FFFFFF"
                                border.width: 1

                                Row {
                                    id: actCol
                                    anchors.centerIn: parent
                                    spacing: 8
                                    Rectangle {
                                        width: Math.max(22, hkTxt.implicitWidth + 10); height: 20; radius: 4
                                        color: "#40000000"
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text {
                                            id: hkTxt
                                            anchors.centerIn: parent
                                            text: modelData.hotkey
                                            color: "#FFFFFF"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                    }
                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 0
                                        Text {
                                            text: modelData.label
                                            color: "#FFFFFF"
                                            font.family: Theme.fontSans
                                            font.pixelSize: 13
                                            font.weight: Font.Bold
                                        }
                                        Text {
                                            visible: modelData.sublabel.length > 0
                                            text: modelData.sublabel
                                            color: "#E0FFFFFF"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                        }
                                    }
                                }

                                MouseArea {
                                    id: actMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.forceActiveFocus()
                                        tr.takeHeroAction(modelData.index)
                                    }
                                }
                            }
                        }

                        StyledButton {
                            visible: tr.handFinished && !tr.busy && (!tr.autoDeal || tr.isRedrilling)
                            text: "Next Hand (Space)"
                            primary: true
                            implicitWidth: 200
                            implicitHeight: 44
                            onClicked: { root.forceActiveFocus(); tr.startNewHand() }
                        }

                        Text {
                            visible: tr.handFinished && !tr.busy && tr.autoDeal && !tr.isRedrilling
                            text: "Dealing next hand…"
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Item { Layout.fillWidth: true }
                    }
                }

                // =============================================================
                // INSTANT MULTI-COLOR GTO FEEDBACK STRIP
                // =============================================================
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 102
                    radius: Theme.radiusLg
                    color: Theme.bgSurface
                    border.color: tr.hasFeedback ? tr.lastFeedback.gradeColor : Theme.borderSubtle
                    border.width: tr.hasFeedback ? 2 : 1

                    Text {
                        visible: !tr.hasFeedback
                        anchors.centerIn: parent
                        text: "Hotkeys: [Q] Fold · [R / Space] Check/Call & Next Hand · [1–6] Bet/Raise/All-In · [G] RNG · [V] Range · [Z] Undo"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }

                    ColumnLayout {
                        visible: tr.hasFeedback
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Rectangle {
                                Layout.preferredHeight: 26
                                Layout.preferredWidth: grLbl.implicitWidth + 18
                                radius: 6
                                color: tr.hasFeedback ? tr.lastFeedback.gradeColor : "#444"
                                Text {
                                    id: grLbl
                                    anchors.centerIn: parent
                                    text: tr.hasFeedback ? tr.lastFeedback.grade.toUpperCase() : ""
                                    color: "#0B0E14"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    font.weight: Font.Black
                                }
                            }
                            Text {
                                text: tr.hasFeedback ? tr.lastFeedback.street : ""
                                color: Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                font.weight: Font.Bold
                            }
                            MiniCardRow {
                                visible: tr.hasFeedback
                                cardsText: tr.hasFeedback ? tr.lastFeedback.hand : ""
                                cardW: 25; cardH: 20; fontPx: 11; goldBorder: true
                            }
                            Text {
                                visible: tr.hasFeedback && tr.lastFeedback.board !== "Preflop"
                                text: "on"
                                color: Theme.textMuted
                                font.pixelSize: 11
                            }
                            MiniCardRow {
                                visible: tr.hasFeedback && tr.lastFeedback.board !== "Preflop"
                                cardsText: tr.hasFeedback ? tr.lastFeedback.board : ""
                                cardW: 25; cardH: 20; fontPx: 11
                            }
                            Text {
                                text: tr.hasFeedback
                                      ? ("—  " + tr.lastFeedback.chosenLabel + " (" + tr.lastFeedback.chosenPct.toFixed(1) + "%)")
                                      : ""
                                color: Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                            }
                            Item { Layout.fillWidth: true }
                            Rectangle {
                                visible: tr.hasFeedback && tr.lastFeedback.rngTargetLabel !== undefined
                                Layout.preferredHeight: 28
                                Layout.preferredWidth: rngFbTxt.implicitWidth + 22
                                radius: 7
                                color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#166534" : "#9A3412"
                                border.color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#4ADE80" : "#FBBF24"
                                border.width: 2
                                Text {
                                    id: rngFbTxt
                                    anchors.centerIn: parent
                                    text: {
                                        if (!tr.hasFeedback || tr.lastFeedback.rngTargetLabel === undefined) return ""
                                        var rv = String(tr.lastFeedback.rngValue).padStart(2, "0")
                                        if (tr.lastFeedback.rngMatch)
                                            return "✓ RNG " + rv + " MATCH (" + tr.lastFeedback.rngTargetRange + ")"
                                        return "✗ RNG " + rv + " MISS → " + tr.lastFeedback.rngTargetLabel + " (" + tr.lastFeedback.rngTargetRange + ")"
                                    }
                                    color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#ECFDF5" : "#FEF3C7"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    font.weight: Font.Black
                                }
                            }
                            Text {
                                visible: tr.hasFeedback && tr.lastFeedback.evLossBb >= 0
                                text: tr.hasFeedback && tr.lastFeedback.evLossBb >= 0
                                      ? ("EV Loss: −" + tr.lastFeedback.evLossBb.toFixed(2) + " bb")
                                      : ""
                                color: Theme.warning
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.Bold
                            }

                            Rectangle {
                                visible: tr.hasFeedback && tr.decisionHistory.length > 0
                                Layout.preferredHeight: 24
                                Layout.preferredWidth: undoLbl.implicitWidth + 16
                                radius: 5
                                color: undoMa.containsMouse ? "#52252C" : Theme.bgElevated
                                border.color: "#E55365"
                                border.width: 1
                                Text {
                                    id: undoLbl
                                    anchors.centerIn: parent
                                    text: "Undo [Z]"
                                    color: "#FCA5A5"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    id: undoMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { root.forceActiveFocus(); tr.undoDecision(0) }
                                }
                            }

                            Rectangle {
                                visible: tr.hasFeedback && !!tr.lastFeedback.rangeCells
                                Layout.preferredHeight: 24
                                Layout.preferredWidth: vrLbl.implicitWidth + 16
                                radius: 5
                                color: vrMa.containsMouse ? Theme.accentHover : Theme.bgElevated
                                border.color: Theme.accent
                                border.width: 1
                                Text {
                                    id: vrLbl
                                    anchors.centerIn: parent
                                    text: "View Range [V]"
                                    color: "#FFFFFF"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    id: vrMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.openRangeInspector(tr.lastFeedback)
                                }
                            }

                            Rectangle {
                                visible: tr.hasFeedback && tr.decisionHistory.length > 0 && (tr.lastFeedback.street !== "PREFLOP" || tr.trainerMode === 2 || tr.trainerMode === 3)
                                Layout.preferredHeight: 24
                                Layout.preferredWidth: etLbl.implicitWidth + 16
                                radius: 5
                                color: etMa.containsMouse ? "#1D4D63" : "#122C3A"
                                border.color: "#38BDF8"
                                border.width: 1
                                Text {
                                    id: etLbl
                                    anchors.centerIn: parent
                                    text: "Explore Tree"
                                    color: "#7DD3FC"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    id: etMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.openSimExplorerFromDecision(0)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Item {
                                Layout.preferredWidth: 260
                                height: 24
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width
                                    height: 16
                                    radius: 4
                                    color: Theme.bgCanvas
                                    clip: true
                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: tr.hasFeedback ? tr.lastFeedback.breakdown : []
                                            Rectangle {
                                                height: parent.height
                                                width: parent.width * (modelData.pct / 100.0)
                                                color: modelData.color
                                            }
                                        }
                                    }
                                }
                                Rectangle {
                                    visible: tr.hasFeedback && tr.lastFeedback.rngValue !== undefined
                                    width: 4
                                    height: 24
                                    radius: 1.5
                                    color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#4ADE80" : "#FACC15"
                                    border.color: "#090B10"
                                    border.width: 1
                                    x: tr.hasFeedback && tr.lastFeedback.rngValue !== undefined
                                       ? Math.max(0, Math.min(parent.width - 4,
                                              parent.width * ((tr.lastFeedback.rngValue + 0.5) / 100.0) - 2))
                                       : 0
                                }
                                Rectangle {
                                    visible: tr.hasFeedback && tr.lastFeedback.rngValue !== undefined
                                    height: 14
                                    width: 22
                                    radius: 3
                                    color: "#0B0E14"
                                    border.color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#4ADE80" : "#FACC15"
                                    border.width: 1
                                    y: -8
                                    x: tr.hasFeedback && tr.lastFeedback.rngValue !== undefined
                                       ? Math.max(0, Math.min(parent.width - 22,
                                              parent.width * ((tr.lastFeedback.rngValue + 0.5) / 100.0) - 11))
                                       : 0
                                    Text {
                                        anchors.centerIn: parent
                                        text: (tr.hasFeedback && tr.lastFeedback.rngValue !== undefined)
                                              ? String(tr.lastFeedback.rngValue).padStart(2, "0") : ""
                                        color: (tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#4ADE80" : "#FDE047"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 9
                                        font.weight: Font.Black
                                    }
                                }
                            }
                            Row {
                                spacing: 6
                                Repeater {
                                    model: tr.hasFeedback ? tr.lastFeedback.breakdown : []
                                    Rectangle {
                                        property bool isTarget: !!modelData.isRngTarget
                                        property bool hasFreq: modelData.pct >= 0.5
                                        height: 32
                                        width: optCol.implicitWidth + 16
                                        radius: 6
                                        color: isTarget
                                               ? ((tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#164A31" : "#4A2511")
                                               : (modelData.chosen ? "#232B3A" : Theme.bgElevated)
                                        border.color: isTarget
                                                      ? ((tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#4ADE80" : "#FBBF24")
                                                      : (modelData.chosen ? Theme.textSecondary : Theme.borderSubtle)
                                        border.width: isTarget ? 1.5 : 1
                                        opacity: hasFreq || modelData.chosen ? 1.0 : 0.45

                                        Row {
                                            id: optCol
                                            anchors.centerIn: parent
                                            spacing: 6
                                            Rectangle {
                                                width: 4; height: 20; radius: 2
                                                anchors.verticalCenter: parent.verticalCenter
                                                color: modelData.color
                                            }
                                            Column {
                                                spacing: 0
                                                Row {
                                                    spacing: 5
                                                    Text {
                                                        text: modelData.label
                                                        color: Theme.textPrimary
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 10
                                                        font.weight: (isTarget || modelData.chosen) ? Font.Black : Font.DemiBold
                                                    }
                                                    Text {
                                                        text: modelData.pct.toFixed(0) + "%"
                                                        color: hasFreq ? Theme.textPrimary : Theme.textMuted
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 10
                                                        font.weight: Font.Bold
                                                    }
                                                }
                                                Text {
                                                    text: hasFreq ? ("RNG " + modelData.rngRange) : "RNG —"
                                                    color: isTarget
                                                           ? ((tr.hasFeedback && tr.lastFeedback.rngMatch) ? "#6EE7B7" : "#FDE68A")
                                                           : Theme.textMuted
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 9
                                                    font.weight: isTarget ? Font.Bold : Font.Normal
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }

            // =================================================================
            // RIGHT PANEL: Session Scoreboard + Decision Log
            // =================================================================
            Rectangle {
                id: rightSidebar
                property bool nodeEvExpanded: false
                property bool mistakesOnlyLog: false
                Layout.preferredWidth: 356
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: tr.showLifetimeStats ? "Lifetime Stats" : "Session Stats"
                            color: Theme.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            height: 20; width: lsLbl.implicitWidth + 12; radius: 4
                            color: Theme.bgCanvas
                            border.color: tr.showLifetimeStats ? Theme.accent : Theme.borderSubtle
                            border.width: 1
                            Text {
                                id: lsLbl
                                anchors.centerIn: parent
                                text: tr.showLifetimeStats ? "Lifetime" : "Session"
                                color: tr.showLifetimeStats ? "#93C5FD" : Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: tr.showLifetimeStats = !tr.showLifetimeStats
                            }
                        }
                        Text {
                            text: "Reset"
                            color: Theme.textMuted
                            font.pixelSize: 11
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: tr.resetSessionStats()
                            }
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 6
                        rowSpacing: 6
                        Repeater {
                            model: [
                                { k: "ACCURACY", v: tr.decisionsGraded > 0 ? (tr.accuracyPct.toFixed(1) + "%") : "—", c: Theme.positive },
                                { k: "EV LOSS (bb/100)", v: tr.evGradedCount > 0 ? ("−" + tr.sessionEvLossBb100.toFixed(1)) : "—", c: tr.sessionEvLossBb100 > 15 ? Theme.danger : Theme.warning },
                                { k: "HANDS · DEC", v: tr.handsPlayed + " · " + tr.decisionsGraded, c: Theme.textPrimary },
                                { k: "BLUNDERS", v: String(tr.blunderCount), c: tr.blunderCount > 0 ? Theme.danger : Theme.textSecondary }
                            ]
                            Rectangle {
                                Layout.fillWidth: true
                                height: 42
                                radius: Theme.radiusMd
                                color: Theme.bgElevated
                                Column {
                                    anchors.centerIn: parent
                                    spacing: 1
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.k
                                        color: Theme.textMuted
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.v
                                        color: modelData.c
                                        font.family: Theme.fontMono
                                        font.pixelSize: 14
                                        font.weight: Font.Bold
                                    }
                                }
                            }
                        }
                    }

                    // Collapsible Per-Node EV Loss / Leaks Breakdown (minimized by default so Recent Decisions has room!)
                    Rectangle {
                        Layout.fillWidth: true
                        visible: tr.nodeEvStats && tr.nodeEvStats.length > 0
                        Layout.preferredHeight: rightSidebar.nodeEvExpanded ? Math.min(200, nodeEvCol.implicitHeight + 14) : 28
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.color: rightSidebar.nodeEvExpanded ? Theme.accent : Theme.borderSubtle
                        border.width: 1
                        clip: true

                        ColumnLayout {
                            id: nodeEvCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 7
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    text: (rightSidebar.nodeEvExpanded ? "▾ " : "▸ ") + tr.potTypeLabel + " · EV BY NODE (" + tr.nodeEvStats.length + ")"
                                    color: rightSidebar.nodeEvExpanded ? Theme.textPrimary : Theme.textSecondary
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: rightSidebar.nodeEvExpanded ? "Collapse" : "Expand"
                                    color: Theme.accentHover
                                    font.family: Theme.fontMono
                                    font.pixelSize: 9
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: rightSidebar.nodeEvExpanded = !rightSidebar.nodeEvExpanded
                                }
                            }

                            Flickable {
                                visible: rightSidebar.nodeEvExpanded
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.min(156, nodeEvListCol.implicitHeight)
                                contentWidth: width
                                contentHeight: nodeEvListCol.implicitHeight
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                Column {
                                    id: nodeEvListCol
                                    width: parent.width
                                    spacing: 4
                                    Repeater {
                                        model: tr.nodeEvStats
                                        RowLayout {
                                            width: nodeEvListCol.width - 6
                                            spacing: 6
                                            Text {
                                                text: modelData.label
                                                color: Theme.textPrimary
                                                font.pixelSize: 11
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                            Text {
                                                text: modelData.decisions + "d"
                                                color: Theme.textSecondary
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                            }
                                            Text {
                                                text: modelData.evGraded > 0
                                                      ? ("−" + modelData.totalEvLossBb.toFixed(2) + "bb (" + modelData.avgEvLossBb.toFixed(2) + "/d)")
                                                      : (modelData.accPct.toFixed(0) + "% acc")
                                                color: modelData.evGraded > 0
                                                       ? (modelData.avgEvLossBb > 0.25 ? Theme.danger : (modelData.avgEvLossBb > 0.05 ? Theme.warning : Theme.positive))
                                                       : Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Compact 2x3 Analytics & Drill Tools Grid (saves ~140px vertical space for Recent Decisions!)
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 6
                        rowSpacing: 6

                        // 1. Re-Drill Mistakes
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            color: tr.mistakeCount > 0 ? (rdmMa.containsMouse ? "#5B2C22" : "#3E2019") : Theme.bgCanvas
                            border.color: tr.mistakeCount > 0 ? "#D97D54" : Theme.borderSubtle
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "↻ Mistakes (" + tr.mistakeCount + ")"
                                color: tr.mistakeCount > 0 ? "#FBD38D" : Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: rdmMa
                                anchors.fill: parent
                                enabled: tr.mistakeCount > 0
                                hoverEnabled: true
                                cursorShape: tr.mistakeCount > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: { root.forceActiveFocus(); tr.redrillRandomMistake() }
                            }
                        }

                        // 2. Leak Finder [L]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            color: lfBtnMa.containsMouse ? "#253652" : "#1A2538"
                            border.color: "#4BA3E3"
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Leaks [L] · " + tr.lifetimeDecisions
                                color: "#93C5FD"
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: lfBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openLeakFinder()
                            }
                        }

                        // 3. Results Graph [G]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            color: rgBtnMa.containsMouse ? "#1E3A2F" : "#142921"
                            border.color: "#34D399"
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Graph [G] · " + tr.lifetimeRealHands + "h"
                                color: "#6EE7B7"
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: rgBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openResultsGraph()
                            }
                        }

                        // 4. Player HUD Stats [H]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            color: hudBtnMa.containsMouse ? "#38294A" : "#241B30"
                            border.color: "#A78BFA"
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "HUD Stats [H]"
                                color: "#DDD6FE"
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: hudBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openHudStats()
                            }
                        }

                        // 5. Review Previous Hand [P]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            property bool hasRev: tr.handReviews && tr.handReviews.length > 0
                            property bool hadShift: hasRev && !!tr.handReviews[0].hadExploitShift
                            color: !hasRev ? Theme.bgCanvas : (revBtnMa.containsMouse ? "#4A232B" : (hadShift ? "#3A1820" : "#261B1E"))
                            border.color: !hasRev ? Theme.borderSubtle : (hadShift ? "#F43F5E" : "#FB7185")
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: parent.hasRev ? (parent.hadShift ? "Prev [P] · SHIFT!" : "Prev Hand [P]") : "Prev Hand [P]"
                                color: parent.hasRev ? "#FDA4AF" : Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: revBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: parent.hasRev
                                cursorShape: parent.hasRev ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: root.openHandReview(0)
                            }
                        }

                        // 6. Tree & Range Explorer [E]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 28
                            radius: Theme.radiusMd
                            color: expTreeMa.containsMouse ? "#1D3B4A" : "#122632"
                            border.color: "#38BDF8"
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: root.isPlo4Active() ? "PLO4 Explorer [E]" : "NLHE Explorer [E]"
                                color: "#7DD3FC"
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: expTreeMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openSimExplorer(false)
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: "Recent Decisions (" + (tr.decisionHistory ? tr.decisionHistory.length : 0) + ")"
                            color: Theme.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            height: 20; width: mOnlyLbl.implicitWidth + 12; radius: 4
                            color: rightSidebar.mistakesOnlyLog ? "#3E2019" : Theme.bgCanvas
                            border.color: rightSidebar.mistakesOnlyLog ? "#D97D54" : Theme.borderSubtle
                            border.width: 1
                            Text {
                                id: mOnlyLbl
                                anchors.centerIn: parent
                                text: rightSidebar.mistakesOnlyLog ? "Mistakes Only" : "All"
                                color: rightSidebar.mistakesOnlyLog ? "#FBD38D" : Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: rightSidebar.mistakesOnlyLog = !rightSidebar.mistakesOnlyLog
                            }
                        }
                        Text {
                            visible: recentDecList.contentY > 40
                            text: "↑ Top"
                            color: Theme.accentHover
                            font.family: Theme.fontMono
                            font.pixelSize: 9
                            font.weight: Font.Bold
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: recentDecList.positionViewAtBeginning()
                            }
                        }
                    }

                    ListView {
                        id: recentDecList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 6
                        boundsBehavior: Flickable.StopAtBounds
                        flickDeceleration: 3000
                        maximumFlickVelocity: 2500
                        model: tr.decisionHistory
                        ScrollBar.vertical: ScrollBar {
                            id: recentDecScroll
                            policy: ScrollBar.AsNeeded
                            interactive: true
                            width: 10
                            contentItem: Rectangle {
                                implicitWidth: 6
                                radius: 3
                                color: recentDecScroll.pressed ? Theme.accent : (recentDecScroll.hovered ? "#64748B" : "#475569")
                            }
                            background: Rectangle {
                                implicitWidth: 8
                                radius: 4
                                color: "#111622"
                            }
                        }

                        delegate: Rectangle {
                            id: decRow
                            property var decData: modelData
                            property bool filteredOut: rightSidebar.mistakesOnlyLog && !modelData.isMistake
                            visible: !filteredOut
                            width: ListView.view.width - 12
                            height: filteredOut ? 0 : 56
                            radius: Theme.radiusMd
                            color: decMa.containsMouse ? Theme.bgHover : Theme.bgElevated
                            border.color: decMa.containsMouse ? Theme.accent : Theme.borderSubtle
                            border.width: 1

                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 3
                                radius: 2
                                color: modelData.gradeColor
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 8
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                spacing: 2

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    MiniCardRow {
                                        cardsText: modelData.hand || ""
                                        cardW: 21; cardH: 16; fontPx: 9; goldBorder: true
                                    }
                                    Text {
                                        text: modelData.street
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                    MiniCardRow {
                                        visible: modelData.board && modelData.board !== "Preflop"
                                        cardsText: modelData.board || ""
                                        cardW: 21; cardH: 16; fontPx: 9
                                    }
                                    Item { Layout.fillWidth: true }
                                    Rectangle {
                                        visible: modelData.rngTargetLabel !== undefined
                                        Layout.preferredHeight: 16
                                        Layout.preferredWidth: rMiniTxt.implicitWidth + 10
                                        radius: 3
                                        color: modelData.rngMatch ? "#166534" : "#9A3412"
                                        border.color: modelData.rngMatch ? "#4ADE80" : "#FBBF24"
                                        border.width: 1
                                        Text {
                                            id: rMiniTxt
                                            anchors.centerIn: parent
                                            text: (modelData.rngValue !== undefined ? String(modelData.rngValue).padStart(2, "0") : "--")
                                                  + (modelData.rngMatch ? " ✓" : " ✗")
                                            color: modelData.rngMatch ? "#ECFDF5" : "#FEF3C7"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Black
                                        }
                                    }
                                    Text {
                                        visible: modelData.evLossBb >= 0.005
                                        text: "−" + modelData.evLossBb.toFixed(2) + "bb"
                                        color: Theme.warning
                                        font.family: Theme.fontMono
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        text: decMa.containsMouse ? "13×13" : modelData.grade
                                        color: decMa.containsMouse ? Theme.accentHover : modelData.gradeColor
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                    Rectangle {
                                        width: 20; height: 18; radius: 4
                                        color: rpBtnMa.containsMouse ? "#5B2C22" : (modelData.isMistake ? "#3E2019" : "#222936")
                                        border.color: modelData.isMistake ? "#D97D54" : Theme.borderSubtle
                                        border.width: 1
                                        z: 5
                                        Text {
                                            anchors.centerIn: parent
                                            text: "↻"
                                            color: modelData.isMistake ? "#FBD38D" : Theme.textSecondary
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            id: rpBtnMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                root.forceActiveFocus()
                                                tr.redrillDecision(index)
                                            }
                                        }
                                    }
                                    Rectangle {
                                        visible: decRow.decData && decRow.decData.street !== "PREFLOP"
                                        width: 34; height: 18; radius: 4
                                        color: treeBtnMa.containsMouse ? "#1D4D63" : "#142632"
                                        border.color: "#38BDF8"
                                        border.width: 1
                                        z: 5
                                        Text {
                                            anchors.centerIn: parent
                                            text: "Tree"
                                            color: "#7DD3FC"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            id: treeBtnMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                root.openSimExplorerFromDecision(index)
                                            }
                                        }
                                    }
                                    Rectangle {
                                        width: 18; height: 18; radius: 4
                                        color: delBtnMa.containsMouse ? "#52252C" : "#222936"
                                        border.color: delBtnMa.containsMouse ? "#E55365" : Theme.borderSubtle
                                        border.width: 1
                                        z: 5
                                        Text {
                                            anchors.centerIn: parent
                                            text: "✕"
                                            color: delBtnMa.containsMouse ? "#FCA5A5" : Theme.textMuted
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            id: delBtnMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                root.forceActiveFocus()
                                                tr.undoDecision(index)
                                            }
                                        }
                                    }
                                }

                                Text {
                                    text: "Chose " + modelData.chosenLabel + " (" + modelData.chosenPct.toFixed(0)
                                          + "%) · Best: " + modelData.bestLabel + " (" + modelData.bestPct.toFixed(0) + "%)"
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            MouseArea {
                                id: decMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openRangeInspector(decRow.decData, index)
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // INTERACTIVE 13x13 FULL-RANGE INSPECTOR MODAL OVERLAY
    // =========================================================================
    Rectangle {
        visible: !!root.inspectedDecision
        anchors.fill: parent
        color: "#CC090B10"
        z: 50

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRangeInspector()
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 40, 1060)
            height: Math.min(parent.height - 36, 760)
            radius: 14
            color: Theme.bgSurface
            border.color: "#3A4458"
            border.width: 1.5

            // Absorb clicks inside modal so backdrop doesn't close it
            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                // Modal Header with Full 4-Color Board + Hero Hand
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Column {
                        spacing: 4
                        Row {
                            spacing: 10
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.inspectedDecision
                                      ? (root.inspectedDecision.street + " Full Range · " + root.inspectedDecision.heroPos)
                                      : ""
                                color: Theme.textPrimary
                                font.pixelSize: 15
                                font.weight: Font.Bold
                            }
                            MiniCardRow {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: !!root.inspectedDecision && root.inspectedDecision.board !== "Preflop"
                                cardsText: root.inspectedDecision ? root.inspectedDecision.board : ""
                                cardW: 30; cardH: 24; fontPx: 12
                            }
                        }
                        Row {
                            spacing: 8
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Your Hand:"
                                color: Theme.textMuted
                                font.pixelSize: 11
                            }
                            MiniCardRow {
                                anchors.verticalCenter: parent.verticalCenter
                                cardsText: root.inspectedDecision ? root.inspectedDecision.hand : ""
                                cardW: 26; cardH: 20; fontPx: 11; goldBorder: true
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.inspectedDecision
                                      ? ("· Chose " + root.inspectedDecision.chosenLabel + " (" + root.inspectedDecision.chosenPct.toFixed(1) + "%)")
                                      : ""
                                color: "#F0B93A"
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    StyledButton {
                        text: "Close [Esc]"
                        implicitWidth: 96
                        implicitHeight: 30
                        onClicked: root.closeRangeInspector()
                    }
                }

                // Overall Range Action Summary Pills
                Row {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: root.inspectedDecision ? root.inspectedDecision.rangeSummary : []
                        Rectangle {
                            height: 28
                            width: rsRow.implicitWidth + 18
                            radius: 6
                            color: Theme.bgElevated
                            border.color: modelData.color
                            border.width: 1.5
                            Row {
                                id: rsRow
                                anchors.centerIn: parent
                                spacing: 6
                                Rectangle {
                                    width: 9; height: 9; radius: 2
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: modelData.color
                                }
                                Text {
                                    text: modelData.label + " " + modelData.pct.toFixed(1) + "%"
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }

                // 13x13 Strategy Matrix (LEFT) + Per-Suit Combo Breakdown Panel (RIGHT)
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 14

                    Item {
                        id: inspMatrixBox
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        property real gSize: Math.min(width, height)
                        property real cGap: 2
                        property real cSize: Math.max(20, Math.floor((gSize - 12 * cGap) / 13))

                        Grid {
                            anchors.centerIn: parent
                            columns: 13
                            spacing: inspMatrixBox.cGap

                            Repeater {
                                model: root.inspectedDecision ? root.inspectedDecision.rangeCells : []

                                Rectangle {
                                    id: icell
                                    property var cd: modelData
                                    property bool isLocked: !!root.lockedRangeCell && root.lockedRangeCell.hand === cd.hand
                                    width: inspMatrixBox.cSize
                                    height: inspMatrixBox.cSize
                                    radius: 3
                                    color: "#1A202B"
                                    clip: true
                                    border.width: isLocked ? 2 : (cd.isHero ? 2 : (icMa.containsMouse ? 1.5 : 0))
                                    border.color: isLocked ? "#38BDF8" : (cd.isHero ? "#F0B93A" : "#FFFFFF")

                                    Item {
                                        visible: cd.reach >= 0.005
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: Math.max(2, Math.round(parent.height * cd.reach))

                                        Row {
                                            anchors.fill: parent
                                            Repeater {
                                                model: cd.probs
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * (modelData / 100.0)
                                                    color: icell.cd.colors[index]
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: cd.hand
                                        color: cd.reach >= 0.03 ? "#FFFFFF" : "#556075"
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(9, Math.min(12, Math.floor(inspMatrixBox.cSize * 0.30)))
                                        font.weight: Font.Bold
                                    }

                                    MouseArea {
                                        id: icMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onEntered: root.hoveredRangeCell = cd
                                        onClicked: {
                                            if (root.lockedRangeCell && root.lockedRangeCell.hand === cd.hand) {
                                                root.lockedRangeCell = null
                                            } else {
                                                root.lockedRangeCell = cd
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Per-Suit Combo Breakdown Panel (GTO Wizard style)
                    Rectangle {
                        Layout.preferredWidth: 340
                        Layout.fillHeight: true
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.color: root.lockedRangeCell ? "#38BDF8" : Theme.borderDefault
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                visible: !!root.inspectedDecision && root.inspectedDecision.board !== "Preflop"
                                spacing: 6
                                Text {
                                    text: "BOARD"
                                    color: Theme.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 9
                                    font.weight: Font.Bold
                                }
                                MiniCardRow {
                                    cardsText: root.inspectedDecision ? root.inspectedDecision.board : ""
                                    cardW: 24; cardH: 19; fontPx: 10
                                }
                                Item { Layout.fillWidth: true }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: root.activeRangeCell ? root.activeRangeCell.hand : "—"
                                    color: (root.activeRangeCell && root.activeRangeCell.isHero) ? "#F0B93A" : Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 16
                                    font.weight: Font.Black
                                }
                                Text {
                                    text: root.activeRangeCell
                                          ? (root.activeRangeCell.combos.toFixed(2) + " combos")
                                          : "Hover or click cell"
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                                Item { Layout.fillWidth: true }
                                Rectangle {
                                    visible: !!root.lockedRangeCell
                                    height: 20; width: lockTxt.implicitWidth + 12; radius: 4
                                    color: "#1B3A4B"; border.color: "#38BDF8"; border.width: 1
                                    Text {
                                        id: lockTxt
                                        anchors.centerIn: parent
                                        text: "LOCKED ✕"
                                        color: "#7DD3FC"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.lockedRangeCell = null
                                    }
                                }
                            }

                            // Aggregate class strategy summary
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                Repeater {
                                    model: root.activeRangeCell ? root.activeRangeCell.probs : []
                                    Row {
                                        visible: modelData >= 0.5
                                        spacing: 4
                                        Rectangle {
                                            width: 8; height: 8; radius: 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: root.activeRangeCell ? root.activeRangeCell.colors[index] : "#888"
                                        }
                                        Text {
                                            text: (root.activeRangeCell ? root.activeRangeCell.labels[index] : "") + " " + modelData.toFixed(0) + "%"
                                            color: Theme.textPrimary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSubtle }

                            Text {
                                text: "BY SUIT COMBO  (hover or click cell to lock)"
                                color: Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }

                            ListView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 6
                                model: (root.activeRangeCell && root.activeRangeCell.suitCombos)
                                       ? root.activeRangeCell.suitCombos : []
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                delegate: Rectangle {
                                    width: ListView.view.width
                                    height: 44
                                    radius: 6
                                    color: modelData.isHero ? "#242A1E" : Theme.bgCanvas
                                    border.color: modelData.isHero ? "#F0B93A" : Theme.borderSubtle
                                    border.width: modelData.isHero ? 1.5 : 1

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        anchors.topMargin: 4
                                        anchors.bottomMargin: 4
                                        spacing: 4

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6

                                            Row {
                                                spacing: 3
                                                Repeater {
                                                    model: [modelData.c0, modelData.c1]
                                                    Rectangle {
                                                        width: 24; height: 18; radius: 3
                                                        color: "#F5F7FA"
                                                        Text {
                                                            anchors.centerIn: parent
                                                            text: modelData.charAt(0) + root.suitGlyph(modelData)
                                                            color: root.cardSuitColor(modelData)
                                                            font.family: Theme.fontMono
                                                            font.pixelSize: 11
                                                            font.weight: Font.Black
                                                        }
                                                    }
                                                }
                                            }

                                            Row {
                                                spacing: 6
                                                Repeater {
                                                    model: modelData.probs
                                                    Text {
                                                        visible: modelData >= 1.0
                                                        text: (root.activeRangeCell ? root.activeRangeCell.labels[index] : "") + " " + modelData.toFixed(0) + "%"
                                                        color: root.activeRangeCell ? root.activeRangeCell.colors[index] : "#888"
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 10
                                                        font.weight: Font.Bold
                                                    }
                                                }
                                            }

                                            Item { Layout.fillWidth: true }

                                            Text {
                                                text: (modelData.reach * 100).toFixed(0) + "%"
                                                color: Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 9
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 6
                                            radius: 3
                                            color: "#151A22"
                                            clip: true
                                            Row {
                                                anchors.fill: parent
                                                Repeater {
                                                    model: modelData.probs
                                                    Rectangle {
                                                        height: parent.height
                                                        width: parent.width * (modelData / 100.0)
                                                        color: root.activeRangeCell ? root.activeRangeCell.colors[index] : "#888"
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
    }

    // =========================================================================
    // STATISTICAL LEAK FINDER MODAL (SQLite Multi-Player Analytics)
    // =========================================================================
    Rectangle {
        visible: root.leakFinderOpen
        anchors.fill: parent
        color: "#CC090B10"
        z: 55

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeLeakFinder()
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 960)
            height: Math.min(parent.height - 36, 740)
            radius: 14
            color: Theme.bgSurface
            border.color: "#3A4458"
            border.width: 1.5

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 14

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Column {
                        spacing: 3
                        Text {
                            text: "Leak Finder · Hero"
                            color: Theme.textPrimary
                            font.pixelSize: 18
                            font.weight: Font.Bold
                        }
                        Text {
                            text: "Your actual frequencies vs exact GTO on the same hands & boards · ranked by EV burned"
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }
                    }
                    Item { Layout.fillWidth: true }

                    // Pot Type Filter Pills
                    Row {
                        spacing: 6
                        Repeater {
                            model: [
                                { id: -1, label: "All Pots" },
                                { id: 0, label: "3BP" },
                                { id: 4, label: "3BP 200bb" },
                                { id: 1, label: "SRP" },
                                { id: 2, label: "4BP" }
                            ]
                            Rectangle {
                                height: 28
                                width: lfFLbl.implicitWidth + 18
                                radius: 14
                                color: root.leakPotFilter === modelData.id ? Theme.accent : Theme.bgElevated
                                border.color: root.leakPotFilter === modelData.id ? Theme.accentHover : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: lfFLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: root.leakPotFilter === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.leakPotFilter = modelData.id
                                        tr.refreshLeakReport(modelData.id)
                                    }
                                }
                            }
                        }
                    }

                    StyledButton {
                        text: "Close [Esc]"
                        implicitWidth: 96
                        implicitHeight: 30
                        onClicked: root.closeLeakFinder()
                    }
                }

                // Summary KPI Strip
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Repeater {
                        model: [
                            { k: "DECISIONS", v: String(tr.leakReport.totalDecisions || 0), c: Theme.textPrimary },
                            { k: "ACCURACY", v: ((tr.leakReport.accuracyPct || 0).toFixed(1)) + "%", c: Theme.positive },
                            { k: "TOTAL EV BURNED", v: "−" + ((tr.leakReport.totalEvLossBb || 0).toFixed(2)) + " bb", c: Theme.warning },
                            { k: "AVG EV LOSS / DEC", v: "−" + ((tr.leakReport.avgEvLossPerDec || 0).toFixed(3)) + " bb", c: Theme.textPrimary }
                        ]
                        Rectangle {
                            Layout.fillWidth: true
                            height: 50
                            radius: Theme.radiusMd
                            color: Theme.bgElevated
                            border.color: Theme.borderSubtle
                            border.width: 1
                            Column {
                                anchors.centerIn: parent
                                spacing: 2
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.k
                                    color: Theme.textMuted
                                    font.pixelSize: 9
                                    font.weight: Font.Bold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.v
                                    color: modelData.c
                                    font.family: Theme.fontMono
                                    font.pixelSize: 15
                                    font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }

                // Empty State
                Item {
                    visible: !tr.leakReport.items || tr.leakReport.items.length === 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Column {
                        anchors.centerIn: parent
                        spacing: 8
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Not enough stored decisions yet"
                            color: Theme.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.Bold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Play at least 3 decisions in a spot and they will automatically be analyzed here."
                            color: Theme.textSecondary
                            font.pixelSize: 12
                        }
                    }
                }

                // Ranked Leak Cards List
                ListView {
                    visible: !!tr.leakReport.items && tr.leakReport.items.length > 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: tr.leakReport.items || []
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        property bool isBalanced: modelData.diagnosis === "Balanced"
                        width: ListView.view.width - 6
                        height: 78
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.color: isBalanced ? Theme.borderSubtle : Qt.alpha(modelData.severityColor, 0.45)
                        border.width: 1

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 4
                            radius: 2
                            color: modelData.severityColor
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 14
                            spacing: 16

                            // Left: Spot Title + Diagnosis Pill + Sample/Confidence
                            Column {
                                Layout.preferredWidth: 250
                                spacing: 5
                                Text {
                                    text: modelData.title
                                    color: Theme.textPrimary
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                }
                                Row {
                                    spacing: 8
                                    Rectangle {
                                        height: 20; width: diagTxt.implicitWidth + 14; radius: 5
                                        color: modelData.severityColor
                                        Text {
                                            id: diagTxt
                                            anchors.centerIn: parent
                                            text: modelData.diagnosis
                                            color: "#0E1117"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Black
                                        }
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.confidence + " · N=" + modelData.sampleN
                                              + " · z=" + (modelData.zScore >= 0 ? "+" : "") + modelData.zScore.toFixed(1)
                                        color: Theme.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                }
                            }

                            // Middle: Visual Hero vs GTO Frequency Bar + EV Burned
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 5

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: modelData.metricLabel + ":  You " + modelData.heroPct.toFixed(1) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        text: "vs GTO " + modelData.gtoPct.toFixed(1) + "%  ("
                                              + (modelData.diffPct >= 0 ? "+" : "") + modelData.diffPct.toFixed(1) + "%)"
                                        color: Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: "−" + modelData.totalEvLossBb.toFixed(2) + " bb"
                                              + "  (−" + modelData.avgEvLossBb.toFixed(2) + "/dec)"
                                        color: modelData.totalEvLossBb >= 3.0 ? Theme.warning : Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                }

                                // 0-100% Track with Hero Fill + White GTO Target Marker
                                Item {
                                    Layout.fillWidth: true
                                    height: 12
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width
                                        height: 7
                                        radius: 3.5
                                        color: "#151A22"
                                        clip: true
                                        Rectangle {
                                            height: parent.height
                                            width: parent.width * Math.min(1.0, Math.max(0.0, modelData.heroPct / 100.0))
                                            radius: 3.5
                                            color: modelData.severityColor
                                        }
                                    }
                                    // Crisp white GTO marker tick
                                    Rectangle {
                                        width: 2.5
                                        height: 12
                                        radius: 1
                                        color: "#FFFFFF"
                                        x: Math.max(0, Math.min(parent.width - 2.5,
                                               parent.width * (modelData.gtoPct / 100.0) - 1.25))
                                    }
                                }
                            }

                            // Right: Drill Action Button (Primary on leaks, subtle on balanced)
                            StyledButton {
                                text: "Drill Spot →"
                                primary: !isBalanced
                                implicitWidth: 102
                                implicitHeight: 30
                                onClicked: {
                                    root.closeLeakFinder()
                                    tr.drillLeakSpot(modelData.drillSpot, modelData.targetPotType)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // RESULTS GRAPH MODAL OVERLAY (Blue / Red / All-in EV / Net vs GTO)
    // =========================================================================
    Rectangle {
        visible: root.resultsGraphOpen
        anchors.fill: parent
        color: "#CC090D14"
        z: 105

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeResultsGraph()
        }

        Rectangle {
            width: Math.min(parent.width - 80, 1080)
            height: Math.min(parent.height - 60, 720)
            anchors.centerIn: parent
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderDefault
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Text {
                        text: "Lifetime Results · Blue / Red / EV / Net vs GTO"
                        color: Theme.textPrimary
                        font.pixelSize: 17
                        font.weight: Font.Bold
                    }
                    Item { Layout.fillWidth: true }

                    Row {
                        spacing: 6
                        Repeater {
                            model: [
                                { id: 2, label: "PLO4 Real 100bb" },
                                { id: 1, label: "NLHE Real 100bb" },
                                { id: -1, label: "All Modes" }
                            ]
                            Rectangle {
                                height: 28
                                width: rmLbl.implicitWidth + 18
                                radius: 14
                                color: root.resultsModeFilter === modelData.id ? Theme.accent : Theme.bgElevated
                                border.color: root.resultsModeFilter === modelData.id ? Theme.accentHover : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: rmLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: root.resultsModeFilter === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.resultsModeFilter = modelData.id
                                        tr.refreshResultsReport(modelData.id)
                                        resultsCanvas.requestPaint()
                                    }
                                }
                            }
                        }
                    }

                    StyledButton {
                        text: "Close [Esc]"
                        implicitWidth: 96
                        implicitHeight: 28
                        onClicked: root.closeResultsGraph()
                    }
                }

                // KPI Strip
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: {
                            var r = tr.resultsReport || {}
                            var fmt = function(v) {
                                var n = Number(v || 0)
                                return (n >= 0 ? "+" : "") + n.toFixed(1)
                            }
                            return [
                                { k: "HANDS", v: String(r.hands || 0), sub: "WTSD " + Number(r.wtsdPct || 0).toFixed(1) + "% · W$SD " + Number(r.wsdPct || 0).toFixed(1) + "%", c: Theme.textPrimary },
                                { k: "NET WON", v: fmt(r.netBb) + " bb", sub: fmt(r.netBb100) + " bb/100", c: "#22C55E" },
                                { k: "ALL-IN EV", v: fmt(r.evBb) + " bb", sub: fmt(r.evBb100) + " bb/100", c: "#F59E0B" },
                                { k: "BLUE (SD)", v: fmt(r.blueBb) + " bb", sub: fmt(r.blueBb100) + " bb/100", c: "#3B82F6" },
                                { k: "RED (NON-SD)", v: fmt(r.redBb) + " bb", sub: fmt(r.redBb100) + " bb/100", c: "#EF4444" },
                                { k: "GTO EV LOSS", v: "−" + Number(r.gtoLossBb || 0).toFixed(1) + " bb", sub: "−" + Number(r.gtoLossBb100 || 0).toFixed(1) + " bb/100", c: "#C084FC" }
                            ]
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            height: 60
                            radius: Theme.radiusMd
                            color: Theme.bgElevated
                            border.color: Theme.borderSubtle
                            border.width: 1
                            Column {
                                anchors.centerIn: parent
                                spacing: 2
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.k
                                    color: Theme.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 9
                                    font.weight: Font.Bold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.v
                                    color: modelData.c
                                    font.family: Theme.fontMono
                                    font.pixelSize: 15
                                    font.weight: Font.Bold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.sub
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 9
                                }
                            }
                        }
                    }
                }

                // Legend + WWSF
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16
                    Repeater {
                        model: [
                            { lbl: "Net Won (Green)", c: "#22C55E" },
                            { lbl: "All-in EV (Amber)", c: "#F59E0B" },
                            { lbl: "Showdown (Blue)", c: "#3B82F6" },
                            { lbl: "Non-Showdown (Red)", c: "#EF4444" },
                            { lbl: "−GTO EV Loss (Dashed Purple)", c: "#C084FC" }
                        ]
                        Row {
                            spacing: 6
                            Rectangle { width: 14; height: 3; radius: 1; color: modelData.c; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: modelData.lbl; color: Theme.textSecondary; font.pixelSize: 11 }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: "WWSF: " + Number((tr.resultsReport && tr.resultsReport.wwsfPct) || 0).toFixed(1) + "% · True GTO baseline = 0.0 bb/100"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                    }
                }

                // Graph Canvas
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusMd
                    color: "#0B0F17"
                    border.color: Theme.borderSubtle
                    border.width: 1

                    Connections {
                        target: tr
                        function onResultsReportChanged() { resultsCanvas.requestPaint() }
                    }

                    Canvas {
                        id: resultsCanvas
                        anchors.fill: parent
                        anchors.margins: 10
                        onVisibleChanged: if (visible) requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            var w = width
                            var h = height
                            ctx.clearRect(0, 0, w, h)

                            var rep = tr.resultsReport || {}
                            var pts = rep.series || []
                            if (pts.length < 2) {
                                ctx.fillStyle = "#64748B"
                                ctx.font = "13px monospace"
                                ctx.textAlign = "center"
                                ctx.fillText("Play hands in Real Poker 100bb to populate your lifetime Blue / Red / EV / Net graph.", w / 2, h / 2)
                                return
                            }

                            var padL = 62, padR = 18, padT = 16, padB = 28
                            var gw = Math.max(10, w - padL - padR)
                            var gh = Math.max(10, h - padT - padB)

                            var minY = -10.0, maxY = 10.0
                            var maxX = pts[pts.length - 1].h || 1
                            for (var i = 0; i < pts.length; ++i) {
                                var p = pts[i]
                                var vals = [p.net, p.ev, p.blue, p.red, -p.gtoLoss]
                                for (var k = 0; k < vals.length; ++k) {
                                    if (vals[k] < minY) minY = vals[k]
                                    if (vals[k] > maxY) maxY = vals[k]
                                }
                            }
                            var margin = (maxY - minY) * 0.12
                            minY -= margin
                            maxY += margin

                            var xOf = function(hx) { return padL + (hx / maxX) * gw }
                            var yOf = function(val) { return padT + (1.0 - (val - minY) / (maxY - minY)) * gh }

                            // Grid lines
                            ctx.strokeStyle = "#1E293B"
                            ctx.lineWidth = 1
                            ctx.fillStyle = "#64748B"
                            ctx.font = "10px monospace"
                            ctx.textAlign = "right"
                            var ticks = 6
                            for (var t = 0; t <= ticks; ++t) {
                                var v = minY + (maxY - minY) * (t / ticks)
                                var yy = yOf(v)
                                ctx.beginPath()
                                ctx.moveTo(padL, yy)
                                ctx.lineTo(w - padR, yy)
                                ctx.stroke()
                                ctx.fillText((v >= 0 ? "+" : "") + v.toFixed(0) + "bb", padL - 6, yy + 3)
                            }

                            // 0bb True GTO Baseline
                            var y0 = yOf(0)
                            ctx.save()
                            ctx.strokeStyle = "#475569"
                            ctx.lineWidth = 1.5
                            ctx.setLineDash([5, 4])
                            ctx.beginPath()
                            ctx.moveTo(padL, y0)
                            ctx.lineTo(w - padR, y0)
                            ctx.stroke()
                            ctx.restore()

                            // X axis labels
                            ctx.textAlign = "center"
                            ctx.fillStyle = "#64748B"
                            for (var xt = 0; xt <= 4; ++xt) {
                                var hx = Math.round(maxX * xt / 4)
                                ctx.fillText(String(hx), xOf(hx), h - 8)
                            }

                            var drawLine = function(field, color, widthPx, dashed, negate) {
                                ctx.save()
                                ctx.strokeStyle = color
                                ctx.lineWidth = widthPx
                                if (dashed) ctx.setLineDash([6, 4])
                                ctx.beginPath()
                                for (var j = 0; j < pts.length; ++j) {
                                    var px = xOf(pts[j].h)
                                    var py = yOf(negate ? -pts[j][field] : pts[j][field])
                                    if (j === 0) ctx.moveTo(px, py)
                                    else ctx.lineTo(px, py)
                                }
                                ctx.stroke()
                                ctx.restore()
                            }

                            drawLine("gtoLoss", "#C084FC", 1.5, true, true)
                            drawLine("red", "#EF4444", 2.0, false, false)
                            drawLine("blue", "#3B82F6", 2.0, false, false)
                            drawLine("ev", "#F59E0B", 2.2, false, false)
                            drawLine("net", "#22C55E", 2.6, false, false)
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // POKERTRACKER HUD STATS MODAL OVERLAY (Hero vs Villain vs Exact GTO)
    // =========================================================================
    Rectangle {
        visible: root.hudStatsOpen
        anchors.fill: parent
        color: "#CC090D14"
        z: 106

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeHudStats()
        }

        Rectangle {
            width: Math.min(parent.width - 80, 1080)
            height: Math.min(parent.height - 60, 740)
            anchors.centerIn: parent
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderDefault
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Text {
                        text: "PokerTracker HUD · Hero vs Villain (GTO)"
                        color: Theme.textPrimary
                        font.pixelSize: 17
                        font.weight: Font.Bold
                    }
                    Item { Layout.fillWidth: true }
                    StyledButton {
                        text: "Refresh"
                        implicitWidth: 80
                        implicitHeight: 28
                        onClicked: tr.refreshHudStats(root.hudModeFilter)
                    }
                    StyledButton {
                        text: "Close [Esc]"
                        implicitWidth: 96
                        implicitHeight: 28
                        onClicked: root.closeHudStats()
                    }
                }

                // Top player summary cards (Hero vs Villain)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Repeater {
                        model: {
                            var hs = tr.hudStats || {}
                            var hero = hs.hero || {}
                            var vil = hs.villain || {}
                            return [
                                { title: "HERO", p: hero, accent: "#3B82F6" },
                                { title: "VILLAIN (GTO)", p: vil, accent: "#F59E0B" }
                            ]
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            height: 76
                            radius: Theme.radiusMd
                            color: Theme.bgElevated
                            border.color: modelData.accent
                            border.width: 1
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: modelData.title + " · " + (modelData.p.hands || 0) + " hands (" + (modelData.p.decisions || 0) + " decs)"
                                        color: modelData.accent
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: {
                                            var nb = Number(modelData.p.netBb100 || 0)
                                            var eb = Number(modelData.p.evBb100 || 0)
                                            return "Net " + (nb >= 0 ? "+" : "") + nb.toFixed(1) + " · EV " + (eb >= 0 ? "+" : "") + eb.toFixed(1) + " bb/100"
                                        }
                                        color: Number(modelData.p.netBb100 || 0) >= 0 ? "#22C55E" : "#EF4444"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                }
                                Text {
                                    text: {
                                        var p = modelData.p
                                        var mv = function(k) { return (p[k] && p[k].opps > 0) ? Number(p[k].pct).toFixed(1) + "%" : "—" }
                                        return "VPIP " + mv("vpip") + "  ·  PFR " + mv("pfr") + "  ·  3B " + mv("threeBet") +
                                               "  ·  AF " + Number(p.totalAf || 0).toFixed(2) +
                                               "  ·  WTSD " + Number(p.wtsdPct || 0).toFixed(1) + "%" +
                                               "  ·  W$SD " + Number(p.wsdPct || 0).toFixed(1) + "%" +
                                               "  ·  WWSF " + Number(p.wwsfPct || 0).toFixed(1) + "%"
                                    }
                                    color: Theme.textPrimary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                                Text {
                                    text: {
                                        var p = modelData.p
                                        var bb = Number(p.blueBb100 || 0)
                                        var rb = Number(p.redBb100 || 0)
                                        return "Blue (SD): " + (bb >= 0 ? "+" : "") + bb.toFixed(1) + " bb/100   |   Red (Non-SD): " +
                                               (rb >= 0 ? "+" : "") + rb.toFixed(1) + " bb/100"
                                    }
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                }
                            }
                        }
                    }
                }

                // Table header
                Rectangle {
                    Layout.fillWidth: true
                    height: 28
                    radius: Theme.radiusSm
                    color: "#151C28"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        Text { text: "STAT"; Layout.preferredWidth: 220; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { text: "HERO"; Layout.fillWidth: true; color: "#93C5FD"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { text: "EXACT GTO"; Layout.fillWidth: true; color: "#6EE7B7"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { text: "DIFF (HERO-GTO)"; Layout.fillWidth: true; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                        Text { text: "VILLAIN (REALIZED)"; Layout.fillWidth: true; color: "#FCD34D"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                    }
                }

                // Scrollable HUD rows
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: {
                        var hs = tr.hudStats || {}
                        var h = hs.hero || {}
                        var v = hs.villain || {}
                        var rows = [
                            { sec: "PREFLOP" },
                            { lbl: "VPIP", key: "vpip" },
                            { lbl: "PFR", key: "pfr" },
                            { lbl: "BTN Open (RFI)", key: "rfiBtn" },
                            { lbl: "BB 3-Bet vs Open", key: "threeBet" },
                            { lbl: "BTN Fold to 3-Bet", key: "foldTo3Bet" },
                            { lbl: "BTN 4-Bet vs 3-Bet", key: "fourBet" },
                            { lbl: "BB Fold to 4-Bet", key: "foldTo4Bet" },
                            { sec: "FLOP" },
                            { lbl: "Flop C-Bet", key: "cbetF" },
                            { lbl: "Fold to Flop C-Bet", key: "foldCbetF" },
                            { lbl: "Flop Check-Raise (OOP)", key: "xrF" },
                            { lbl: "Flop Raise vs Bet (All)", key: "raiseF" },
                            { lbl: "Flop Donk Bet", key: "donkF" },
                            { lbl: "Flop Agg Freq (AFq)", key: "afqF" },
                            { sec: "TURN" },
                            { lbl: "Turn C-Bet", key: "cbetT" },
                            { lbl: "Fold to Turn C-Bet", key: "foldCbetT" },
                            { lbl: "Turn Check-Raise (OOP)", key: "xrT" },
                            { lbl: "Turn Raise vs Bet (All)", key: "raiseT" },
                            { lbl: "Turn Donk Bet", key: "donkT" },
                            { lbl: "Turn Agg Freq (AFq)", key: "afqT" },
                            { sec: "RIVER" },
                            { lbl: "River C-Bet", key: "cbetR" },
                            { lbl: "Fold to River C-Bet", key: "foldCbetR" },
                            { lbl: "River Check-Raise (OOP)", key: "xrR" },
                            { lbl: "River Raise vs Bet (All)", key: "raiseR" },
                            { lbl: "River Donk Bet", key: "donkR" },
                            { lbl: "River Agg Freq (AFq)", key: "afqR" }
                        ]
                        return rows.map(function(r) {
                            if (r.sec) return { isSec: true, lbl: r.sec }
                            var hm = h[r.key] || { pct: 0, gtoPct: 0, opps: 0 }
                            var vm = v[r.key] || { pct: 0, gtoPct: 0, opps: 0 }
                            return {
                                isSec: false,
                                lbl: r.lbl,
                                hStr: hm.opps > 0 ? (Number(hm.pct).toFixed(1) + "%  (" + hm.opps + ")") : "—",
                                gStr: hm.opps > 0 ? (Number(hm.gtoPct).toFixed(1) + "%") : "—",
                                diff: hm.opps > 0 ? (Number(hm.pct) - Number(hm.gtoPct)) : 0,
                                hasDiff: hm.opps > 0,
                                vStr: vm.opps > 0 ? (Number(vm.pct).toFixed(1) + "%  (" + vm.opps + ")") : "— (new hands)"
                            }
                        })
                    }

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: modelData.isSec ? 24 : 28
                        radius: 4
                        color: modelData.isSec ? "transparent" : (index % 2 === 0 ? "#111722" : "#0D121B")

                        Text {
                            visible: modelData.isSec
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 6
                            text: modelData.lbl || ""
                            color: Theme.accent
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                            font.weight: Font.Bold
                        }

                        RowLayout {
                            visible: !modelData.isSec
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            Text { text: modelData.lbl || ""; Layout.preferredWidth: 220; color: Theme.textPrimary; font.pixelSize: 11 }
                            Text { text: modelData.hStr || ""; Layout.fillWidth: true; color: "#93C5FD"; font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.DemiBold }
                            Text { text: modelData.gStr || ""; Layout.fillWidth: true; color: "#6EE7B7"; font.family: Theme.fontMono; font.pixelSize: 11 }
                            Text {
                                Layout.fillWidth: true
                                text: {
                                    var d = Number(modelData.diff || 0)
                                    return modelData.hasDiff ? ((d >= 0 ? "+" : "") + d.toFixed(1) + "%") : "—"
                                }
                                color: {
                                    var d = Number(modelData.diff || 0)
                                    return !modelData.hasDiff ? Theme.textMuted : (Math.abs(d) >= 8 ? "#EF4444" : (Math.abs(d) >= 4 ? "#F59E0B" : "#22C55E"))
                                }
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                font.weight: Font.Bold
                            }
                            Text { text: modelData.vStr || ""; Layout.fillWidth: true; color: "#FCD34D"; font.family: Theme.fontMono; font.pixelSize: 11 }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // PREVIOUS HAND VISUAL REPLAYER MODAL [P] (GGPoker Felt + Exploit Diff)
    // =========================================================================
    Rectangle {
        id: handReviewOverlay
        visible: root.handReviewOpen
        anchors.fill: parent
        color: "#D8070B12"
        z: 107

        property var rev: (tr.handReviews && root.handReviewIdx < tr.handReviews.length) ? tr.handReviews[root.handReviewIdx] : null
        property var steps: (rev && rev.steps) ? rev.steps : []
        property var curStep: (steps.length > 0 && root.handReviewStep >= 0 && root.handReviewStep < steps.length) ? steps[root.handReviewStep] : null

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeHandReview()
        }

        Rectangle {
            width: Math.min(parent.width - 60, 1020)
            height: Math.min(parent.height - 40, 760)
            anchors.centerIn: parent
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderDefault
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                // Top Bar
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        text: {
                            var r = handReviewOverlay.rev
                            return r ? ("Hand Replayer (#" + (root.handReviewIdx + 1) + "/" + tr.handReviews.length + ")  ·  " + r.resultText) : "Hand Replayer"
                        }
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    StyledButton {
                        text: "◀ Older Hand"
                        implicitWidth: 100
                        implicitHeight: 28
                        enabled: tr.handReviews && (root.handReviewIdx + 1 < tr.handReviews.length)
                        onClicked: root.selectReviewHand(root.handReviewIdx + 1)
                    }
                    StyledButton {
                        text: "Newer Hand ▶"
                        implicitWidth: 104
                        implicitHeight: 28
                        enabled: root.handReviewIdx > 0
                        onClicked: root.selectReviewHand(root.handReviewIdx - 1)
                    }
                    StyledButton {
                        text: "Close [P]"
                        implicitWidth: 84
                        implicitHeight: 28
                        onClicked: root.closeHandReview()
                    }
                }

                // Visual Poker Felt Table (matching main trainer table aesthetics)
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 340

                    // Outer dark rail + inner green felt
                    Rectangle {
                        id: revRail
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 24, 780)
                        height: 268
                        radius: 134
                        color: "#1B222E"
                        border.color: (handReviewOverlay.curStep && handReviewOverlay.curStep.shifted) ? "#F43F5E" : "#303A4A"
                        border.width: (handReviewOverlay.curStep && handReviewOverlay.curStep.shifted) ? 3 : 2

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 12
                            radius: 122
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#154030" }
                                GradientStop { position: 0.5; color: "#103226" }
                                GradientStop { position: 1.0; color: "#0B241B" }
                            }
                            border.color: "#225B45"
                            border.width: 2

                            // Center Pot + 5 Fixed Board Card Slots (never jumps!)
                            Column {
                                anchors.centerIn: parent
                                spacing: 10

                                Row {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 10
                                    Rectangle {
                                        height: 26
                                        width: potPillLbl.implicitWidth + 22
                                        radius: 13
                                        color: "#CC09120F"
                                        border.color: "#2D6A4F"
                                        border.width: 1
                                        Text {
                                            id: potPillLbl
                                            anchors.centerIn: parent
                                            text: {
                                                var s = handReviewOverlay.curStep
                                                var p = s ? Number(s.potAfter || 0) : Number((handReviewOverlay.rev && handReviewOverlay.rev.potBb) || 0)
                                                return (s ? s.street + " · " : "") + "POT " + p.toFixed(1) + " bb"
                                            }
                                            color: "#A7F3D0"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                        }
                                    }
                                    Rectangle {
                                        visible: !!(handReviewOverlay.curStep && handReviewOverlay.curStep.shifted)
                                        height: 26
                                        width: expBadgeLbl.implicitWidth + 18
                                        radius: 13
                                        color: "#F43F5E"
                                        Text {
                                            id: expBadgeLbl
                                            anchors.centerIn: parent
                                            text: "EXPLOIT SHIFT +" + ((handReviewOverlay.curStep && handReviewOverlay.curStep.shiftPct) || 0) + "%"
                                            color: "#FFFFFF"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Row {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 8
                                    Repeater {
                                        model: 5
                                        PlayingCard {
                                            width: 54; height: 74; radius: 6
                                            property var bl: (handReviewOverlay.rev && handReviewOverlay.rev.boardList) ? handReviewOverlay.rev.boardList : []
                                            property int nVis: handReviewOverlay.curStep ? Number(handReviewOverlay.curStep.boardLen || 0) : bl.length
                                            emptySlot: index >= nVis || index >= bl.length
                                            card: (index < nVis && index < bl.length) ? bl[index] : ""
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // VILLAIN SEAT POD (overlapping top rail, matching main table)
                    Row {
                        anchors.horizontalCenter: revRail.horizontalCenter
                        anchors.top: revRail.top
                        anchors.topMargin: -22
                        spacing: 10

                        Rectangle {
                            height: 56
                            width: 148
                            radius: 10
                            anchors.verticalCenter: parent.verticalCenter
                            color: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Villain") ? "#2A2013" : "#141A24"
                            border.color: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Villain") ? "#F59E0B" : "#2D3748"
                            border.width: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Villain") ? 2 : 1
                            Column {
                                anchors.centerIn: parent
                                spacing: 2
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "VILLAIN · " + ((handReviewOverlay.rev && handReviewOverlay.rev.villainPos) || "—")
                                    color: "#FCD34D"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: {
                                        var s = handReviewOverlay.curStep
                                        return s ? (Number(s.villainStack || 0).toFixed(1) + " bb") : "—"
                                    }
                                    color: "#FFFFFF"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                }
                            }
                        }

                        Row {
                            spacing: 5
                            Repeater {
                                model: (handReviewOverlay.rev && handReviewOverlay.rev.villainCardsList) ? handReviewOverlay.rev.villainCardsList : []
                                PlayingCard { width: 46; height: 64; radius: 6; card: modelData }
                            }
                        }

                        Rectangle {
                            visible: !!(handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Villain")
                            anchors.verticalCenter: parent.verticalCenter
                            height: 30
                            width: vActLbl.implicitWidth + 22
                            radius: 15
                            color: (handReviewOverlay.curStep && handReviewOverlay.curStep.color) ? handReviewOverlay.curStep.color : "#334155"
                            Text {
                                id: vActLbl
                                anchors.centerIn: parent
                                text: handReviewOverlay.curStep ? handReviewOverlay.curStep.action : ""
                                color: "#FFFFFF"
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.Bold
                            }
                        }
                    }

                    // HERO SEAT POD (overlapping bottom rail, matching main table)
                    Row {
                        anchors.horizontalCenter: revRail.horizontalCenter
                        anchors.bottom: revRail.bottom
                        anchors.bottomMargin: -22
                        spacing: 10

                        Rectangle {
                            height: 56
                            width: 148
                            radius: 10
                            anchors.verticalCenter: parent.verticalCenter
                            color: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Hero") ? "#15253A" : "#141A24"
                            border.color: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Hero") ? "#3B82F6" : "#2D3748"
                            border.width: (handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Hero") ? 2 : 1
                            Column {
                                anchors.centerIn: parent
                                spacing: 2
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "HERO · " + ((handReviewOverlay.rev && handReviewOverlay.rev.heroPos) || "—")
                                    color: "#93C5FD"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: {
                                        var s = handReviewOverlay.curStep
                                        return s ? (Number(s.heroStack || 0).toFixed(1) + " bb") : "—"
                                    }
                                    color: "#FFFFFF"
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                }
                            }
                        }

                        Row {
                            spacing: 5
                            Repeater {
                                model: (handReviewOverlay.rev && handReviewOverlay.rev.heroCardsList) ? handReviewOverlay.rev.heroCardsList : []
                                PlayingCard { width: 46; height: 64; radius: 6; card: modelData }
                            }
                        }

                        Rectangle {
                            visible: !!(handReviewOverlay.curStep && handReviewOverlay.curStep.actor === "Hero")
                            anchors.verticalCenter: parent.verticalCenter
                            height: 30
                            width: hActLbl.implicitWidth + 22
                            radius: 15
                            color: (handReviewOverlay.curStep && handReviewOverlay.curStep.color) ? handReviewOverlay.curStep.color : "#334155"
                            Text {
                                id: hActLbl
                                anchors.centerIn: parent
                                text: handReviewOverlay.curStep ? handReviewOverlay.curStep.action : ""
                                color: "#FFFFFF"
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.Bold
                            }
                        }
                    }
                }

                // Dedicated Strategy Callout Strip (cleanly below felt, never crowds board)
                Rectangle {
                    Layout.fillWidth: true
                    height: (handReviewOverlay.curStep && handReviewOverlay.curStep.expStr) ? 50 : 34
                    radius: Theme.radiusMd
                    color: (handReviewOverlay.curStep && handReviewOverlay.curStep.shifted) ? "#3B131C" : "#111824"
                    border.color: (handReviewOverlay.curStep && handReviewOverlay.curStep.shifted) ? "#F43F5E" : Theme.borderSubtle
                    border.width: 1
                    Column {
                        anchors.centerIn: parent
                        spacing: 2
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: {
                                var s = handReviewOverlay.curStep
                                if (!s) return ""
                                if (s.gtoStr) return "GTO (" + s.actor + " " + s.street + "): " + s.gtoStr
                                return s.actor + " " + s.action + " (" + s.street + ")"
                            }
                            color: "#6EE7B7"
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                        Text {
                            visible: !!(handReviewOverlay.curStep && handReviewOverlay.curStep.expStr)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: handReviewOverlay.curStep ? ("NODELOCK EXPLOIT: " + (handReviewOverlay.curStep.expStr || "")) : ""
                            color: (handReviewOverlay.curStep && handReviewOverlay.curStep.shifted) ? "#FDA4AF" : "#FCD34D"
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.Bold
                        }
                    }
                }

                // Playback Controls Bar
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    StyledButton {
                        text: "⏮ Start"
                        implicitWidth: 78
                        implicitHeight: 30
                        enabled: root.handReviewStep > 0
                        onClicked: root.handReviewStep = 0
                    }
                    StyledButton {
                        text: "◀ Prev [←]"
                        implicitWidth: 96
                        implicitHeight: 30
                        enabled: root.handReviewStep > 0
                        onClicked: root.handReviewStep -= 1
                    }
                    StyledButton {
                        text: "Next [→] ▶"
                        implicitWidth: 96
                        implicitHeight: 30
                        primary: true
                        enabled: root.handReviewStep + 1 < handReviewOverlay.steps.length
                        onClicked: root.handReviewStep += 1
                    }
                    StyledButton {
                        text: "End ⏭"
                        implicitWidth: 74
                        implicitHeight: 30
                        enabled: root.handReviewStep + 1 < handReviewOverlay.steps.length
                        onClicked: root.handReviewStep = Math.max(0, handReviewOverlay.steps.length - 1)
                    }
                    Text {
                        text: "Step " + (handReviewOverlay.steps.length > 0 ? (root.handReviewStep + 1) : 0) + " / " + handReviewOverlay.steps.length
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: {
                            var r = handReviewOverlay.rev
                            if (!r) return ""
                            var nb = Number(r.netBb || 0)
                            var eb = Number(r.evBb || 0)
                            return "Net " + (nb >= 0 ? "+" : "") + nb.toFixed(1) + "bb · EV " + (eb >= 0 ? "+" : "") + eb.toFixed(1) + "bb"
                        }
                        color: (handReviewOverlay.rev && Number(handReviewOverlay.rev.netBb || 0) >= 0) ? "#22C55E" : "#EF4444"
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        font.weight: Font.Bold
                    }
                }

                // Clickable Step Timeline (jump straight to any action)
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: handReviewOverlay.steps

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 30
                        radius: 4
                        property bool isCur: index === root.handReviewStep
                        color: isCur ? (modelData.shifted ? "#4A1824" : "#1E2D45") : (modelData.shifted ? "#281218" : "#101620")
                        border.color: isCur ? (modelData.shifted ? "#F43F5E" : "#60A5FA") : (modelData.shifted ? "#9F1239" : "transparent")
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8
                            Text { text: String(index + 1) + "."; Layout.preferredWidth: 22; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10 }
                            Text { text: modelData.street || ""; Layout.preferredWidth: 62; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                            Text { text: (modelData.actor || "") + " (" + (modelData.pos || "") + ")"; Layout.preferredWidth: 108; color: modelData.actor === "Villain" ? "#FCD34D" : "#93C5FD"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                            Text { text: modelData.action || ""; Layout.preferredWidth: 96; color: modelData.color || Theme.textPrimary; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold }
                            Text {
                                text: modelData.expStr ? ("GTO: " + (modelData.gtoStr || "") + "  →  EXP: " + modelData.expStr) : (modelData.gtoStr ? ("GTO: " + modelData.gtoStr) : "")
                                Layout.fillWidth: true
                                color: modelData.shifted ? "#FDA4AF" : Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: !!modelData.shifted
                                text: "SHIFT +" + (modelData.shiftPct || 0) + "%"
                                color: "#F43F5E"
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.handReviewStep = index
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // SIM TREE EXPLORER & 100bb vs 200bb SIDE-BY-SIDE COMPARE MODAL [E]
    // =========================================================================
    Rectangle {
        id: simExplorerOverlay
        visible: root.simExplorerOpen
        anchors.fill: parent
        color: "#E0070B12"
        z: 108

        property var st: tr.explorerState || {}
        property bool isCompare: !!st.compareMode
        property var primaryPanel: isCompare ? (st.right || {}) : (st.primary || {})
        property var leftPanel: st.left || {}
        property var rightPanel: st.right || {}

        component MatrixPane: Rectangle {
            id: mpane
            property var panelData: ({})
            property string accentHex: "#38BDF8"
            radius: Theme.radiusMd
            color: "#0E141E"
            border.color: panelData.loaded ? accentHex : Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        text: (mpane.panelData.potName || "Not Cached")
                        color: mpane.accentHex
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        font.weight: Font.Bold
                    }
                    Text {
                        visible: !!mpane.panelData.loaded
                        text: (mpane.panelData.actingPos || "") + " · Pot " + Number(mpane.panelData.potBb || 0).toFixed(1) + "bb · SPR " + Number(mpane.panelData.spr || 0).toFixed(1)
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: !!mpane.panelData.loaded
                        text: Math.round(Number(mpane.panelData.totalCombos || 0)) + " combos · dEV " + Number(mpane.panelData.dEvPct || 0).toFixed(2) + "%"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 9
                    }
                }

                // Not loaded placeholder
                Item {
                    visible: !mpane.panelData.loaded
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Text {
                        anchors.centerIn: parent
                        text: "This flop is not cached yet for " + (mpane.panelData.potName || "this depth") + "."
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                    }
                }

                // Aggregate frequency bar + legend
                ColumnLayout {
                    visible: !!mpane.panelData.loaded
                    Layout.fillWidth: true
                    spacing: 4
                    Rectangle {
                        Layout.fillWidth: true
                        height: 14
                        radius: 3
                        color: Theme.bgCanvas
                        clip: true
                        Row {
                            anchors.fill: parent
                            Repeater {
                                model: mpane.panelData.summary || []
                                Rectangle {
                                    height: parent.height
                                    width: parent.width * (Number(modelData.pct || 0) / 100.0)
                                    color: modelData.color
                                }
                            }
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: mpane.panelData.summary || []
                            Row {
                                spacing: 4
                                visible: Number(modelData.pct || 0) >= 0.3
                                Rectangle { width: 8; height: 8; radius: 2; color: modelData.color; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    text: modelData.label + " " + Number(modelData.pct || 0).toFixed(1) + "%"
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                }
                            }
                        }
                    }
                }

                // 13x13 Strategy Matrix
                Item {
                    visible: !!mpane.panelData.loaded
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Grid {
                        id: mgrid
                        property real sz: Math.min(parent.width, parent.height)
                        width: sz
                        height: sz
                        anchors.centerIn: parent
                        columns: 13
                        rows: 13
                        spacing: 1

                        Repeater {
                            model: mpane.panelData.cells || []
                            Rectangle {
                                id: mcell
                                width: (mgrid.sz - 12) / 13
                                height: (mgrid.sz - 12) / 13
                                color: "#0A0E14"
                                border.color: root.explorerHoverCell === index ? "#FFFFFF" : "#1D2634"
                                border.width: root.explorerHoverCell === index ? 1.5 : 0.5
                                clip: true
                                property var modelColors: modelData.colors || []

                                // Reach-scaled stacked strategy bars (or EV heatmap in EV mode)
                                Rectangle {
                                    visible: root.explorerViewMode === "ev" && !!modelData.hasEv && Number(modelData.reach || 0) > 0.01
                                    anchors.fill: parent
                                    color: {
                                        var v = Number(modelData.evNorm || 0)
                                        return Qt.rgba(0.10 + (1.0 - v) * 0.25, 0.16 + v * 0.52, 0.22 + v * 0.20, 0.92)
                                    }
                                }
                                Row {
                                    visible: root.explorerViewMode !== "ev"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: parent.height * Math.max(0.0, Math.min(1.0, Number(modelData.reach || 0)))
                                    Repeater {
                                        model: modelData.probs || []
                                        Rectangle {
                                            height: parent.height
                                            width: parent.width * (Number(modelData || 0) / 100.0)
                                            color: (mcell.modelColors && index < mcell.modelColors.length) ? mcell.modelColors[index] : "#334155"
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: !!modelData.isHero
                                    anchors.fill: parent
                                    color: "transparent"
                                    border.color: "#FACC15"
                                    border.width: 2
                                }

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 0
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.hand || ""
                                        color: Number(modelData.reach || 0) > 0.05 ? "#FFFFFF" : "#475569"
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(8, Math.floor(parent.parent.width * 0.27))
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: root.explorerViewMode === "ev" && !!modelData.hasEv && Number(modelData.reach || 0) > 0.05
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: Number(modelData.avgEv || 0).toFixed(1)
                                        color: "#E2E8F0"
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(7, Math.floor(parent.parent.width * 0.21))
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onEntered: {
                                        root.explorerHoverCell = index
                                        root.updateExplorerCombos(index)
                                    }
                                    onClicked: {
                                        root.explorerHoverCell = index
                                        root.updateExplorerCombos(index)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeSimExplorer()
        }

        Rectangle {
            width: Math.min(parent.width - 36, 1360)
            height: Math.min(parent.height - 32, 860)
            anchors.centerIn: parent
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.borderDefault
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                // Row 1: Mode Switcher + Flop Picker + Close
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: "Sim Explorer"
                        color: Theme.textPrimary
                        font.pixelSize: 16
                        font.weight: Font.Bold
                    }

                    // Depth / Compare Pills
                    Row {
                        spacing: 5
                        Repeater {
                            model: [
                                { lbl: "Compare", cmp: true, pt: -1 },
                                { lbl: "100bb 3BP", cmp: false, pt: 0 },
                                { lbl: "200bb 3BP", cmp: false, pt: 4 },
                                { lbl: "100bb SRP", cmp: false, pt: 1 },
                                { lbl: "200bb SRP", cmp: false, pt: 9 },
                                { lbl: "100bb 4BP", cmp: false, pt: 2 },
                                { lbl: "200bb 4BP", cmp: false, pt: 10 }
                            ]
                            Rectangle {
                                height: 26
                                width: dpLbl.implicitWidth + 16
                                radius: 13
                                property bool active: modelData.cmp ? simExplorerOverlay.isCompare : (!simExplorerOverlay.isCompare && Number(simExplorerOverlay.st.potType) === modelData.pt)
                                color: active ? Theme.accent : Theme.bgElevated
                                border.color: active ? Theme.accentHover : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: dpLbl
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    color: active ? "#FFFFFF" : Theme.textSecondary
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.cmp) tr.setExplorerCompare(true)
                                        else tr.setExplorerPotType(modelData.pt)
                                    }
                                }
                            }
                        }
                    }

                    // Dynamic Compare Left vs Right Selectors (persisted in QSettings)
                    Row {
                        visible: simExplorerOverlay.isCompare
                        spacing: 4
                        Text { text: "L:"; color: "#60A5FA"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                        Repeater {
                            model: [
                                { pt: 0, lbl: "100bb 3BP" },
                                { pt: 4, lbl: "200bb 3BP" },
                                { pt: 1, lbl: "100bb SRP" },
                                { pt: 9, lbl: "200bb SRP" },
                                { pt: 2, lbl: "100bb 4BP" },
                                { pt: 10, lbl: "200bb 4BP" }
                            ]
                            Rectangle {
                                height: 22; width: lcLbl.implicitWidth + 10; radius: 4
                                property bool sel: Number(simExplorerOverlay.st.leftPt) === modelData.pt
                                color: sel ? "#1E3A5F" : Theme.bgCanvas
                                border.color: sel ? "#3B82F6" : Theme.borderSubtle
                                border.width: 1
                                Text { id: lcLbl; anchors.centerIn: parent; text: modelData.lbl; color: sel ? "#93C5FD" : Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tr.setExplorerComparePair(modelData.pt, Number(simExplorerOverlay.st.rightPt)) }
                            }
                        }
                        Text { text: "vs R:"; color: "#FBBF24"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                        Repeater {
                            model: [
                                { pt: 0, lbl: "100bb 3BP" },
                                { pt: 4, lbl: "200bb 3BP" },
                                { pt: 1, lbl: "100bb SRP" },
                                { pt: 9, lbl: "200bb SRP" },
                                { pt: 2, lbl: "100bb 4BP" },
                                { pt: 10, lbl: "200bb 4BP" }
                            ]
                            Rectangle {
                                height: 22; width: rcLbl.implicitWidth + 10; radius: 4
                                property bool sel: Number(simExplorerOverlay.st.rightPt) === modelData.pt
                                color: sel ? "#452C12" : Theme.bgCanvas
                                border.color: sel ? "#F59E0B" : Theme.borderSubtle
                                border.width: 1
                                Text { id: rcLbl; anchors.centerIn: parent; text: modelData.lbl; color: sel ? "#FDE68A" : Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tr.setExplorerComparePair(Number(simExplorerOverlay.st.leftPt), modelData.pt) }
                            }
                        }
                    }

                    // View Mode Pills (Strategy vs EV Heatmap)
                    Row {
                        spacing: 4
                        Repeater {
                            model: [
                                { id: "strategy", lbl: "Strategy" },
                                { id: "ev", lbl: "EV" }
                            ]
                            Rectangle {
                                height: 26
                                width: vmLbl.implicitWidth + 14
                                radius: 13
                                color: root.explorerViewMode === modelData.id ? "#1E3A5F" : Theme.bgElevated
                                border.color: root.explorerViewMode === modelData.id ? "#38BDF8" : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: vmLbl
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    color: root.explorerViewMode === modelData.id ? "#7DD3FC" : Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.explorerViewMode = modelData.id
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Flop Navigator
                    StyledButton {
                        text: "◀"
                        implicitWidth: 32; implicitHeight: 28
                        onClicked: {
                            var fi = Number(simExplorerOverlay.st.flopIdx || 0)
                            tr.setExplorerFlop((fi + 49) % 50)
                        }
                    }
                    Row {
                        spacing: 4
                        Repeater {
                            model: simExplorerOverlay.st.boardList || []
                            CardBadge { card: modelData; compact: false }
                        }
                    }
                    Text {
                        text: "f" + String(Number(simExplorerOverlay.st.flopIdx || 0)).padStart(2, "0")
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    StyledButton {
                        text: "▶"
                        implicitWidth: 32; implicitHeight: 28
                        onClicked: {
                            var fi = Number(simExplorerOverlay.st.flopIdx || 0)
                            tr.setExplorerFlop((fi + 1) % 50)
                        }
                    }

                    StyledButton {
                        text: "Close [E]"
                        implicitWidth: 84; implicitHeight: 28
                        onClicked: root.closeSimExplorer()
                    }
                }

                // Row 2: Breadcrumb Path + Action Buttons (navigate full flop tree!)
                Rectangle {
                    Layout.fillWidth: true
                    height: 40
                    radius: Theme.radiusSm
                    color: "#111824"
                    border.color: Theme.borderSubtle
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 6

                        // Breadcrumbs
                        Row {
                            spacing: 4
                            Repeater {
                                model: simExplorerOverlay.primaryPanel.breadcrumbs || []
                                Row {
                                    spacing: 4
                                    Text { visible: index > 0; text: "›"; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
                                    Rectangle {
                                        height: 24
                                        width: bcLbl.implicitWidth + 14
                                        radius: 4
                                        color: "#1E293B"
                                        border.color: "#334155"
                                        border.width: 1
                                        Text {
                                            id: bcLbl
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: "#E2E8F0"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: tr.explorerJumpBreadcrumb(modelData.depth)
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle { width: 1; height: 20; color: Theme.borderSubtle }

                        Text { text: "Next:"; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 10 }

                        // Clickable Action Nodes
                        Row {
                            spacing: 5
                            Repeater {
                                model: simExplorerOverlay.primaryPanel.actions || []
                                Rectangle {
                                    height: 26
                                    width: actBtnLbl.implicitWidth + 14
                                    radius: 5
                                    opacity: modelData.isTerminal ? 0.45 : 1.0
                                    color: modelData.color
                                    Text {
                                        id: actBtnLbl
                                        anchors.centerIn: parent
                                        text: modelData.label + " " + Number(modelData.pct || 0).toFixed(0) + "%"
                                        color: "#FFFFFF"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: !modelData.isTerminal
                                        cursorShape: modelData.isTerminal ? Qt.ArrowCursor : Qt.PointingHandCursor
                                        onClicked: tr.explorerTakeAction(modelData.index)
                                    }
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                }

                // Row 3: Matrix Stage (Single + PioSOLVER Combo Table OR Side-by-Side 100bb vs 200bb OR Runout Picker)
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

                    // Turn / River 13x4 Runout Card Picker (when user clicks Call / Check-Check chance exit)
                    Rectangle {
                        visible: !!simExplorerOverlay.st.awaitingRunout && !simExplorerOverlay.isCompare
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: Theme.radiusMd
                        color: "#0E141E"
                        border.color: "#38BDF8"
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 18
                            spacing: 12
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: "Select " + (simExplorerOverlay.st.nextRunoutStreet || "Next") + " Runout Card (green border = cached on disk)"
                                    color: "#7DD3FC"
                                    font.pixelSize: 14
                                    font.weight: Font.Bold
                                }
                                Item { Layout.fillWidth: true }
                                StyledButton {
                                    text: "← Back to Node"
                                    implicitWidth: 118; implicitHeight: 28
                                    onClicked: tr.explorerJumpStreet(Number(simExplorerOverlay.st.street || 0), 0)
                                }
                            }

                            Grid {
                                Layout.alignment: Qt.AlignCenter
                                columns: 13
                                rows: 4
                                spacing: 6
                                Repeater {
                                    model: simExplorerOverlay.st.runoutCards || []
                                    Rectangle {
                                        width: 58; height: 68; radius: 6
                                        opacity: modelData.dead ? 0.18 : 1.0
                                        color: modelData.dead ? "#090D14" : (rcMa.containsMouse ? "#1E3A5F" : (modelData.cached ? "#122B22" : "#151D2B"))
                                        border.color: modelData.dead ? "#1E293B" : (modelData.cached ? "#34D399" : "#334155")
                                        border.width: modelData.cached ? 2 : 1
                                        CardBadge {
                                            anchors.centerIn: parent
                                            card: modelData.card
                                            width: 46; height: 54
                                        }
                                        MouseArea {
                                            id: rcMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            enabled: !modelData.dead
                                            cursorShape: modelData.dead ? Qt.ArrowCursor : Qt.PointingHandCursor
                                            onClicked: tr.explorerSelectRunout(modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    MatrixPane {
                        visible: !simExplorerOverlay.isCompare && !simExplorerOverlay.st.awaitingRunout
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        panelData: simExplorerOverlay.primaryPanel
                        accentHex: "#38BDF8"
                    }

                    // PioSOLVER Right-Hand Individual Suit-Combo Inspector
                    Rectangle {
                        visible: !simExplorerOverlay.isCompare && !simExplorerOverlay.st.awaitingRunout
                        Layout.preferredWidth: 340
                        Layout.fillHeight: true
                        radius: Theme.radiusMd
                        color: "#0E141E"
                        border.color: Theme.borderSubtle
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            Text {
                                text: {
                                    var c = (simExplorerOverlay.primaryPanel.cells && root.explorerHoverCell >= 0 && root.explorerHoverCell < 169)
                                            ? simExplorerOverlay.primaryPanel.cells[root.explorerHoverCell] : null
                                    return c ? ("Combos: " + c.hand + " (" + Number(c.combos).toFixed(2) + "c)") : "Suit-Combo Inspector"
                                }
                                color: "#7DD3FC"
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.Bold
                            }

                            Text {
                                visible: !root.explorerCombos || root.explorerCombos.length === 0
                                text: "Hover or click any cell in the 13×13 matrix to inspect every individual suit combo's strategy & EV."
                                color: Theme.textMuted
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }

                            ListView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 5
                                model: root.explorerCombos || []
                                delegate: Rectangle {
                                    id: comboItem
                                    width: ListView.view.width
                                    height: 46
                                    radius: 5
                                    color: modelData.isHero ? "#242B18" : "#121A26"
                                    border.color: modelData.isHero ? "#FACC15" : Theme.borderSubtle
                                    border.width: 1
                                    property var cColors: modelData.colors || []

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 6
                                        spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Text {
                                                text: modelData.combo + (modelData.isHero ? " ★" : "")
                                                color: modelData.isHero ? "#FDE047" : "#FFFFFF"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                font.weight: Font.Bold
                                            }
                                            Text {
                                                text: "w=" + Number(modelData.reach || 0).toFixed(2)
                                                color: Theme.textMuted
                                                font.family: Theme.fontMono
                                                font.pixelSize: 9
                                            }
                                            Item { Layout.fillWidth: true }
                                            Text {
                                                visible: !!modelData.hasEv
                                                text: "EV " + Number(modelData.bestEv || 0).toFixed(2) + "bb"
                                                color: "#6EE7B7"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                        }
                                        // Mini strategy bar + top action labels
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Rectangle {
                                                Layout.preferredWidth: 88
                                                height: 8
                                                radius: 2
                                                color: Theme.bgCanvas
                                                clip: true
                                                Row {
                                                    anchors.fill: parent
                                                    Repeater {
                                                        model: modelData.probs || []
                                                        Rectangle {
                                                            height: parent.height
                                                            width: parent.width * (Number(modelData || 0) / 100.0)
                                                            color: (comboItem.cColors && index < comboItem.cColors.length)
                                                                   ? comboItem.cColors[index] : "#334155"
                                                        }
                                                    }
                                                }
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                elide: Text.ElideRight
                                                color: Theme.textSecondary
                                                font.family: Theme.fontMono
                                                font.pixelSize: 9
                                                text: {
                                                    var ps = modelData.probs || []
                                                    var ls = modelData.labels || []
                                                    var parts = []
                                                    for (var a = 0; a < ps.length; ++a) {
                                                        if (Number(ps[a]) >= 3.0) parts.push(ls[a] + " " + Number(ps[a]).toFixed(0) + "%")
                                                    }
                                                    return parts.join(" · ")
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    MatrixPane {
                        visible: simExplorerOverlay.isCompare
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        panelData: simExplorerOverlay.leftPanel
                        accentHex: "#3B82F6"
                    }

                    MatrixPane {
                        visible: simExplorerOverlay.isCompare
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        panelData: simExplorerOverlay.rightPanel
                        accentHex: "#F59E0B"
                    }
                }

                // Row 4: Hovered Hand Detail + Side-by-Side Suit-Combo Compare Strip
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: simExplorerOverlay.isCompare ? 132 : 44
                    radius: Theme.radiusSm
                    color: "#0C121B"
                    border.color: Theme.borderSubtle
                    border.width: 1

                    Text {
                        visible: !simExplorerOverlay.isCompare || root.explorerHoverCell < 0
                        anchors.centerIn: parent
                        width: parent.width - 24
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.textPrimary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        text: {
                            var idx = root.explorerHoverCell
                            if (idx < 0 || idx >= 169) return "Hover any cell in the 13×13 matrix to inspect exact suit combos, frequencies & EVs side-by-side."
                            var p = simExplorerOverlay.primaryPanel
                            if (!p || !p.loaded || !p.cells || idx >= p.cells.length) return ""
                            var c = p.cells[idx]
                            var parts = []
                            for (var a = 0; a < c.probs.length; ++a) {
                                if (Number(c.probs[a]) >= 1.0) {
                                    var s = c.labels[a] + " " + Number(c.probs[a]).toFixed(0) + "%"
                                    if (c.hasEv) s += " (" + Number(c.evs[a]).toFixed(1) + "bb)"
                                    parts.push(s)
                                }
                            }
                            return (p.potName || "Sim") + " [" + c.hand + " · " + Number(c.combos).toFixed(1) + "c]: " + (parts.length ? parts.join(" · ") : "0% reach")
                        }
                    }

                    // Dual Suit-Combo Comparison Strip (Left vs Right, by suit!)
                    RowLayout {
                        visible: simExplorerOverlay.isCompare && root.explorerHoverCell >= 0
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 12

                        Repeater {
                            model: [
                                { title: simExplorerOverlay.leftPanel.potName || "Left", accent: "#60A5FA", combos: root.explorerLeftCombos },
                                { title: simExplorerOverlay.rightPanel.potName || "Right", accent: "#FBBF24", combos: root.explorerRightCombos }
                            ]
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 4
                                Text {
                                    text: modelData.title + " · By Suit (" + (modelData.combos ? modelData.combos.length : 0) + " combos)"
                                    color: modelData.accent
                                    font.family: Theme.fontMono
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                                ListView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    spacing: 3
                                    model: modelData.combos || []
                                    delegate: Rectangle {
                                        id: cmpCombo
                                        width: ListView.view.width
                                        height: 22
                                        radius: 3
                                        color: "#121A26"
                                        property var cColors: modelData.colors || []
                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 6
                                            anchors.rightMargin: 6
                                            spacing: 6
                                            Text {
                                                text: modelData.combo
                                                Layout.preferredWidth: 38
                                                color: "#FFFFFF"
                                                font.family: Theme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                            Rectangle {
                                                Layout.preferredWidth: 74
                                                height: 8
                                                radius: 2
                                                color: Theme.bgCanvas
                                                clip: true
                                                Row {
                                                    anchors.fill: parent
                                                    Repeater {
                                                        model: modelData.probs || []
                                                        Rectangle {
                                                            height: parent.height
                                                            width: parent.width * (Number(modelData || 0) / 100.0)
                                                            color: (cmpCombo.cColors && index < cmpCombo.cColors.length) ? cmpCombo.cColors[index] : "#334155"
                                                        }
                                                    }
                                                }
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                elide: Text.ElideRight
                                                color: Theme.textSecondary
                                                font.family: Theme.fontMono
                                                font.pixelSize: 9
                                                text: {
                                                    var ps = modelData.probs || []
                                                    var ls = modelData.labels || []
                                                    var parts = []
                                                    for (var a = 0; a < ps.length; ++a) {
                                                        if (Number(ps[a]) >= 3.0) parts.push(ls[a] + " " + Number(ps[a]).toFixed(0) + "%")
                                                    }
                                                    return parts.join(" · ")
                                                }
                                            }
                                            Text {
                                                visible: !!modelData.hasEv
                                                text: Number(modelData.bestEv || 0).toFixed(1) + "bb"
                                                color: "#6EE7B7"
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
            }
        }
    }
}
