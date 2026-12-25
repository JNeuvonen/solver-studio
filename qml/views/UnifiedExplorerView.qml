import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SolverStudio

Item {
    id: root
    focus: true

    property var tr: studio.trainer
    property var plo4Ex: studio.plo4Explorer
    property var st: tr.explorerState
    property bool isPlo4: studio.explorerGame === 1
    property bool isCompare: !isPlo4 && Boolean(st.compareMode)
    property var activePanel: isCompare ? (st.right || ({})) : (st.primary || ({}))
    property int curPt: Number(st.potType !== undefined ? st.potType : 0)
    property int curStreet: Number(st.street !== undefined ? st.street : 0)
    property int nlheStack: (curPt === 4 || curPt === 9 || curPt === 10) ? 200 : 100
    // Spot: 0=Preflop, 1=SRP, 2=3BP, 3=4BP
    property int nlheSpot: curStreet < 0 ? 0
                         : (curPt === 1 || curPt === 9) ? 1
                         : (curPt === 0 || curPt === 4) ? 2 : 3
    property int selectedCellIdx: -1   // Locked cell (-1 = unlocked, hover updates freely!)
    property int hoveredCellIdx: -1
    property int isolatedActionIdx: -1 // Right-click / Shift+click action pill to isolate that sizing's range
    property int matrixViewMode: 0     // 0=Strategy, 1=EV (bb), 2=EV Δ (line comparison) [M]
    property bool deltaMode: false     // Compare Δ Heatmap mode ([D])

    function evHeatColor(norm) {
        var t = Math.max(0.0, Math.min(1.0, Number(norm || 0)))
        if (t < 0.5) {
            var u = t * 2.0
            return Qt.rgba(0.45 * (1 - u) + 0.14 * u, 0.16 * (1 - u) + 0.24 * u, 0.20 * (1 - u) + 0.34 * u, 0.92)
        }
        var v = (t - 0.5) * 2.0
        return Qt.rgba(0.14 * (1 - v) + 0.08 * v, 0.24 * (1 - v) + 0.62 * v, 0.34 * (1 - v) + 0.42 * v, 0.94)
    }

    function cellEvDelta(cell, isoIdx) {
        if (!cell || !cell.hasEv || !cell.evs || cell.evs.length < 2) return null
        var evs = cell.evs
        if (isoIdx >= 0 && isoIdx < evs.length) {
            var target = Number(evs[isoIdx] || 0)
            var bestOther = -1e9
            for (var i = 0; i < evs.length; ++i) {
                if (i !== isoIdx) bestOther = Math.max(bestOther, Number(evs[i] || 0))
            }
            return target - bestOther
        }
        // Default when no action isolated: best aggressive line minus best passive (Check/Call) line
        var bestAgg = -1e9, bestPass = -1e9
        var lbls = cell.labels || []
        for (var j = 0; j < evs.length; ++j) {
            var l = String(lbls[j] || "").toLowerCase()
            var v = Number(evs[j] || 0)
            if (l.indexOf("fold") >= 0) continue
            if (l.indexOf("check") >= 0 || l.indexOf("call") >= 0) bestPass = Math.max(bestPass, v)
            else bestAgg = Math.max(bestAgg, v)
        }
        if (bestAgg > -1e8 && bestPass > -1e8) return bestAgg - bestPass
        var mx = -1e9, mn = 1e9
        for (var k = 0; k < evs.length; ++k) {
            var kv = Number(evs[k] || 0)
            if (kv > mx) mx = kv
            if (kv < mn) mn = kv
        }
        return mx - mn
    }

    function evDeltaColor(deltaBb, potBb) {
        var scale = Math.max(1.5, Number(potBb || 10) * 0.12)
        var mag = Math.min(1.0, Math.abs(deltaBb) / scale)
        if (Math.abs(deltaBb) < 0.03) return Qt.rgba(0.18, 0.22, 0.30, 0.85)
        if (deltaBb > 0) return Qt.rgba(0.08, 0.30 + 0.42 * mag, 0.24 + 0.22 * mag, 0.94)
        return Qt.rgba(0.38 + 0.46 * mag, 0.14, 0.18, 0.94)
    }

    function actionRangeEvs(filtPanel) {
        if (!filtPanel || !filtPanel.cells || !filtPanel.summary) return []
        var na = filtPanel.summary.length
        var num = [], den = []
        for (var a = 0; a < na; ++a) { num.push(0.0); den.push(0.0) }
        for (var i = 0; i < filtPanel.cells.length; ++i) {
            var c = filtPanel.cells[i]
            if (!c || !c.hasEv || !c.evs) continue
            var cw = Number(c.combos || 0)
            if (cw <= 1e-6) continue
            for (var k = 0; k < na && k < c.evs.length; ++k) {
                num[k] += cw * Number(c.evs[k] || 0)
                den[k] += cw
            }
        }
        var out = []
        for (var j = 0; j < na; ++j) out.push(den[j] > 1e-6 ? (num[j] / den[j]) : null)
        return out
    }

    function sortedCellActionEvs(cell) {
        if (!cell || !cell.probs) return []
        var rows = []
        var bestEv = -1e9
        var hasEv = Boolean(cell.hasEv && cell.evs && cell.evs.length === cell.probs.length)
        if (hasEv) {
            for (var i = 0; i < cell.evs.length; ++i) bestEv = Math.max(bestEv, Number(cell.evs[i] || 0))
        }
        for (var j = 0; j < cell.probs.length; ++j) {
            var ev = hasEv ? Number(cell.evs[j] || 0) : 0.0
            rows.push({
                index: j,
                label: (cell.labels && cell.labels[j]) ? String(cell.labels[j]) : ("Act " + j),
                color: (cell.colors && cell.colors[j]) ? String(cell.colors[j]) : "#888",
                pct: Number(cell.probs[j] || 0),
                hasEv: hasEv,
                ev: ev,
                delta: hasEv ? (ev - bestEv) : 0.0
            })
        }
        if (hasEv) {
            rows.sort(function(a, b) { return (Math.abs(b.ev - a.ev) > 1e-4) ? (b.ev - a.ev) : (b.pct - a.pct) })
        }
        return rows
    }

    function filterCombosForIsolation(combos, isoIdx) {
        if (isoIdx < 0 || !combos || combos.length === 0) return combos || []
        var out = []
        for (var i = 0; i < combos.length; ++i) {
            var c = combos[i]
            var p = (c.probs && isoIdx < c.probs.length) ? Number(c.probs[isoIdx] || 0) : 0.0
            var w = Number(c.reach || 0) * (p / 100.0)
            if (w >= 0.005) out.push(c)
        }
        out.sort(function(a, b) {
            var pa = (a.probs && isoIdx < a.probs.length) ? Number(a.probs[isoIdx] || 0) : 0.0
            var pb = (b.probs && isoIdx < b.probs.length) ? Number(b.probs[isoIdx] || 0) : 0.0
            return (Number(b.reach || 0) * pb) - (Number(a.reach || 0) * pa)
        })
        return out
    }

    function isolatedActionInfo(filtPanel, isoIdx) {
        if (isoIdx < 0 || !filtPanel || !filtPanel.summary) return null
        for (var i = 0; i < filtPanel.summary.length; ++i) {
            var s = filtPanel.summary[i]
            if (Number(s.index) === isoIdx || i === isoIdx) {
                var combos = Number(filtPanel.totalCombos || 0) * (Number(s.pct || 0) / 100.0)
                return { label: s.label || "", color: s.color || Theme.accent, pct: Number(s.pct || 0), combos: combos }
            }
        }
        return null
    }
    property string rangeSearchText: ""
    property bool rangeFilterActive: rangeSearchText.trim().length > 0
    property var searchMask: computeSearchMask(rangeSearchText, st.boardList || [])
    property var filtPrimary: computeFilteredPanel(activePanel, searchMask, rangeFilterActive, -1, rangeSearchText, st.boardList || [])
    property var filtLeft: computeFilteredPanel(st.left, searchMask, rangeFilterActive, st.leftPt !== undefined ? Number(st.leftPt) : -1, rangeSearchText, st.boardList || [])
    property var filtRight: computeFilteredPanel(st.right, searchMask, rangeFilterActive, st.rightPt !== undefined ? Number(st.rightPt) : -1, rangeSearchText, st.boardList || [])

    function rankVal(ch) {
        var idx = "23456789TJQKA".indexOf(String(ch || "").toUpperCase())
        return idx >= 0 ? idx + 2 : -1
    }

    function parseBoardInfo(boardList) {
        var ranks = [], suits = [], cards = {}
        var suitCnt = { s: 0, h: 0, d: 0, c: 0 }
        var rankCnt = {}
        for (var i = 0; i < boardList.length; ++i) {
            var b = String(boardList[i] || "")
            if (b.length < 2) continue
            var r = rankVal(b.charAt(0))
            var s = b.charAt(1).toLowerCase()
            ranks.push(r); suits.push(s); cards[b.charAt(0).toUpperCase() + s] = true
            suitCnt[s] = (suitCnt[s] || 0) + 1
            rankCnt[r] = (rankCnt[r] || 0) + 1
        }
        var uniqRanks = []
        for (var rk in rankCnt) uniqRanks.push(Number(rk))
        uniqRanks.sort(function(a, b) { return b - a })
        return { ranks: ranks, suits: suits, cards: cards, suitCnt: suitCnt, rankCnt: rankCnt, uniqRanks: uniqRanks }
    }

    function hasStraightOf5(rankSet) {
        var bits = 0
        for (var r in rankSet) {
            var rv = Number(r)
            bits |= (1 << rv)
            if (rv === 14) bits |= (1 << 1) // Wheel Ace
        }
        for (var low = 1; low <= 10; ++low) {
            var m = 0x1F << low
            if ((bits & m) === m) return true
        }
        return false
    }

    function straightDrawType(r0, r1, bRanks) {
        var base = {}
        base[r0] = true; base[r1] = true
        for (var i = 0; i < bRanks.length; ++i) base[bRanks[i]] = true
        if (hasStraightOf5(base)) return 0 // already straight
        var outs = 0
        for (var add = 2; add <= 14; ++add) {
            if (base[add]) continue
            var test = {}
            for (var k in base) test[k] = true
            test[add] = true
            if (hasStraightOf5(test)) outs++
        }
        if (outs >= 2) return 2 // OESD / double-gutter
        if (outs === 1) return 1 // Gutshot
        return 0
    }

    function evalComboTag(c0, c1, tag, bInfo) {
        var r0 = rankVal(c0.charAt(0)), s0 = c0.charAt(1).toLowerCase()
        var r1 = rankVal(c1.charAt(0)), s1 = c1.charAt(1).toLowerCase()
        var hi = Math.max(r0, r1), lo = Math.min(r0, r1)
        var isPair = (r0 === r1)
        var isSuited = (!isPair && s0 === s1)

        // Monker board-relative suit symbols: ^ (FD suit: 2 on board), £ (flush suit: 3+ on board), ~ (BDFD suit: 1 on flop)
        if (bInfo && bInfo.ranks.length >= 3 && (tag.indexOf("^") >= 0 || tag.indexOf("£") >= 0 || tag.indexOf("~") >= 0)) {
            var matchBoardSuit = function(sym, suitCh) {
                var cnt = bInfo.suitCnt[suitCh] || 0
                if (sym === "£") return cnt >= 3
                if (sym === "^") return cnt === 2
                if (sym === "~") return cnt === 1
                return false
            }
            if (tag.length === 1) {
                return matchBoardSuit(tag, s0) || matchBoardSuit(tag, s1)
            }
            if (tag.length === 2) {
                var b0 = tag.charAt(0), b1 = tag.charAt(1)
                if (b0 === b1 && (b0 === "^" || b0 === "£" || b0 === "~")) {
                    return isSuited && matchBoardSuit(b0, s0)
                }
                if (rankVal(b0) > 0 && (b1 === "^" || b1 === "£" || b1 === "~")) {
                    var rv = rankVal(b0)
                    return (r0 === rv && matchBoardSuit(b1, s0)) || (r1 === rv && matchBoardSuit(b1, s1))
                }
            }
        }

        // Exact card blocker like As, Kh, 9d, qs
        if (tag.length === 2 && rankVal(tag.charAt(0)) > 0 && "shdc".indexOf(tag.charAt(1).toLowerCase()) >= 0) {
            var tc = tag.charAt(0).toUpperCase() + tag.charAt(1).toLowerCase()
            return (c0.charAt(0).toUpperCase() + s0 === tc) || (c1.charAt(0).toUpperCase() + s1 === tc)
        }
        // Exact 4-char combo: interleaved "Qh9h" OR grouped "Q9hh" / "J9sd"
        if (tag.length === 4) {
            var ch0 = tag.charAt(0), ch1 = tag.charAt(1), ch2 = tag.charAt(2), ch3 = tag.charAt(3)
            var a0 = c0.charAt(0).toUpperCase() + s0, a1 = c1.charAt(0).toUpperCase() + s1
            if (rankVal(ch0) > 0 && "shdc".indexOf(ch1.toLowerCase()) >= 0 &&
                rankVal(ch2) > 0 && "shdc".indexOf(ch3.toLowerCase()) >= 0) {
                var k1 = ch0.toUpperCase() + ch1.toLowerCase()
                var k2 = ch2.toUpperCase() + ch3.toLowerCase()
                return (a0 === k1 && a1 === k2) || (a0 === k2 && a1 === k1)
            }
            if (rankVal(ch0) > 0 && rankVal(ch1) > 0 &&
                "shdc".indexOf(ch2.toLowerCase()) >= 0 && "shdc".indexOf(ch3.toLowerCase()) >= 0) {
                var g1 = ch0.toUpperCase() + ch2.toLowerCase()
                var g2 = ch1.toUpperCase() + ch3.toLowerCase()
                return (a0 === g1 && a1 === g2) || (a0 === g2 && a1 === g1)
            }
        }

        var t = tag.toLowerCase()
        if (t === "*" || t === "**") return true
        // Single suit char: "s", "h", "d", "c" -> contains a card of that suit
        if (t.length === 1 && "shdc".indexOf(t) >= 0) {
            return s0 === t || s1 === t
        }
        // Two suit chars: "hh", "ss", "dd", "cc", "sh", "hd" -> exact suit pair
        if (t.length === 2 && "shdc".indexOf(t.charAt(0)) >= 0 && "shdc".indexOf(t.charAt(1)) >= 0) {
            var u0 = t.charAt(0), u1 = t.charAt(1)
            return (s0 === u0 && s1 === u1) || (s0 === u1 && s1 === u0)
        }
        // Single rank Monker shorthand: "t" / "T" / "a" / "9" -> any hand containing that rank
        if (t.length === 1 && rankVal(t.charAt(0)) > 0) {
            var r1Only = rankVal(t.charAt(0))
            return r0 === r1Only || r1 === r1Only
        }
        // Monker $ syntax & PPT aliases
        if (t === ":s" || t === "$s" || t === "xx" || t === "suited" || t === ":suited") return isSuited
        if (t === ":o" || t === "$o" || t === "xy" || t === "offsuit" || t === ":offsuit") return !isPair && !isSuited
        if (t === "pp" || t === "rr" || t === "pairs" || t === ":pp" || t === "$p") return isPair
        if (t === "bw" || t === "broadway" || t === ":bw" || t === "$b") return hi >= 10 && lo >= 10
        if (t === "$m") return hi <= 10 && lo >= 7
        if (t === "$l") return hi <= 6
        if (t === "$n") return lo < 10
        if (t === "sc" || t === ":sc" || t === "$c") return isSuited && (hi - lo === 1)
        if (t === "$0g" || t === "conn") return !isPair && (hi - lo === 1)
        if (t === "$1g") return !isPair && (hi - lo === 2)
        if (t === "$2g") return !isPair && (hi - lo === 3)
        if (t === ":spade" || t === ":spades") return s0 === "s" || s1 === "s"
        if (t === ":heart" || t === ":hearts") return s0 === "h" || s1 === "h"
        if (t === ":diamond" || t === ":diamonds") return s0 === "d" || s1 === "d"
        if (t === ":club" || t === ":clubs") return s0 === "c" || s1 === "c"
        if (t.indexOf(">") === 0 && t.length === 2 && rankVal(t.charAt(1)) > 0) return hi > rankVal(t.charAt(1))
        if (t.indexOf("<") === 0 && t.length === 2 && rankVal(t.charAt(1)) > 0) return hi < rankVal(t.charAt(1))

        // Monker wildcard + rank shorthand: 9x, 9xs, 9xo, T*, *T, T*s, T*o, T$s, T$o
        if (t.length >= 2 && t.length <= 3 && (t.charAt(1) === "x" || t.charAt(1) === "*") && rankVal(t.charAt(0)) > 0) {
            var rr = rankVal(t.charAt(0))
            if (r0 !== rr && r1 !== rr) return false
            if (t.length === 3 && t.charAt(2) === "s") return isSuited
            if (t.length === 3 && t.charAt(2) === "o") return !isPair && !isSuited
            return true
        }
        if (t.length === 2 && (t.charAt(0) === "x" || t.charAt(0) === "*") && rankVal(t.charAt(1)) > 0) {
            var rr2 = rankVal(t.charAt(1))
            return r0 === rr2 || r1 === rr2
        }
        if (t.length === 3 && t.charAt(1) === "$" && rankVal(t.charAt(0)) > 0) {
            var rr3 = rankVal(t.charAt(0))
            if (r0 !== rr3 && r1 !== rr3) return false
            if (t.charAt(2) === "s") return isSuited
            if (t.charAt(2) === "o") return !isPair && !isSuited
            return true
        }
        // Single-rank plus (e.g. "J+" -> at least one card >= J) or ">=J" / "<=6"
        if (t.length === 2 && t.charAt(1) === "+" && rankVal(t.charAt(0)) > 0) {
            return hi >= rankVal(t.charAt(0))
        }
        if (t.indexOf(">=") === 0 && t.length === 3 && rankVal(t.charAt(2)) > 0) {
            return hi >= rankVal(t.charAt(2))
        }
        if (t.indexOf("<=") === 0 && t.length === 3 && rankVal(t.charAt(2)) > 0) {
            return hi <= rankVal(t.charAt(2))
        }

        // Pocket pair range: JJ+ or TT-77
        if (t.length === 3 && t.charAt(2) === "+" && t.charAt(0) === t.charAt(1) && rankVal(t.charAt(0)) > 0) {
            return isPair && hi >= rankVal(t.charAt(0))
        }
        if (t.length === 5 && t.charAt(2) === "-" && t.charAt(0) === t.charAt(1) && t.charAt(3) === t.charAt(4)) {
            var pa = rankVal(t.charAt(0)), pb = rankVal(t.charAt(3))
            return isPair && hi >= Math.min(pa, pb) && hi <= Math.max(pa, pb)
        }
        // Non-pair plus/range: ATs+, ATo+, AT+, K9s-K5s
        if (t.length >= 3 && t.charAt(t.length - 1) === "+" && rankVal(t.charAt(0)) > 0 && rankVal(t.charAt(1)) > 0) {
            var rA = rankVal(t.charAt(0)), rB = rankVal(t.charAt(1))
            var suf = t.length === 4 ? t.charAt(2) : ""
            if (suf === "s" && !isSuited) return false
            if (suf === "o" && (isPair || isSuited)) return false
            return !isPair && hi === Math.max(rA, rB) && lo >= Math.min(rA, rB)
        }
        if (t.indexOf("-") > 0) {
            var hp = t.split("-")
            if (hp.length === 2 && hp[0].length >= 2 && hp[1].length >= 2 &&
                hp[0].charAt(0) === hp[1].charAt(0) && rankVal(hp[0].charAt(0)) > 0) {
                var rTop = rankVal(hp[0].charAt(0))
                var kLo = rankVal(hp[1].charAt(1)), kHi = rankVal(hp[0].charAt(1))
                var suf2 = hp[0].length === 3 ? hp[0].charAt(2) : ""
                if (suf2 === "s" && !isSuited) return false
                if (suf2 === "o" && (isPair || isSuited)) return false
                return !isPair && hi === rTop && lo >= Math.min(kLo, kHi) && lo <= Math.max(kLo, kHi)
            }
        }
        // Exact class: AK, AKs, AKo, 99
        if ((t.length === 2 || t.length === 3) && rankVal(t.charAt(0)) > 0 && rankVal(t.charAt(1)) > 0) {
            var e0 = rankVal(t.charAt(0)), e1 = rankVal(t.charAt(1))
            if (hi !== Math.max(e0, e1) || lo !== Math.min(e0, e1)) return false
            if (t.length === 3) {
                if (t.charAt(2) === "s") return isSuited
                if (t.charAt(2) === "o") return !isPair && !isSuited
            }
            return true
        }

        // Board-aware made hands & draws (require board)
        if (!bInfo || bInfo.ranks.length < 3) return false
        var rc = {}
        for (var rk in bInfo.rankCnt) rc[rk] = bInfo.rankCnt[rk]
        rc[r0] = (rc[r0] || 0) + 1
        rc[r1] = (rc[r1] || 0) + 1
        var sc = { s: bInfo.suitCnt.s || 0, h: bInfo.suitCnt.h || 0, d: bInfo.suitCnt.d || 0, c: bInfo.suitCnt.c || 0 }
        sc[s0]++; sc[s1]++

        var hasQuads = false, tripsCnt = 0, pairCnt = 0
        for (var k in rc) {
            if (rc[k] >= 4) hasQuads = true
            else if (rc[k] === 3) tripsCnt++
            else if (rc[k] === 2) pairCnt++
        }
        var isFlush = (sc.s >= 5 || sc.h >= 5 || sc.d >= 5 || sc.c >= 5)
        var isFh = (tripsCnt >= 2 || (tripsCnt >= 1 && pairCnt >= 1))
        var isStraight = hasStraightOf5(rc)
        var isSet = isPair && (bInfo.rankCnt[r0] || 0) >= 1
        var isTrips = !isPair && ((bInfo.rankCnt[r0] || 0) >= 2 || (bInfo.rankCnt[r1] || 0) >= 2)
        var hit0 = (bInfo.rankCnt[r0] || 0) >= 1
        var hit1 = !isPair && (bInfo.rankCnt[r1] || 0) >= 1
        var is2p = (hit0 && hit1) || (pairCnt >= 2 && (isPair || hit0 || hit1))
        var topBoard = bInfo.uniqRanks[0] || 0
        var midBoard = bInfo.uniqRanks.length >= 2 ? bInfo.uniqRanks[1] : 0
        var isOp = isPair && r0 > topBoard
        var isTp = !isPair && (r0 === topBoard || r1 === topBoard) && !isTrips && !is2p && !isFh && !hasQuads
        var isMp = (!isPair && midBoard > 0 && (r0 === midBoard || r1 === midBoard) && !isTp && !isTrips && !is2p) ||
                   (isPair && r0 < topBoard && r0 > midBoard)
        var isBp = (!isPair && (hit0 || hit1) && !isTp && !isMp && !isTrips && !is2p) ||
                   (isPair && r0 < topBoard && !isMp && !isSet)
        var anyMadePair = isOp || isTp || isMp || isBp || is2p || isTrips || isSet || isStraight || isFlush || isFh || hasQuads

        // Draws
        var isFd = !isFlush && ((s0 === s1 && (bInfo.suitCnt[s0] || 0) === 2) ||
                                (s0 !== s1 && ((bInfo.suitCnt[s0] || 0) === 3 || (bInfo.suitCnt[s1] || 0) === 3)))
        var fdSuit = ""
        if (isFd) {
            if (s0 === s1 && (bInfo.suitCnt[s0] || 0) === 2) fdSuit = s0
            else if ((bInfo.suitCnt[s0] || 0) === 3) fdSuit = s0
            else fdSuit = s1
        }
        var isNfd = isFd && ((s0 === fdSuit && r0 === 14) || (s1 === fdSuit && r1 === 14))
        var isBdfd = (bInfo.ranks.length === 3) && !isFd && !isFlush &&
                     ((s0 === s1 && (bInfo.suitCnt[s0] || 0) === 1) ||
                      (s0 !== s1 && ((bInfo.suitCnt[s0] || 0) === 2 || (bInfo.suitCnt[s1] || 0) === 2)))
        var sd = straightDrawType(r0, r1, bInfo.ranks)

        if (t === ":quads") return hasQuads
        if (t === ":fh") return isFh
        if (t === ":flush") return isFlush
        if (t === ":straight") return isStraight
        if (t === ":set") return isSet
        if (t === ":trips") return isTrips || isSet
        if (t === ":2p") return is2p
        if (t === ":op") return isOp
        if (t === ":tp") return isTp
        if (t === ":mp") return isMp
        if (t === ":bp") return isBp
        if (t === ":pair") return anyMadePair
        if (t === ":fd") return isFd
        if (t === ":nfd") return isNfd
        if (t === ":bdfd") return isBdfd
        if (t === ":oesd") return sd === 2
        if (t === ":gs") return sd === 1
        if (t === ":sd") return sd >= 1
        if (t === ":draw") return isFd || sd >= 1
        if (t === ":air") return !anyMadePair && !isFd && sd === 0
        return false
    }

    function comboMatchesQuery(c0, c1, queryStr, bInfo) {
        var q = String(queryStr || "").trim()
        if (q.length === 0) return true
        var colonKeywords = {
            quads:1, fh:1, flush:1, straight:1, set:1, trips:1, "2p":1, op:1, tp:1, mp:1, bp:1,
            pair:1, fd:1, nfd:1, bdfd:1, oesd:1, gs:1, sd:1, draw:1, air:1,
            spade:1, spades:1, heart:1, hearts:1, diamond:1, diamonds:1, club:1, clubs:1,
            suited:1, offsuit:1, pp:1, bw:1, sc:1
        }
        // Recursive parser supporting Monker parentheses (), OR (, |), AND (space, &, :), and NOT (!)
        var evalExpr = function(expr) {
            var s = expr.trim()
            if (s.length === 0) return true
            // Split top-level OR (, or |)
            var orParts = []
            var depth = 0, start = 0
            for (var i = 0; i < s.length; ++i) {
                var ch = s.charAt(i)
                if (ch === "(") depth++
                else if (ch === ")") depth = Math.max(0, depth - 1)
                else if (depth === 0 && (ch === "," || ch === "|")) {
                    orParts.push(s.substring(start, i))
                    start = i + 1
                }
            }
            orParts.push(s.substring(start))
            if (orParts.length > 1) {
                for (var oi = 0; oi < orParts.length; ++oi) {
                    if (orParts[oi].trim().length > 0 && evalExpr(orParts[oi])) return true
                }
                return false
            }

            // Split top-level AND (whitespace, &, or Monker :)
            var andParts = []
            depth = 0; start = 0
            for (var j = 0; j < s.length; ++j) {
                var cj = s.charAt(j)
                if (cj === "(") depth++
                else if (cj === ")") depth = Math.max(0, depth - 1)
                else if (depth === 0 && (cj === " " || cj === "\t" || cj === "&" || cj === ":")) {
                    var seg = s.substring(start, j).trim()
                    if (seg.length > 0) andParts.push({ raw: seg, fromColon: (start > 0 && s.charAt(start - 1) === ":") })
                    start = j + 1
                }
            }
            var tail = s.substring(start).trim()
            if (tail.length > 0) andParts.push({ raw: tail, fromColon: (start > 0 && s.charAt(start - 1) === ":") })

            for (var ai = 0; ai < andParts.length; ++ai) {
                var term = andParts[ai].raw
                var fromColon = andParts[ai].fromColon
                var neg = false
                if (term.charAt(0) === "!") { neg = true; term = term.substring(1).trim() }
                if (term.length === 0) continue
                var hit = false
                if (term.charAt(0) === "(" && term.charAt(term.length - 1) === ")") {
                    hit = evalExpr(term.substring(1, term.length - 1))
                } else {
                    var low = term.toLowerCase()
                    var tagToEval = (fromColon && colonKeywords[low]) ? (":" + term) : term
                    hit = evalComboTag(c0, c1, tagToEval, bInfo)
                }
                if (neg ? hit : !hit) return false
            }
            return true
        }
        return evalExpr(q)
    }

    function computeSearchMask(queryStr, boardList) {
        var mask = []
        var q = String(queryStr || "").trim()
        if (q.length === 0) {
            for (var k = 0; k < 169; ++k) mask.push(true)
            return mask
        }
        var bInfo = parseBoardInfo(boardList || [])
        var ranks = "AKQJT98765432"
        var suits = ["s", "h", "d", "c"]
        for (var r = 0; r < 13; ++r) {
            for (var c = 0; c < 13; ++c) {
                var matched = false
                if (r === c) {
                    var ch = ranks.charAt(r)
                    for (var s0 = 0; s0 < 4 && !matched; ++s0) {
                        var k0 = ch + suits[s0]
                        if (bInfo.cards[k0]) continue
                        for (var s1 = s0 + 1; s1 < 4 && !matched; ++s1) {
                            var k1 = ch + suits[s1]
                            if (bInfo.cards[k1]) continue
                            if (comboMatchesQuery(k0, k1, q, bInfo)) matched = true
                        }
                    }
                } else if (r < c) {
                    var hi = ranks.charAt(r), lo = ranks.charAt(c)
                    for (var s = 0; s < 4 && !matched; ++s) {
                        var a0 = hi + suits[s], a1 = lo + suits[s]
                        if (bInfo.cards[a0] || bInfo.cards[a1]) continue
                        if (comboMatchesQuery(a0, a1, q, bInfo)) matched = true
                    }
                } else {
                    var hi2 = ranks.charAt(c), lo2 = ranks.charAt(r)
                    for (var sa = 0; sa < 4 && !matched; ++sa) {
                        var b0 = hi2 + suits[sa]
                        if (bInfo.cards[b0]) continue
                        for (var sb = 0; sb < 4 && !matched; ++sb) {
                            if (sa === sb) continue
                            var b1 = lo2 + suits[sb]
                            if (bInfo.cards[b1]) continue
                            if (comboMatchesQuery(b0, b1, q, bInfo)) matched = true
                        }
                    }
                }
                mask.push(matched)
            }
        }
        return mask
    }

    function filterComboList(combos, queryStr, boardList) {
        if (!combos) return []
        var q = String(queryStr || "").trim()
        if (q.length === 0) return combos
        var bInfo = parseBoardInfo(boardList || [])
        var out = []
        for (var i = 0; i < combos.length; ++i) {
            var cs = String(combos[i].combo || "")
            if (cs.length >= 4 && comboMatchesQuery(cs.substring(0, 2), cs.substring(2, 4), q, bInfo)) {
                out.push(combos[i])
            }
        }
        return out
    }

    function computeFilteredPanel(panel, mask, active, potType, queryStr, boardList) {
        if (!panel || !panel.summary) return { summary: [], cells: [], totalCombos: 0, aggPct: 0 }
        if (!active || !panel.cells || !mask || mask.length < 169) {
            return {
                summary: panel.summary,
                cells: panel.cells || [],
                totalCombos: Number(panel.totalCombos || 0),
                aggPct: panelAggPct(panel)
            }
        }
        var na = panel.summary.length
        var actW = []
        for (var a = 0; a < na; ++a) actW.push(0.0)
        var tot = 0.0
        var outCells = []
        var useExactCombos = (curStreet >= 0) && String(queryStr || "").trim().length > 0

        for (var i = 0; i < 169 && i < panel.cells.length; ++i) {
            var origCell = panel.cells[i]
            if (!mask[i]) {
                outCells.push(origCell)
                continue
            }
            if (useExactCombos) {
                var rawCombos = (potType >= 0) ? tr.explorerCombosForCellInPot(potType, i) : tr.explorerCombosForCell(i)
                var kept = filterComboList(rawCombos, queryStr, boardList)
                var cTot = 0.0
                var cAct = []
                for (var aa = 0; aa < na; ++aa) cAct.push(0.0)
                for (var ci = 0; ci < kept.length; ++ci) {
                    var rc = Number(kept[ci].reach || 0)
                    if (rc <= 1e-7) continue
                    cTot += rc
                    var cp = kept[ci].probs || []
                    for (var aj = 0; aj < na && aj < cp.length; ++aj) {
                        cAct[aj] += rc * Number(cp[aj] || 0)
                    }
                }
                var newProbs = []
                for (var ak = 0; ak < na; ++ak) {
                    newProbs.push(cTot > 1e-7 ? (cAct[ak] / cTot) : 0.0)
                }
                // Clone cell with suit-filtered probs & combo weight so matrix bars update accurately!
                var cloned = Object.assign({}, origCell, {
                    probs: newProbs,
                    combos: cTot,
                    reachPct: (origCell.combos > 1e-6) ? (Number(origCell.reachPct || 0) * (cTot / Number(origCell.combos))) : (cTot > 1e-6 ? 100.0 : 0.0)
                })
                outCells.push(cloned)
                if (cTot > 1e-6) {
                    tot += cTot
                    for (var am = 0; am < na; ++am) actW[am] += cAct[am] / 100.0
                }
            } else {
                outCells.push(origCell)
                var cw = Number(origCell.combos || 0)
                if (cw <= 1e-6 || !origCell.probs) continue
                tot += cw
                for (var j = 0; j < na && j < origCell.probs.length; ++j) {
                    actW[j] += cw * (Number(origCell.probs[j] || 0) / 100.0)
                }
            }
        }
        var outSum = []
        var agg = 0.0
        for (var k = 0; k < na; ++k) {
            var pct = tot > 1e-6 ? (100.0 * actW[k] / tot) : 0.0
            var orig = panel.summary[k]
            outSum.push({ label: orig.label, color: orig.color, pct: pct, index: orig.index, isTerminal: orig.isTerminal })
            var lbl = String(orig.label || "").toLowerCase()
            if (lbl.indexOf("fold") < 0 && lbl.indexOf("check") < 0 && lbl.indexOf("call") < 0) agg += pct
        }
        return { summary: outSum, cells: outCells, totalCombos: tot, aggPct: agg }
    }

    function cellAggPct(cell) {
        if (!cell || !cell.probs || !cell.labels) return 0.0
        var agg = 0.0
        for (var i = 0; i < cell.probs.length; ++i) {
            var lbl = String(cell.labels[i] || "").toLowerCase()
            if (lbl.indexOf("fold") < 0 && lbl.indexOf("check") < 0 && lbl.indexOf("call") < 0) {
                agg += Number(cell.probs[i] || 0)
            }
        }
        return agg
    }

    function panelAggPct(panel) {
        if (!panel || !panel.summary) return 0.0
        var agg = 0.0
        for (var i = 0; i < panel.summary.length; ++i) {
            var lbl = String(panel.summary[i].label || "").toLowerCase()
            if (lbl.indexOf("fold") < 0 && lbl.indexOf("check") < 0 && lbl.indexOf("call") < 0) {
                agg += Number(panel.summary[i].pct || 0)
            }
        }
        return agg
    }

    function deltaBgColor(delta, hasReach) {
        if (!hasReach) return "#12151D"
        var mag = Math.min(1.0, Math.abs(delta) / 60.0)
        if (Math.abs(delta) < 3.0) return "#1C222D"
        if (delta > 0) {
            // R (200bb) more aggressive -> coral/crimson
            return Qt.rgba(0.86, 0.24, 0.30, 0.22 + 0.68 * mag)
        }
        // R (200bb) more passive (checks/calls more) -> emerald/teal
        return Qt.rgba(0.14, 0.68, 0.48, 0.22 + 0.68 * mag)
    }

    onStChanged: {
        isolatedActionIdx = -1
        if (st && st.heroCell !== undefined && Number(st.heroCell) >= 0) {
            hoveredCellIdx = Number(st.heroCell)
        }
    }

    function cardBadgeSuitColor(cardStr) {
        if (!cardStr || cardStr.length < 2) return "#181C24"
        var s = cardStr.charAt(cardStr.length - 1)
        if (s === 's') return "#181C24"
        if (s === 'h') return "#DC2626"
        if (s === 'd') return "#2563EB"
        if (s === 'c') return "#15803D"
        return "#181C24"
    }
    property bool flopPickerOpen: false
    property string flopSearchText: ""
    property int flopTexFilter: 0  // 0=All, 1=Rainbow, 2=TwoTone, 3=Mono, 4=Paired, 5=Trips, 6=A-high, 7=K-high, 8=Low<=9, 9=Conn, 10=Broadway
    property var flopListCache: tr.getExplorerFlops()
    property var filteredFlops: computeFilteredFlops(flopListCache, flopSearchText, flopTexFilter)

    onCurPtChanged: flopListCache = tr.getExplorerFlops()
    onFlopPickerOpenChanged: {
        if (flopPickerOpen) {
            flopListCache = tr.getExplorerFlops()
            Qt.callLater(function() { flopSearchInput.forceActiveFocus(); flopSearchInput.selectAll() })
        }
    }

    Keys.onPressed: (event) => {
        if (flopSearchInput.activeFocus || rangeSearchInput.activeFocus) return
        if (event.key === Qt.Key_Slash && !isPlo4) {
            rangeSearchInput.forceActiveFocus()
            event.accepted = true
        } else if (event.key === Qt.Key_S && !isPlo4) {
            tr.swapExplorerStack(nlheStack === 200 ? 100 : 200)
            event.accepted = true
        } else if (event.key === Qt.Key_C && !isPlo4 && (curStreet >= 0 || isCompare)) {
            if (isCompare) {
                tr.swapExplorerStack(nlheStack)
            } else {
                tr.setExplorerComparePair(potTypeFor(100, Math.max(1, nlheSpot)),
                                          potTypeFor(200, Math.max(1, nlheSpot)))
            }
            event.accepted = true
        } else if (event.key === Qt.Key_B && !isPlo4 && (curStreet >= 0 || isCompare)) {
            flopPickerOpen = !flopPickerOpen
            event.accepted = true
        } else if (event.key === Qt.Key_M && !isPlo4 && !isCompare) {
            matrixViewMode = (matrixViewMode + 1) % 3
            event.accepted = true
        } else if (event.key === Qt.Key_D && !isPlo4 && isCompare) {
            deltaMode = !deltaMode
            event.accepted = true
        }
    }

    onVisibleChanged: {
        if (visible) root.forceActiveFocus()
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible
        context: Qt.WindowShortcut
        onActivated: {
            if (rangeSearchInput.activeFocus) {
                root.forceActiveFocus()
            } else if (flopPickerOpen) {
                flopPickerOpen = false
            } else if (isolatedActionIdx >= 0) {
                isolatedActionIdx = -1
            } else if (rangeFilterActive) {
                rangeSearchText = ""
            } else if (studio.explorerCanReturn) {
                studio.returnFromExplorer()
            }
        }
    }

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

    function potTypeFor(stackBb, spotIdx) {
        if (stackBb === 200) {
            if (spotIdx === 1) return 9
            if (spotIdx === 2) return 4
            if (spotIdx === 3) return 10
            return 9
        }
        if (spotIdx === 1) return 1
        if (spotIdx === 2) return 0
        if (spotIdx === 3) return 2
        return 1
    }

    function selectNlheContext(stackBb, spotIdx) {
        selectedCellIdx = -1
        flopPickerOpen = false
        if (spotIdx === 0) {
            tr.openExplorerPreflop(stackBb, 0)
        } else {
            tr.setExplorerPotType(potTypeFor(stackBb, spotIdx))
        }
    }

    function flopMatchesToken(item, rawTok) {
        var tok = rawTok.trim().toLowerCase()
        if (!tok) return true
        var neg = false
        if (tok.charAt(0) === '!' || tok.charAt(0) === '-') {
            neg = true
            tok = tok.substring(1)
            if (!tok) return true
        }
        var bStr = String(item.label || "")
        var r0 = Number(item.r0 !== undefined ? item.r0 : 0)
        var r1 = Number(item.r1 !== undefined ? item.r1 : 0)
        var r2 = Number(item.r2 !== undefined ? item.r2 : 0)
        var tex = Number(item.tex !== undefined ? item.tex : 0)       // 0=rb, 1=tt, 2=mono
        var paired = Number(item.paired !== undefined ? item.paired : 0) // 0=no, 1=pair, 2=trips
        var conn = Boolean(item.conn)
        var bw = Boolean(item.bw)
        var wheel = Boolean(item.wheel)

        var ok = false
        if (tok === "rb" || tok === "rainbow" || tok === "r") ok = (tex === 0)
        else if (tok === "tt" || tok === "twotone" || tok === "2t" || tok === "fd") ok = (tex === 1)
        else if (tok === "mono" || tok === "monotone" || tok === "m") ok = (tex === 2)
        else if (tok === "paired" || tok === "pair" || tok === "p") ok = (paired >= 1)
        else if (tok === "trips" || tok === "trip" || tok === "t") ok = (paired === 2)
        else if (tok === "unpaired" || tok === "up") ok = (paired === 0)
        else if (tok === "conn" || tok === "connected") ok = conn
        else if (tok === "bw" || tok === "broadway") ok = bw
        else if (tok === "wheel") ok = wheel
        else if (tok === "dry") ok = (tex === 0 && paired === 0 && !conn)
        else if (tok === "wet") ok = (tex >= 1 && conn)
        else if (tok === "low") ok = (r0 <= 7)                 // 9-high or lower
        else if (tok === "mid") ok = (r0 >= 8 && r0 <= 10)     // T..Q high
        else if (tok === "high") ok = (r0 >= 11)               // K or A high
        else if (tok === "ahigh" || tok === "a-high" || tok === "ace") ok = (r0 === 12)
        else if (tok === "khigh" || tok === "k-high" || tok === "king") ok = (r0 === 11)
        else if (tok === "qhigh" || tok === "q-high" || tok === "queen") ok = (r0 === 10)
        else if (tok === "jhigh" || tok === "j-high" || tok === "jack") ok = (r0 === 9)
        else if (tok === "thigh" || tok === "t-high" || tok === "ten") ok = (r0 === 8)
        else {
            var ranksStr = (bStr.charAt(0) + bStr.charAt(2) + bStr.charAt(4)).toUpperCase()
            var fullUpper = bStr.toUpperCase()
            var cleaned = tok.replace(/\*/g, "").toUpperCase()
            var suffixTex = -1
            if (cleaned.length >= 2 && /^[2-9TJQKA]+(RB|TT|FD|MONO|R|M)$/.test(cleaned)) {
                var m = cleaned.match(/^([2-9TJQKA]+)(RB|TT|FD|MONO|R|M)$/)
                if (m) {
                    cleaned = m[1]
                    var sf = m[2]
                    suffixTex = (sf === "R" || sf === "RB") ? 0 : ((sf === "M" || sf === "MONO") ? 2 : 1)
                }
            }
            if (/^[2-9TJQKA]{1,3}$/.test(cleaned)) {
                var avail = [ranksStr.charAt(0), ranksStr.charAt(1), ranksStr.charAt(2)]
                ok = true
                for (var ci = 0; ci < cleaned.length; ++ci) {
                    var pos = avail.indexOf(cleaned.charAt(ci))
                    if (pos < 0) { ok = false; break }
                    avail.splice(pos, 1)
                }
                if (ok && suffixTex >= 0) ok = (tex === suffixTex)
            } else {
                ok = (fullUpper.indexOf(tok.toUpperCase()) >= 0 || ranksStr.indexOf(tok.toUpperCase()) >= 0)
            }
        }
        return neg ? !ok : ok
    }

    function computeFilteredFlops(list, query, texFilter) {
        if (!list || list.length === 0) return []
        var q = String(query || "").trim()
        var exactIdx = (q.length >= 3) ? tr.resolveFlopQuery(q) : -1

        var orGroups = []
        if (q.length > 0) {
            var parts = q.split(",")
            for (var pi = 0; pi < parts.length; ++pi) {
                var toks = parts[pi].trim().split(/\s+/).filter(function(s) { return s.length > 0 })
                if (toks.length > 0) orGroups.push(toks)
            }
        }

        var out = []
        var exactItem = null
        for (var i = 0; i < list.length; ++i) {
            var it = list[i]
            var idx = Number(it.idx)
            var tex = Number(it.tex !== undefined ? it.tex : 0)
            var paired = Number(it.paired !== undefined ? it.paired : 0)
            var r0 = Number(it.r0 !== undefined ? it.r0 : 0)

            if (texFilter === 1 && tex !== 0) continue
            if (texFilter === 2 && tex !== 1) continue
            if (texFilter === 3 && tex !== 2) continue
            if (texFilter === 4 && paired < 1) continue
            if (texFilter === 5 && paired !== 2) continue
            if (texFilter === 6 && r0 !== 12) continue
            if (texFilter === 7 && r0 !== 11) continue
            if (texFilter === 8 && r0 > 7) continue
            if (texFilter === 9 && !Boolean(it.conn)) continue
            if (texFilter === 10 && !Boolean(it.bw)) continue

            if (idx === exactIdx) {
                exactItem = it
                continue
            }
            if (orGroups.length > 0) {
                var matchedAny = false
                for (var g = 0; g < orGroups.length; ++g) {
                    var allToks = true
                    for (var t = 0; t < orGroups[g].length; ++t) {
                        if (!flopMatchesToken(it, orGroups[g][t])) { allToks = false; break }
                    }
                    if (allToks) { matchedAny = true; break }
                }
                if (!matchedAny) continue
            }
            out.push(it)
        }
        if (exactItem) out.unshift(exactItem)
        return out
    }

    Component.onCompleted: {
        if (!isPlo4 && (!st || !st.primary) && !isCompare) {
            tr.openExplorer(-1, -1, false)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // =====================================================================
        // 1. UNIFIED 2-TIER TAB HEADER:
        //    Row 1: [← Trainer] | Game Tabs (NLHE | PLO4) | Stack Tabs (100bb | 200bb | Compare)
        //    Row 2: Spot Tabs (Preflop | SRP | 3BP | 4BP) | Board Picker | Telemetry
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: isPlo4 ? 46 : 86
            radius: 10
            color: Theme.bgSurface
            border.color: Theme.borderSubtle
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // TIER 1: Game & Stack Depth Tabs
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    spacing: 12

                    // Back to Trainer button (when deep-linked from Trainer)
                    Rectangle {
                        visible: studio.explorerCanReturn
                        Layout.preferredHeight: 28
                        Layout.preferredWidth: backLbl.implicitWidth + 16
                        radius: 6
                        color: backMa.containsMouse ? "#1D4ED8" : "#1E3A5F"
                        border.color: "#3B82F6"
                        border.width: 1
                        Text {
                            id: backLbl
                            anchors.centerIn: parent
                            text: "← Trainer [Esc]"
                            color: "#DBEAFE"
                            font.pixelSize: 11
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: backMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: studio.returnFromExplorer()
                        }
                    }

                    // Game Tabs: NLHE | PLO4
                    Row {
                        Layout.preferredWidth: implicitWidth
                        Layout.fillHeight: true
                        spacing: 2
                        Repeater {
                            model: [
                                { id: 0, lbl: "NLHE" },
                                { id: 1, lbl: "PLO4" }
                            ]
                            Item {
                                id: gameTab
                                required property var modelData
                                height: parent.height
                                width: gLbl.implicitWidth + 24
                                property bool active: studio.explorerGame === gameTab.modelData.id
                                Text {
                                    id: gLbl
                                    anchors.centerIn: parent
                                    text: gameTab.modelData.lbl
                                    color: gameTab.active ? "#FFFFFF" : Theme.textMuted
                                    font.pixelSize: 13
                                    font.weight: gameTab.active ? Font.Bold : Font.Medium
                                }
                                Rectangle {
                                    visible: gameTab.active
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                    height: 3; radius: 1
                                    color: gameTab.modelData.id === 1 ? "#A78BFA" : Theme.accentHover
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.flopPickerOpen = false
                                        studio.explorerGame = gameTab.modelData.id
                                        if (gameTab.modelData.id === 0 && (!tr.explorerState || (!tr.explorerState.primary && !tr.explorerState.right))) {
                                            tr.openExplorer(-1, -1, false)
                                        } else if (gameTab.modelData.id === 1) {
                                            plo4Ex.ensureLoaded()
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle { visible: !isPlo4; Layout.preferredWidth: 1; Layout.preferredHeight: 22; color: Theme.borderDefault }

                    // Stack Depth Tabs: 100bb | 200bb | Compare 100 vs 200 (preserves exact board, line & selected hand!)
                    Row {
                        visible: !isPlo4
                        Layout.preferredWidth: implicitWidth
                        Layout.fillHeight: true
                        spacing: 4
                        Repeater {
                            model: [
                                { key: "100", lbl: "100bb", stack: 100, cmp: false },
                                { key: "200", lbl: "200bb", stack: 200, cmp: false },
                                { key: "cmp", lbl: "Compare 100 vs 200", stack: 0, cmp: true }
                            ]
                            Item {
                                id: stTab
                                required property var modelData
                                height: parent.height
                                width: stTabLbl.implicitWidth + 24
                                property bool active: stTab.modelData.cmp
                                                      ? isCompare
                                                      : (!isCompare && nlheStack === stTab.modelData.stack)
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.topMargin: 6
                                    anchors.bottomMargin: 6
                                    radius: 6
                                    color: stTab.active
                                           ? (stTab.modelData.cmp ? "#78350F" : "#115E59")
                                           : (stTabMa.containsMouse ? Theme.bgElevated : "transparent")
                                    border.color: stTab.active
                                                  ? (stTab.modelData.cmp ? "#F59E0B" : "#2DD4BF")
                                                  : "transparent"
                                    border.width: 1
                                }
                                Text {
                                    id: stTabLbl
                                    anchors.centerIn: parent
                                    text: stTab.modelData.lbl
                                    color: stTab.active ? "#FFFFFF" : Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    font.weight: stTab.active ? Font.Bold : Font.Medium
                                }
                                Rectangle {
                                    visible: stTab.active
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                    height: 3; radius: 1
                                    color: stTab.modelData.cmp ? "#F59E0B" : "#2DD4BF"
                                }
                                MouseArea {
                                    id: stTabMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.forceActiveFocus()
                                        if (stTab.modelData.cmp) {
                                            var lpt = potTypeFor(100, Math.max(1, nlheSpot))
                                            var rpt = potTypeFor(200, Math.max(1, nlheSpot))
                                            tr.setExplorerComparePair(lpt, rpt)
                                        } else {
                                            tr.swapExplorerStack(stTab.modelData.stack)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Hotkey hint (NLHE)
                    Text {
                        visible: !isPlo4
                        text: "[S] Flip 100↔200  ·  [C] Compare"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                    }

                    // PLO4 hint when in PLO4 mode
                    Text {
                        visible: isPlo4
                        text: "PLO4 100bb · Monker 5k Preflop + 150-Flop Postflop + Cached Runouts"
                        color: Theme.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                }

                Rectangle { visible: !isPlo4; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.borderSubtle }

                // TIER 2: Spot Tabs + Board Picker + Live Pot/Eff/SPR (NLHE)
                RowLayout {
                    visible: !isPlo4
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    spacing: 10

                    // Spot Tabs: Preflop | SRP | 3BP | 4BP
                    Row {
                        Layout.preferredWidth: implicitWidth
                        spacing: 4
                        Repeater {
                            model: [
                                { id: 0, lbl: "Preflop" },
                                { id: 1, lbl: "SRP" },
                                { id: 2, lbl: "3BP" },
                                { id: 3, lbl: "4BP" }
                            ]
                            Rectangle {
                                id: spotTab
                                required property var modelData
                                height: 26
                                width: spLbl.implicitWidth + 18
                                radius: 6
                                property bool active: !isCompare && nlheSpot === spotTab.modelData.id
                                color: spotTab.active ? Theme.accent : Theme.bgElevated
                                border.color: spotTab.active ? Theme.accentHover : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: spLbl
                                    anchors.centerIn: parent
                                    text: spotTab.modelData.lbl
                                    color: spotTab.active ? "#FFFFFF" : Theme.textSecondary
                                    font.pixelSize: 11
                                    font.weight: spotTab.active ? Font.Bold : Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: selectNlheContext(nlheStack, spotTab.modelData.id)
                                }
                            }
                        }
                    }

                    // Flop Picker trigger pill (NLHE postflop)
                    Rectangle {
                        visible: curStreet >= 0 || isCompare
                        Layout.preferredHeight: 28
                        Layout.preferredWidth: fpRow.implicitWidth + 18
                        radius: 6
                        color: flopPickerOpen ? "#1E3A5F" : Theme.bgCanvas
                        border.color: flopPickerOpen ? "#3B82F6" : Theme.borderDefault
                        border.width: 1
                        Row {
                            id: fpRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                text: "Board [B]:"
                                color: Theme.textMuted
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Row {
                                spacing: 3
                                anchors.verticalCenter: parent.verticalCenter
                                Repeater {
                                    model: st.boardList || []
                                    Rectangle {
                                        width: 24; height: 20; radius: 4
                                        color: Theme.bgElevated
                                        border.color: suitColor(modelData)
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: (modelData ? modelData.charAt(0) : "") + suitSymbol(modelData)
                                            color: suitColor(modelData)
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }
                            }
                            Text {
                                text: flopPickerOpen ? "▲" : "▼"
                                color: Theme.textMuted
                                font.pixelSize: 9
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: flopPickerOpen = !flopPickerOpen
                        }
                    }

                    // Search Input + Quick Filter Chips (hotkey: [/])
                    TextField {
                        id: rangeSearchInput
                        Layout.preferredWidth: 210
                        Layout.preferredHeight: 28
                        placeholderText: "Monker: q5:qs, AK:Ah, JJ+:s, (A*,K*):!s, A^, :tp, :fd [/]"
                        text: rangeSearchText
                        onTextChanged: rangeSearchText = text
                        color: Theme.textPrimary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        leftPadding: 8
                        rightPadding: rangeFilterActive ? 24 : 8
                        background: Rectangle {
                            radius: 6
                            color: Theme.bgCanvas
                            border.color: rangeSearchInput.activeFocus ? "#38BDF8" : (rangeFilterActive ? "#2DD4BF" : Theme.borderSubtle)
                            border.width: 1
                        }
                        Keys.onEscapePressed: root.forceActiveFocus()
                        Keys.onReturnPressed: root.forceActiveFocus()

                        Text {
                            visible: rangeFilterActive
                            anchors.right: parent.right
                            anchors.rightMargin: 7
                            anchors.verticalCenter: parent.verticalCenter
                            text: "✕"
                            color: Theme.textMuted
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -4
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { rangeSearchText = ""; root.forceActiveFocus() }
                            }
                        }
                    }

                    // Dynamic 1-click quick filter chips
                    Row {
                        Layout.preferredWidth: implicitWidth
                        spacing: 3
                        property string topRankChip: (st.boardList && st.boardList.length > 0 && st.boardList[0].length > 0)
                                                     ? (st.boardList[0].charAt(0) + "x") : "Ax"
                        Repeater {
                            model: [
                                parent.topRankChip, "pp", "Ax", ":op", ":tp", ":fd", ":sd", ":air"
                            ]
                            Rectangle {
                                id: qChip
                                required property var modelData
                                height: 22; width: qcLbl.implicitWidth + 10; radius: 4
                                property bool active: rangeSearchText.trim().toLowerCase() === String(qChip.modelData).toLowerCase()
                                color: qChip.active ? "#115E59" : Theme.bgCanvas
                                border.color: qChip.active ? "#2DD4BF" : Theme.borderSubtle
                                border.width: 1
                                Text {
                                    id: qcLbl
                                    anchors.centerIn: parent
                                    text: String(qChip.modelData)
                                    color: qChip.active ? "#FFFFFF" : Theme.textMuted
                                    font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.forceActiveFocus()
                                        rangeSearchText = qChip.active ? "" : String(qChip.modelData)
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Live Pot / Stack / SPR telemetry
                    Row {
                        visible: Boolean(activePanel.loaded)
                        Layout.preferredWidth: implicitWidth
                        spacing: 10
                        Text {
                            text: String(activePanel.actingPos || "")
                            color: "#93C5FD"
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.Bold
                        }
                        Text {
                            text: "Pot " + Number(activePanel.potBb || 0).toFixed(1) + "bb"
                            color: Theme.textPrimary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: "Eff " + Number(activePanel.stackBb || 0).toFixed(1) + "bb"
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                        Text {
                            text: "SPR " + Number(activePanel.spr || 0).toFixed(2)
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }

        // =====================================================================
        // 2. PLO4 EMBEDDED WORKSPACE (when Game == PLO4)
        // =====================================================================
        Plo4ExplorerView {
            visible: isPlo4
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        // =====================================================================
        // 3. NLHE FULL-PAGE WORKSPACE (when Game == NLHE)
        // =====================================================================
        ColumnLayout {
            visible: !isPlo4
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            // 3a. Fast 1,755-Flop Search & Syntax Browser Drawer (virtualized GridView)
            Rectangle {
                visible: flopPickerOpen
                Layout.fillWidth: true
                Layout.preferredHeight: 270
                radius: 10
                color: Theme.bgSurface
                border.color: "#3B82F6"
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        TextField {
                            id: flopSearchInput
                            Layout.preferredWidth: 310
                            Layout.preferredHeight: 28
                            placeholderText: "Flop / syntax: AhKh2d, K72r, A* tt, low conn, 77*, !paired [Enter]"
                            text: flopSearchText
                            onTextChanged: flopSearchText = text
                            onAccepted: {
                                var exact = tr.resolveFlopQuery(flopSearchText)
                                if (exact >= 0) {
                                    selectedCellIdx = -1
                                    flopPickerOpen = false
                                    tr.setExplorerFlop(exact)
                                } else if (filteredFlops.length > 0) {
                                    selectedCellIdx = -1
                                    flopPickerOpen = false
                                    tr.setExplorerFlop(Number(filteredFlops[0].idx))
                                }
                            }
                            color: Theme.textPrimary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            background: Rectangle {
                                radius: 6
                                color: Theme.bgCanvas
                                border.color: flopSearchInput.activeFocus ? "#38BDF8" : Theme.borderSubtle
                            }
                        }
                        Rectangle {
                            visible: flopSearchText.length > 0 || flopTexFilter !== 0
                            height: 26; width: 48; radius: 5
                            color: Theme.bgElevated; border.color: Theme.borderSubtle
                            Text { anchors.centerIn: parent; text: "Clear"; color: Theme.textSecondary; font.pixelSize: 10; font.weight: Font.Bold }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: { flopSearchText = ""; flopTexFilter = 0 }
                            }
                        }
                        Rectangle {
                            visible: filteredFlops.length > 0
                            height: 26; width: rndFlopLbl.implicitWidth + 16; radius: 5
                            color: rndFlopMa.containsMouse ? "#1E3A5F" : Theme.bgElevated
                            border.color: "#38BDF8"; border.width: 1
                            Text {
                                id: rndFlopLbl; anchors.centerIn: parent
                                text: "🎲 Random"
                                color: "#93C5FD"; font.pixelSize: 10; font.weight: Font.Bold
                            }
                            MouseArea {
                                id: rndFlopMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (filteredFlops.length > 0) {
                                        var ri = Math.floor(Math.random() * filteredFlops.length)
                                        selectedCellIdx = -1
                                        flopPickerOpen = false
                                        tr.setExplorerFlop(Number(filteredFlops[ri].idx))
                                    }
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: filteredFlops.length + " / " + flopListCache.length + " flops  ·  Enter to load top match"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { id: 0,  lbl: "All" },
                                { id: 1,  lbl: "Rainbow" },
                                { id: 2,  lbl: "Two-Tone" },
                                { id: 3,  lbl: "Monotone" },
                                { id: 4,  lbl: "Paired" },
                                { id: 5,  lbl: "Trips" },
                                { id: 6,  lbl: "A-high" },
                                { id: 7,  lbl: "K-high" },
                                { id: 8,  lbl: "Low ≤9" },
                                { id: 9,  lbl: "Connected" },
                                { id: 10, lbl: "Broadway" }
                            ]
                            Rectangle {
                                height: 24
                                width: tfLbl.implicitWidth + 14
                                radius: 5
                                color: flopTexFilter === modelData.id ? Theme.accent : Theme.bgElevated
                                border.color: flopTexFilter === modelData.id ? Theme.accentHover : Theme.borderSubtle
                                Text {
                                    id: tfLbl
                                    anchors.centerIn: parent
                                    text: modelData.lbl
                                    color: flopTexFilter === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: flopTexFilter = modelData.id
                                }
                            }
                        }
                    }

                    GridView {
                        id: flopGridView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        cellWidth: 84
                        cellHeight: 34
                        model: root.filteredFlops
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            width: flopGridView.cellWidth
                            height: flopGridView.cellHeight
                            property string bStr: String(modelData.label || "")
                            property int fIdx: Number(modelData.idx || 0)
                            property bool cur: Number(st.flopIdx) === fIdx
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 3
                                radius: 6
                                color: cur ? "#1D4ED8" : (fpItemMa.containsMouse ? "#1E293B" : Theme.bgElevated)
                                border.color: cur ? "#60A5FA" : (fpItemMa.containsMouse ? "#38BDF8" : "#2F9E66")
                                border.width: 1
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 2
                                    Repeater {
                                        model: bStr.length >= 6 ? [
                                            bStr.substring(0, 2),
                                            bStr.substring(2, 4),
                                            bStr.substring(4, 6)
                                        ] : []
                                        Text {
                                            text: modelData.charAt(0) + suitSymbol(modelData)
                                            color: cur ? "#FFFFFF" : suitColor(modelData)
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                        }
                                    }
                                }
                                MouseArea {
                                    id: fpItemMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        selectedCellIdx = -1
                                        flopPickerOpen = false
                                        tr.setExplorerFlop(fIdx)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 3b. Breadcrumb Trail + Action Frequency Cards / Stacked Multi-Stack Compare Bars
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: isCompare ? 132 : (Boolean(st.awaitingRunout) ? 168 : 84)
                radius: 10
                color: Theme.bgSurface
                border.color: Theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    // Breadcrumbs + Compare Pair Selectors
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        // Breadcrumb trail (plain Row — Qt 6.4 safe)
                        Row {
                            Layout.preferredWidth: implicitWidth
                            spacing: 4
                            Repeater {
                                model: activePanel.breadcrumbs || []
                                Row {
                                    spacing: 4
                                    Text {
                                        visible: index > 0
                                        text: "›"
                                        color: Theme.textMuted
                                        font.pixelSize: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Rectangle {
                                        id: bcPill
                                        height: 24
                                        width: bcLbl.implicitWidth + 14
                                        radius: 5
                                        property bool isLast: index === ((activePanel.breadcrumbs || []).length - 1)
                                        color: bcPill.isLast ? Theme.accent : (modelData.isStreetHead ? "#1E3A5F" : Theme.bgElevated)
                                        border.color: bcPill.isLast ? Theme.accentHover : Theme.borderSubtle
                                        Text {
                                            id: bcLbl
                                            anchors.centerIn: parent
                                            text: modelData.label || ""
                                            color: bcPill.isLast ? "#FFFFFF" : Theme.textPrimary
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                            font.weight: bcPill.isLast ? Font.Bold : Font.Medium
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                selectedCellIdx = -1
                                                tr.explorerJumpBreadcrumb(index)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        // Compare L vs R spot pickers
                        Row {
                            visible: isCompare
                            Layout.preferredWidth: implicitWidth
                            spacing: 4
                            Text { text: "L:"; color: "#60A5FA"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                            Repeater {
                                model: [
                                    { pt: 1, lbl: "100 SRP" }, { pt: 9, lbl: "200 SRP" },
                                    { pt: 0, lbl: "100 3BP" }, { pt: 4, lbl: "200 3BP" },
                                    { pt: 2, lbl: "100 4BP" }, { pt: 10, lbl: "200 4BP" }
                                ]
                                Rectangle {
                                    height: 22; width: lcLbl.implicitWidth + 10; radius: 4
                                    property bool sel: Number(st.leftPt) === modelData.pt
                                    color: sel ? "#1E3A5F" : Theme.bgCanvas
                                    border.color: sel ? "#3B82F6" : Theme.borderSubtle
                                    Text { id: lcLbl; anchors.centerIn: parent; text: modelData.lbl; color: sel ? "#93C5FD" : Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold }
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tr.setExplorerComparePair(modelData.pt, Number(st.rightPt)) }
                                }
                            }
                            Text { text: "vs R:"; color: "#FBBF24"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                            Repeater {
                                model: [
                                    { pt: 1, lbl: "100 SRP" }, { pt: 9, lbl: "200 SRP" },
                                    { pt: 0, lbl: "100 3BP" }, { pt: 4, lbl: "200 3BP" },
                                    { pt: 2, lbl: "100 4BP" }, { pt: 10, lbl: "200 4BP" }
                                ]
                                Rectangle {
                                    height: 22; width: rcLbl.implicitWidth + 10; radius: 4
                                    property bool sel: Number(st.rightPt) === modelData.pt
                                    color: sel ? "#452C12" : Theme.bgCanvas
                                    border.color: sel ? "#F59E0B" : Theme.borderSubtle
                                    Text { id: rcLbl; anchors.centerIn: parent; text: modelData.lbl; color: sel ? "#FDE68A" : Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold }
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tr.setExplorerComparePair(Number(st.leftPt), modelData.pt) }
                                }
                            }
                            Rectangle { width: 1; height: 18; color: Theme.borderDefault; anchors.verticalCenter: parent.verticalCenter }
                            Rectangle {
                                height: 22; width: dmLbl.implicitWidth + 14; radius: 4
                                color: deltaMode ? "#7C2D12" : Theme.bgCanvas
                                border.color: deltaMode ? "#FB923C" : Theme.borderSubtle
                                Text {
                                    id: dmLbl
                                    anchors.centerIn: parent
                                    text: deltaMode ? "Δ Heatmap: ON [D]" : "Δ Heatmap [D]"
                                    color: deltaMode ? "#FFEDD5" : Theme.textSecondary
                                    font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { root.forceActiveFocus(); deltaMode = !deltaMode }
                                }
                            }
                        }
                    }

                    // STACKED MULTI-STACK FREQUENCY COMPARISON BARS (Compare mode)
                    Column {
                        visible: isCompare && !Boolean(st.awaitingRunout)
                        Layout.fillWidth: true
                        spacing: 4

                        // L Stack Bar (e.g. 100bb) — recalculates live when search filter is active!
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            Text {
                                Layout.preferredWidth: 118
                                text: "L · " + String((st.left && st.left.potName) ? st.left.potName : "").split("(")[0].trim()
                                      + (rangeFilterActive ? (" [" + filtLeft.totalCombos.toFixed(0) + "c]") : "")
                                color: "#60A5FA"
                                font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 20; radius: 4; color: Theme.bgCanvas; clip: true
                                border.color: rangeFilterActive ? "#2DD4BF" : "#1E3A5F"; border.width: 1
                                Row {
                                    anchors.fill: parent
                                    Repeater {
                                        model: filtLeft.summary || []
                                        Rectangle {
                                            height: parent.height
                                            width: parent.width * Math.max(0, Number(modelData.pct || 0) / 100.0)
                                            color: modelData.color || Theme.accent
                                            clip: true
                                            Text {
                                                visible: parent.width >= 54
                                                anchors.centerIn: parent
                                                text: (modelData.label || "") + " " + Number(modelData.pct || 0).toFixed(1) + "%"
                                                color: "#FFFFFF"
                                                font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                            }
                                        }
                                    }
                                }
                            }
                            Text {
                                Layout.preferredWidth: 74
                                horizontalAlignment: Text.AlignRight
                                text: "Agg " + Number(filtLeft.aggPct || 0).toFixed(1) + "%"
                                color: "#93C5FD"
                                font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                        }

                        // R Stack Bar (e.g. 200bb) — stacked directly underneath for instant visual comparison!
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            Text {
                                Layout.preferredWidth: 118
                                text: "R · " + String((st.right && st.right.potName) ? st.right.potName : "").split("(")[0].trim()
                                      + (rangeFilterActive ? (" [" + filtRight.totalCombos.toFixed(0) + "c]") : "")
                                color: "#FBBF24"
                                font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 20; radius: 4; color: Theme.bgCanvas; clip: true
                                border.color: rangeFilterActive ? "#2DD4BF" : "#78350F"; border.width: 1
                                Row {
                                    anchors.fill: parent
                                    Repeater {
                                        model: filtRight.summary || []
                                        Rectangle {
                                            height: parent.height
                                            width: parent.width * Math.max(0, Number(modelData.pct || 0) / 100.0)
                                            color: modelData.color || Theme.accent
                                            clip: true
                                            Text {
                                                visible: parent.width >= 54
                                                anchors.centerIn: parent
                                                text: (modelData.label || "") + " " + Number(modelData.pct || 0).toFixed(1) + "%"
                                                color: "#FFFFFF"
                                                font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                            }
                                        }
                                    }
                                }
                            }
                            Text {
                                Layout.preferredWidth: 74
                                horizontalAlignment: Text.AlignRight
                                property real dAgg: Number(filtRight.aggPct || 0) - Number(filtLeft.aggPct || 0)
                                text: "Δ " + (dAgg >= 0 ? "+" : "") + dAgg.toFixed(1) + "%"
                                color: dAgg > 1.0 ? "#F87171" : (dAgg < -1.0 ? "#34D399" : Theme.textSecondary)
                                font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                        }

                        // Clickable action step pills (left-click steps tree; right-click / Shift+click isolates sizing range)
                        Flow {
                            width: parent.width
                            spacing: 5
                            Repeater {
                                model: filtRight.summary || []
                                Rectangle {
                                    id: cmpActPill
                                    required property var modelData
                                    required property int index
                                    property bool isIso: isolatedActionIdx === cmpActPill.index
                                    height: 22; width: capLbl.implicitWidth + 14; radius: 4
                                    color: cmpActPill.isIso ? "#1E293B" : Theme.bgCanvas
                                    border.color: cmpActPill.isIso ? "#FFFFFF" : (cmpActPill.modelData.isTerminal ? Theme.borderSubtle : (cmpActPill.modelData.color || Theme.borderDefault))
                                    border.width: cmpActPill.isIso ? 2 : 1
                                    opacity: (isolatedActionIdx >= 0 && !cmpActPill.isIso) ? 0.42 : (cmpActPill.modelData.isTerminal ? 0.65 : 1.0)
                                    Text {
                                        id: capLbl
                                        anchors.centerIn: parent
                                        text: (cmpActPill.modelData.label || "") + " " + Number(cmpActPill.modelData.pct || 0).toFixed(1) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            if (mouse.button === Qt.RightButton || (mouse.modifiers & Qt.ShiftModifier)) {
                                                isolatedActionIdx = (isolatedActionIdx === cmpActPill.index) ? -1 : cmpActPill.index
                                            } else if (!cmpActPill.modelData.isTerminal) {
                                                isolatedActionIdx = -1
                                                selectedCellIdx = -1
                                                tr.explorerTakeAction(cmpActPill.modelData.index)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Action Legend Pills + Matrix View Mode Toggle (Single mode)
                    Flow {
                        visible: !isCompare && !Boolean(st.awaitingRunout)
                        Layout.fillWidth: true
                        spacing: 6
                        property var actEvs: actionRangeEvs(filtPrimary)

                        // Matrix View Mode segmented pills: Strategy | EV | EV Δ [M]
                        Row {
                            visible: curStreet >= 0
                            spacing: 2
                            Repeater {
                                model: [
                                    { id: 0, lbl: "Strategy" },
                                    { id: 1, lbl: "EV" },
                                    { id: 2, lbl: "EV Δ" }
                                ]
                                Rectangle {
                                    height: 28; width: vmLbl.implicitWidth + 14; radius: 6
                                    color: matrixViewMode === modelData.id ? "#1D4ED8" : Theme.bgCanvas
                                    border.color: matrixViewMode === modelData.id ? "#60A5FA" : Theme.borderSubtle
                                    border.width: 1
                                    Text {
                                        id: vmLbl; anchors.centerIn: parent
                                        text: modelData.lbl
                                        color: matrixViewMode === modelData.id ? "#FFFFFF" : Theme.textSecondary
                                        font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: matrixViewMode = modelData.id
                                    }
                                }
                            }
                        }

                        Rectangle {
                            visible: rangeFilterActive
                            height: 28; width: fBadge.implicitWidth + 14; radius: 6
                            color: "#115E59"; border.color: "#2DD4BF"; border.width: 1
                            Text {
                                id: fBadge
                                anchors.centerIn: parent
                                text: "FILTERED · " + Number(filtPrimary.totalCombos || 0).toFixed(1) + "c"
                                color: "#FFFFFF"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                        }
                        Rectangle {
                            id: isoBadge
                            property var info: isolatedActionInfo(filtPrimary, isolatedActionIdx)
                            visible: info !== null
                            height: 28; width: isoBadgeTxt.implicitWidth + 16; radius: 6
                            color: "#1E293B"
                            border.color: info ? info.color : "#38BDF8"
                            border.width: 1.5
                            Text {
                                id: isoBadgeTxt
                                anchors.centerIn: parent
                                text: isoBadge.info
                                      ? ((matrixViewMode === 2 ? "EV Δ: " : "ISOLATED: ") + isoBadge.info.label + " · " + isoBadge.info.combos.toFixed(1) + "c  ✕")
                                      : ""
                                color: "#FFFFFF"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: isolatedActionIdx = -1
                            }
                        }
                        Repeater {
                            model: filtPrimary.summary || []
                            Rectangle {
                                id: actPill
                                required property var modelData
                                required property int index
                                property bool isIso: isolatedActionIdx === actPill.index
                                property var rangeEv: (parent.actEvs && actPill.index < parent.actEvs.length) ? parent.actEvs[actPill.index] : null
                                height: 28
                                width: apRow.implicitWidth + 18
                                radius: 6
                                color: actPill.isIso ? "#1E293B" : (apMa.containsMouse ? "#1E293B" : Theme.bgCanvas)
                                border.color: actPill.isIso ? "#FFFFFF" : (actPill.modelData.isTerminal ? Theme.borderSubtle : (actPill.modelData.color || Theme.borderDefault))
                                border.width: actPill.isIso ? 2 : 1
                                opacity: (isolatedActionIdx >= 0 && !actPill.isIso) ? 0.42 : (actPill.modelData.isTerminal ? 0.65 : 1.0)

                                Row {
                                    id: apRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Rectangle {
                                        width: 9; height: 9; radius: 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: actPill.modelData.color || Theme.accent
                                    }
                                    Text {
                                        text: (actPill.modelData.label || "") + " " + Number(actPill.modelData.pct || 0).toFixed(1) + "%"
                                        color: Theme.textPrimary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: actPill.rangeEv !== null
                                        text: actPill.rangeEv !== null ? (Number(actPill.rangeEv).toFixed(1) + "bb") : ""
                                        color: "#93C5FD"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        font.weight: Font.DemiBold
                                    }
                                }
                                MouseArea {
                                    id: apMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        if (mouse.button === Qt.RightButton || (mouse.modifiers & Qt.ShiftModifier)) {
                                            isolatedActionIdx = (isolatedActionIdx === actPill.index) ? -1 : actPill.index
                                        } else if (!actPill.modelData.isTerminal) {
                                            isolatedActionIdx = -1
                                            selectedCellIdx = -1
                                            tr.explorerTakeAction(actPill.modelData.index)
                                        }
                                    }
                                }
                            }
                        }
                        Text {
                            visible: isolatedActionIdx < 0 && (filtPrimary.summary || []).length > 0
                            height: 28
                            verticalAlignment: Text.AlignVCenter
                            text: matrixViewMode === 2
                                  ? "EV Δ: Best Bet vs Check/Call (right-click sizing to compare)"
                                  : "Right-click action to isolate · [M] EV/Δ"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 9
                        }
                    }

                    // 4x13 Suit-Row Runout Grid (when at Turn/River exit)
                    Column {
                        visible: Boolean(st.awaitingRunout)
                        spacing: 3
                        Text {
                            text: "Pick " + (st.nextRunoutStreet || "Turn") + " card  (green = cached instant load · dark = live GPU solve)"
                            color: Theme.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Repeater {
                            model: [3, 2, 1, 0]  // Spades, Hearts, Diamonds, Clubs
                            Row {
                                id: suitRow
                                required property int modelData
                                spacing: 3
                                Repeater {
                                    model: 13
                                    Rectangle {
                                        property int rIdx: 12 - index
                                        property int cId: rIdx * 4 + suitRow.modelData
                                        property var cardObj: {
                                            var arr = st.runoutCards || []
                                            for (var i = 0; i < arr.length; ++i) {
                                                if (Number(arr[i].id) === cId) return arr[i]
                                            }
                                            return null
                                        }
                                        property bool isDead: !cardObj || Boolean(cardObj.dead)
                                        property bool isCached: cardObj && Boolean(cardObj.cached)
                                        width: 34; height: 22; radius: 4
                                        color: isDead ? "#0F1218" : (isCached ? "#14532D" : Theme.bgElevated)
                                        border.color: isDead ? "#1A1E28" : (isCached ? "#4ADE80" : Theme.borderSubtle)
                                        border.width: 1
                                        opacity: isDead ? 0.25 : 1.0
                                        Text {
                                            anchors.centerIn: parent
                                            text: cardObj ? (cardObj.card.charAt(0) + suitSymbol(cardObj.card)) : ""
                                            color: isDead ? Theme.textMuted : suitColor(cardObj ? cardObj.card : "")
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            enabled: !isDead
                                            cursorShape: isDead ? Qt.ArrowCursor : Qt.PointingHandCursor
                                            onClicked: {
                                                selectedCellIdx = -1
                                                tr.explorerSelectRunout(cId)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 3c. MAIN MATRIX + COMBO INSPECTOR (Single Mode) OR SIDE-BY-SIDE COMPARE
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                // SINGLE MODE: 13x13 Strategy Matrix (true square, GTO Wizard visual polish)
                Item {
                    id: singleMatrixHost
                    visible: !isCompare
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    property int cSize: Math.max(26, Math.floor((Math.min(width, height) - 24) / 13))

                    Grid {
                        id: singleMatrix
                        anchors.centerIn: parent
                        columns: 13
                        rows: 13
                        spacing: 2

                        Repeater {
                            model: (filtPrimary.cells && filtPrimary.cells.length === 169) ? filtPrimary.cells : (activePanel.cells || [])
                            Rectangle {
                                id: mCell
                                required property var modelData
                                required property int index
                                property bool isLocked: selectedCellIdx === mCell.index
                                property bool isHero: Number(st.heroCell) === mCell.index
                                property bool isMatch: !rangeFilterActive || (searchMask && searchMask[mCell.index])
                                property real reachFrac: Math.max(0.0, Math.min(1.0, Number(mCell.modelData.reach || 0)))
                                property bool isoOn: isolatedActionIdx >= 0 && mCell.modelData.probs && isolatedActionIdx < mCell.modelData.probs.length
                                property real isoProb: isoOn ? Math.max(0.0, Math.min(1.0, Number(mCell.modelData.probs[isolatedActionIdx] || 0) / 100.0)) : 1.0
                                property real effFill: mCell.reachFrac * mCell.isoProb
                                property bool showEv: matrixViewMode === 1 && curStreet >= 0 && Boolean(mCell.modelData.hasEv)
                                property bool showDelta: matrixViewMode === 2 && curStreet >= 0 && Boolean(mCell.modelData.hasEv)
                                property var evDeltaVal: showDelta ? cellEvDelta(mCell.modelData, isolatedActionIdx) : null

                                width: singleMatrixHost.cSize
                                height: singleMatrixHost.cSize
                                radius: 3
                                color: (mCell.isMatch && (!mCell.isoOn || mCell.showDelta || mCell.effFill >= 0.005)) ? "#1A202B" : "#0D1016"
                                clip: true
                                border.width: mCell.isLocked ? 2 : (mCell.isHero ? 2 : (mCellMa.containsMouse && mCell.isMatch ? 1.5 : 0))
                                border.color: mCell.isLocked ? "#38BDF8" : (mCell.isHero ? "#F0B93A" : "#FFFFFF")

                                Item {
                                    visible: mCell.isMatch && !mCell.showEv && !mCell.showDelta && !mCell.isoOn && mCell.reachFrac >= 0.005
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: Math.max(2, Math.round(parent.height * mCell.reachFrac))

                                    Row {
                                        anchors.fill: parent
                                        Repeater {
                                            model: mCell.modelData.probs || []
                                            Rectangle {
                                                height: parent.height
                                                width: parent.width * Math.max(0, Number(modelData || 0) / 100.0)
                                                color: (mCell.modelData.colors && mCell.modelData.colors[index]) ? mCell.modelData.colors[index] : Theme.accent
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: mCell.isMatch && !mCell.showEv && !mCell.showDelta && mCell.isoOn && mCell.effFill >= 0.005
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: Math.max(2, Math.round(parent.height * mCell.effFill))
                                    color: (mCell.modelData.colors && isolatedActionIdx >= 0 && isolatedActionIdx < mCell.modelData.colors.length)
                                           ? mCell.modelData.colors[isolatedActionIdx] : Theme.accent
                                }

                                Rectangle {
                                    visible: mCell.isMatch && mCell.showEv && mCell.reachFrac >= 0.005
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: Math.max(2, Math.round(parent.height * mCell.reachFrac))
                                    color: evHeatColor(mCell.modelData.evNorm)
                                }

                                Rectangle {
                                    visible: mCell.isMatch && mCell.showDelta && mCell.evDeltaVal !== null && mCell.reachFrac >= 0.005
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: Math.max(2, Math.round(parent.height * mCell.reachFrac))
                                    color: mCell.evDeltaVal !== null ? evDeltaColor(Number(mCell.evDeltaVal), activePanel.potBb) : "#1A202B"
                                }

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 0
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: mCell.modelData.hand || ""
                                        color: !mCell.isMatch ? "#262C38"
                                             : ((mCell.showEv || mCell.showDelta)
                                                ? (mCell.reachFrac >= 0.03 ? "#FFFFFF" : "#556075")
                                                : (mCell.isoOn ? (mCell.effFill >= 0.02 ? "#FFFFFF" : (mCell.effFill >= 0.005 ? "#94A3B8" : "#262C38"))
                                                               : (mCell.reachFrac >= 0.03 ? "#FFFFFF" : "#556075")))
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(9, Math.min(12, Math.floor(singleMatrixHost.cSize * ((mCell.showEv || mCell.showDelta) ? 0.25 : 0.30))))
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: mCell.isMatch && mCell.reachFrac >= 0.01 && (mCell.showEv || (mCell.showDelta && mCell.evDeltaVal !== null))
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: mCell.showEv
                                              ? Number(mCell.modelData.avgEv || 0).toFixed(1)
                                              : (mCell.evDeltaVal !== null
                                                 ? ((Number(mCell.evDeltaVal) >= 0 ? "+" : "") + Number(mCell.evDeltaVal).toFixed(1))
                                                 : "")
                                        color: mCell.showEv ? "#E2E8F0"
                                             : (mCell.evDeltaVal !== null && Number(mCell.evDeltaVal) >= 0.05 ? "#BBF7D0"
                                                : (mCell.evDeltaVal !== null && Number(mCell.evDeltaVal) <= -0.05 ? "#FECACA" : "#CBD5E1"))
                                        font.family: Theme.fontMono
                                        font.pixelSize: Math.max(7, Math.min(10, Math.floor(singleMatrixHost.cSize * 0.21)))
                                        font.weight: Font.DemiBold
                                    }
                                }

                                MouseArea {
                                    id: mCellMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onEntered: hoveredCellIdx = mCell.index
                                    onClicked: selectedCellIdx = (selectedCellIdx === mCell.index) ? -1 : mCell.index
                                }
                            }
                        }
                    }
                }

                // SINGLE MODE: Right Per-Suit Combo Breakdown Panel (GTO Wizard style)
                Rectangle {
                    id: inspPanel
                    visible: !isCompare
                    Layout.preferredWidth: 380
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgElevated
                    border.color: selectedCellIdx >= 0 ? "#38BDF8" : Theme.borderDefault
                    border.width: 1

                    property int inspectIdx: selectedCellIdx >= 0 ? selectedCellIdx : hoveredCellIdx
                    property var inspectCell: (inspectIdx >= 0 && filtPrimary.cells && inspectIdx < filtPrimary.cells.length)
                                              ? filtPrimary.cells[inspectIdx] : null
                    property var inspectCombos: (inspectIdx >= 0 && curStreet >= 0)
                                                ? filterCombosForIsolation(filterComboList(tr.explorerCombosForCell(inspectIdx), rangeSearchText, st.boardList || []), isolatedActionIdx)
                                                : []

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        // BOARD badge row
                        RowLayout {
                            Layout.fillWidth: true
                            visible: curStreet >= 0 && (st.boardList || []).length > 0
                            spacing: 6
                            Text {
                                text: "BOARD"
                                color: Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                            Row {
                                spacing: 3
                                Repeater {
                                    model: st.boardList || []
                                    Rectangle {
                                        width: 24; height: 19; radius: 3
                                        color: "#F5F7FA"
                                        Text {
                                            anchors.centerIn: parent
                                            text: (modelData ? modelData.charAt(0) : "") + suitSymbol(modelData)
                                            color: cardBadgeSuitColor(modelData)
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Black
                                        }
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: Number(activePanel.totalCombos || 0).toFixed(1) + " combos"
                                color: Theme.textMuted
                                font.family: Theme.fontMono
                                font.pixelSize: 10
                            }
                        }

                        // Hand Header + LOCKED pill
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: inspPanel.inspectCell ? String(inspPanel.inspectCell.hand || "—") : "—"
                                color: (inspPanel.inspectIdx >= 0 && inspPanel.inspectIdx === Number(st.heroCell)) ? "#F0B93A" : Theme.textPrimary
                                font.family: Theme.fontMono
                                font.pixelSize: 17
                                font.weight: Font.Black
                            }
                            Text {
                                text: inspPanel.inspectCell
                                      ? (Number(inspPanel.inspectCell.combos || 0).toFixed(2) + " combos")
                                      : "Hover or click cell"
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                            Item { Layout.fillWidth: true }
                            Rectangle {
                                visible: selectedCellIdx >= 0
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
                                    onClicked: selectedCellIdx = -1
                                }
                            }
                        }

                        // Sorted Action EV Comparison Table (ALL legal lines: Freq %, EV bb, Δ vs Best)
                        ColumnLayout {
                            visible: inspPanel.inspectCell !== null
                            Layout.fillWidth: true
                            spacing: 3
                            property var evRows: sortedCellActionEvs(inspPanel.inspectCell)

                            RowLayout {
                                Layout.fillWidth: true
                                visible: parent.evRows.length > 0 && parent.evRows[0].hasEv
                                spacing: 6
                                Text { text: "LINE"; Layout.fillWidth: true; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 8; font.weight: Font.Bold }
                                Text { text: "FREQ"; Layout.preferredWidth: 40; horizontalAlignment: Text.AlignRight; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 8; font.weight: Font.Bold }
                                Text { text: "EV"; Layout.preferredWidth: 52; horizontalAlignment: Text.AlignRight; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 8; font.weight: Font.Bold }
                                Text { text: "Δ BEST"; Layout.preferredWidth: 54; horizontalAlignment: Text.AlignRight; color: Theme.textMuted; font.family: Theme.fontMono; font.pixelSize: 8; font.weight: Font.Bold }
                            }

                            Repeater {
                                model: parent.evRows
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    opacity: (modelData.pct >= 0.5 || modelData.hasEv) ? 1.0 : 0.45
                                    Rectangle {
                                        width: 8; height: 8; radius: 2
                                        color: modelData.color
                                    }
                                    Text {
                                        text: modelData.label
                                        Layout.fillWidth: true
                                        color: modelData.pct >= 1.0 ? Theme.textPrimary : Theme.textSecondary
                                        font.family: Theme.fontMono; font.pixelSize: 10
                                        font.weight: modelData.pct >= 1.0 ? Font.Bold : Font.Normal
                                    }
                                    Text {
                                        text: Number(modelData.pct).toFixed(0) + "%"
                                        Layout.preferredWidth: 40
                                        horizontalAlignment: Text.AlignRight
                                        color: modelData.pct >= 1.0 ? Theme.textPrimary : Theme.textMuted
                                        font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: modelData.hasEv
                                        text: Number(modelData.ev).toFixed(2) + "bb"
                                        Layout.preferredWidth: 52
                                        horizontalAlignment: Text.AlignRight
                                        color: "#93C5FD"
                                        font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                                    }
                                    Text {
                                        visible: modelData.hasEv
                                        text: modelData.delta >= -0.005 ? "Best" : (Number(modelData.delta).toFixed(2) + "bb")
                                        Layout.preferredWidth: 54
                                        horizontalAlignment: Text.AlignRight
                                        color: modelData.delta >= -0.005 ? "#4ADE80" : (modelData.delta >= -0.15 ? "#CBD5E1" : "#F87171")
                                        font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSubtle }

                        Text {
                            text: curStreet < 0
                                  ? "PREFLOP 169-CLASS STRATEGY  (hover or click cell to lock)"
                                  : "BY SUIT COMBO  (hover or click cell to lock)"
                            color: Theme.textMuted
                            font.family: Theme.fontMono
                            font.pixelSize: 9
                            font.weight: Font.Bold
                        }

                        // Exact Suit Combos Cards (white mini-cards + inline action freq + 6px bar)
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 6
                            model: inspPanel.inspectCombos
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                id: comboDel
                                required property var modelData
                                width: ListView.view.width
                                height: Boolean(comboDel.modelData.hasEv) ? 62 : 46
                                radius: 6
                                color: comboDel.modelData.isHero ? "#242A1E" : Theme.bgCanvas
                                border.color: comboDel.modelData.isHero ? "#F0B93A" : Theme.borderSubtle
                                border.width: comboDel.modelData.isHero ? 1.5 : 1

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    anchors.topMargin: 5
                                    anchors.bottomMargin: 5
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        // White mini playing-card badges
                                        Row {
                                            spacing: 3
                                            Repeater {
                                                model: comboDel.modelData.combo && comboDel.modelData.combo.length >= 4
                                                       ? [comboDel.modelData.combo.substring(0, 2), comboDel.modelData.combo.substring(2, 4)]
                                                       : []
                                                Rectangle {
                                                    width: 24; height: 18; radius: 3
                                                    color: "#F5F7FA"
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: modelData.charAt(0) + suitSymbol(modelData)
                                                        color: cardBadgeSuitColor(modelData)
                                                        font.family: Theme.fontMono
                                                        font.pixelSize: 11
                                                        font.weight: Font.Black
                                                    }
                                                }
                                            }
                                        }

                                        // Colored inline action percentages
                                        Row {
                                            spacing: 6
                                            Repeater {
                                                model: comboDel.modelData.probs || []
                                                Text {
                                                    visible: Number(modelData || 0) >= 1.0
                                                    text: ((comboDel.modelData.labels && comboDel.modelData.labels[index]) ? comboDel.modelData.labels[index] : "") + " " + Number(modelData || 0).toFixed(0) + "%"
                                                    color: (comboDel.modelData.colors && comboDel.modelData.colors[index]) ? comboDel.modelData.colors[index] : "#888"
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 10
                                                    font.weight: Font.Bold
                                                }
                                            }
                                        }

                                        Item { Layout.fillWidth: true }

                                        Text {
                                            visible: Boolean(comboDel.modelData.hasEv)
                                            text: Number(comboDel.modelData.bestEv || 0).toFixed(2) + "bb"
                                            color: "#93C5FD"
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }

                                        Text {
                                            text: (Number(comboDel.modelData.reach || 0) * 100.0).toFixed(0) + "%"
                                            color: Theme.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 9
                                        }
                                    }

                                    // 6px proportional strategy bar
                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 6
                                        radius: 3
                                        color: "#151A22"
                                        clip: true
                                        Row {
                                            anchors.fill: parent
                                            Repeater {
                                                model: comboDel.modelData.probs || []
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * Math.max(0, Number(modelData || 0) / 100.0)
                                                    color: (comboDel.modelData.colors && comboDel.modelData.colors[index]) ? comboDel.modelData.colors[index] : Theme.accent
                                                }
                                            }
                                        }
                                    }

                                    // Per-action EV comparison strip for this exact suit combo
                                    Row {
                                        visible: Boolean(comboDel.modelData.hasEv && comboDel.modelData.evs)
                                        Layout.fillWidth: true
                                        spacing: 8
                                        clip: true
                                        property real cBestEv: Number(comboDel.modelData.bestEv || 0)
                                        Repeater {
                                            model: comboDel.modelData.evs || []
                                            Text {
                                                property real dEv: Number(modelData || 0) - parent.cBestEv
                                                property string shortLbl: (comboDel.modelData.labels && comboDel.modelData.labels[index])
                                                                          ? String(comboDel.modelData.labels[index]).replace("Bet ", "B").replace("Raise ", "R").replace("Check", "X").replace("Call", "C").replace("Fold", "F").replace("All-In", "AI")
                                                                          : ""
                                                text: shortLbl + " " + Number(modelData || 0).toFixed(1) + (dEv < -0.04 ? ("(" + dEv.toFixed(1) + ")") : "")
                                                color: dEv >= -0.04 ? "#4ADE80" : (dEv >= -0.25 ? "#94A3B8" : "#F87171")
                                                font.family: Theme.fontMono
                                                font.pixelSize: 8
                                                font.weight: dEv >= -0.04 ? Font.Bold : Font.Normal
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // COMPARE MODE (Side-by-Side): Left Matrix
                Rectangle {
                    visible: isCompare && !deltaMode
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgSurface
                    border.color: "#60A5FA"
                    border.width: 1
                    property var cmpPanel: st.left || ({})

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "L · " + String(parent.parent.parent.cmpPanel.potName || "")
                                color: "#60A5FA"
                                font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: "SPR " + Number(parent.parent.parent.cmpPanel.spr || 0).toFixed(1)
                                color: Theme.textSecondary
                                font.family: Theme.fontMono; font.pixelSize: 10
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Grid {
                                id: cmpGridL
                                property real sideLen: Math.min(parent.width, parent.height)
                                width: sideLen; height: sideLen
                                anchors.centerIn: parent
                                columns: 13; rows: 13; spacing: 2

                                Repeater {
                                    model: (filtLeft.cells && filtLeft.cells.length === 169) ? filtLeft.cells : ((st.left && st.left.cells) ? st.left.cells : [])
                                    Rectangle {
                                        id: cCellL
                                        required property var modelData
                                        required property int index
                                        property bool isLocked: selectedCellIdx === cCellL.index
                                        property bool isHov: hoveredCellIdx === cCellL.index
                                        property bool isMatch: !rangeFilterActive || (searchMask && searchMask[cCellL.index])
                                        width: Math.floor((cmpGridL.width - 24) / 13)
                                        height: Math.floor((cmpGridL.height - 24) / 13)
                                        radius: 2
                                        color: cCellL.isMatch ? "#1A202B" : "#0D1016"
                                        border.color: cCellL.isLocked ? "#38BDF8" : (cCellL.isHov && cCellL.isMatch ? "#FFFFFF" : (cCellL.isMatch ? "#1E2430" : "#121620"))
                                        border.width: (cCellL.isLocked || (cCellL.isHov && cCellL.isMatch)) ? 2 : 1
                                        clip: true
                                        property real rf: Math.max(0, Math.min(1, Number(modelData.reach || 0)))
                                        property bool isoOn: isolatedActionIdx >= 0 && cCellL.modelData.probs && isolatedActionIdx < cCellL.modelData.probs.length
                                        property real effFill: cCellL.rf * (isoOn ? Math.max(0, Math.min(1, Number(cCellL.modelData.probs[isolatedActionIdx] || 0) / 100.0)) : 1.0)
                                        Row {
                                            visible: cCellL.isMatch && !cCellL.isoOn
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                            height: parent.height * cCellL.rf
                                            Repeater {
                                                model: cCellL.modelData.probs || []
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * Math.max(0, Number(modelData || 0) / 100.0)
                                                    color: (cCellL.modelData.colors && cCellL.modelData.colors[index]) ? cCellL.modelData.colors[index] : Theme.accent
                                                }
                                            }
                                        }
                                        Rectangle {
                                            visible: cCellL.isMatch && cCellL.isoOn && cCellL.effFill >= 0.005
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                            height: Math.max(2, parent.height * cCellL.effFill)
                                            color: (cCellL.modelData.colors && isolatedActionIdx >= 0 && isolatedActionIdx < cCellL.modelData.colors.length)
                                                   ? cCellL.modelData.colors[isolatedActionIdx] : Theme.accent
                                        }
                                        Text {
                                            anchors.centerIn: parent
                                            text: cCellL.modelData.hand || ""
                                            color: !cCellL.isMatch ? "#262C38" : (cCellL.effFill > 0.02 ? "#FFFFFF" : (cCellL.isoOn ? "#262C38" : "#556075"))
                                            font.family: Theme.fontMono
                                            font.pixelSize: Math.max(8, Math.min(11, Math.floor(parent.width * 0.28)))
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onEntered: hoveredCellIdx = cCellL.index
                                            onClicked: selectedCellIdx = (selectedCellIdx === cCellL.index) ? -1 : cCellL.index
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // COMPARE MODE (Side-by-Side): Right Matrix
                Rectangle {
                    visible: isCompare && !deltaMode
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgSurface
                    border.color: "#FBBF24"
                    border.width: 1
                    property var cmpPanel: st.right || ({})

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "R · " + String(parent.parent.parent.cmpPanel.potName || "")
                                color: "#FBBF24"
                                font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: "SPR " + Number(parent.parent.parent.cmpPanel.spr || 0).toFixed(1)
                                color: Theme.textSecondary
                                font.family: Theme.fontMono; font.pixelSize: 10
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Grid {
                                id: cmpGridR
                                property real sideLen: Math.min(parent.width, parent.height)
                                width: sideLen; height: sideLen
                                anchors.centerIn: parent
                                columns: 13; rows: 13; spacing: 2

                                Repeater {
                                    model: (filtRight.cells && filtRight.cells.length === 169) ? filtRight.cells : ((st.right && st.right.cells) ? st.right.cells : [])
                                    Rectangle {
                                        id: cCellR
                                        required property var modelData
                                        required property int index
                                        property bool isLocked: selectedCellIdx === cCellR.index
                                        property bool isHov: hoveredCellIdx === cCellR.index
                                        property bool isMatch: !rangeFilterActive || (searchMask && searchMask[cCellR.index])
                                        width: Math.floor((cmpGridR.width - 24) / 13)
                                        height: Math.floor((cmpGridR.height - 24) / 13)
                                        radius: 2
                                        color: cCellR.isMatch ? "#1A202B" : "#0D1016"
                                        border.color: cCellR.isLocked ? "#38BDF8" : (cCellR.isHov && cCellR.isMatch ? "#FFFFFF" : (cCellR.isMatch ? "#1E2430" : "#121620"))
                                        border.width: (cCellR.isLocked || (cCellR.isHov && cCellR.isMatch)) ? 2 : 1
                                        clip: true
                                        property real rf: Math.max(0, Math.min(1, Number(modelData.reach || 0)))
                                        property bool isoOn: isolatedActionIdx >= 0 && cCellR.modelData.probs && isolatedActionIdx < cCellR.modelData.probs.length
                                        property real effFill: cCellR.rf * (isoOn ? Math.max(0, Math.min(1, Number(cCellR.modelData.probs[isolatedActionIdx] || 0) / 100.0)) : 1.0)
                                        Row {
                                            visible: cCellR.isMatch && !cCellR.isoOn
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                            height: parent.height * cCellR.rf
                                            Repeater {
                                                model: cCellR.modelData.probs || []
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * Math.max(0, Number(modelData || 0) / 100.0)
                                                    color: (cCellR.modelData.colors && cCellR.modelData.colors[index]) ? cCellR.modelData.colors[index] : Theme.accent
                                                }
                                            }
                                        }
                                        Rectangle {
                                            visible: cCellR.isMatch && cCellR.isoOn && cCellR.effFill >= 0.005
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                            height: Math.max(2, parent.height * cCellR.effFill)
                                            color: (cCellR.modelData.colors && isolatedActionIdx >= 0 && isolatedActionIdx < cCellR.modelData.colors.length)
                                                   ? cCellR.modelData.colors[isolatedActionIdx] : Theme.accent
                                        }
                                        Text {
                                            anchors.centerIn: parent
                                            text: cCellR.modelData.hand || ""
                                            color: !cCellR.isMatch ? "#262C38" : (cCellR.effFill > 0.02 ? "#FFFFFF" : (cCellR.isoOn ? "#262C38" : "#556075"))
                                            font.family: Theme.fontMono
                                            font.pixelSize: Math.max(8, Math.min(11, Math.floor(parent.width * 0.28)))
                                            font.weight: Font.Bold
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onEntered: hoveredCellIdx = cCellR.index
                                            onClicked: selectedCellIdx = (selectedCellIdx === cCellR.index) ? -1 : cCellR.index
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // COMPARE MODE (Δ Heatmap): 13x13 Aggression Shift Matrix (R − L)
                Rectangle {
                    visible: isCompare && deltaMode
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgSurface
                    border.color: "#FB923C"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Δ AGGRESSION HEATMAP (R − L):  Red = R bets/raises more · Green = R checks/calls more"
                                color: "#FDBA74"
                                font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                            }
                            Item { Layout.fillWidth: true }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Grid {
                                id: deltaGrid
                                property real sideLen: Math.min(parent.width, parent.height)
                                width: sideLen; height: sideLen
                                anchors.centerIn: parent
                                columns: 13; rows: 13; spacing: 2

                                Repeater {
                                    model: (filtRight.cells && filtRight.cells.length === 169) ? filtRight.cells : ((st.right && st.right.cells) ? st.right.cells : [])
                                    Rectangle {
                                        id: dCell
                                        required property var modelData
                                        required property int index
                                        property var lCell: (st.left && st.left.cells && dCell.index < st.left.cells.length) ? st.left.cells[dCell.index] : null
                                        property real dVal: cellAggPct(dCell.modelData) - cellAggPct(dCell.lCell)
                                        property bool hasR: Math.max(Number(dCell.modelData.reach || 0), Number(dCell.lCell ? dCell.lCell.reach : 0)) >= 0.03
                                        property bool isLocked: selectedCellIdx === dCell.index
                                        property bool isHov: hoveredCellIdx === dCell.index
                                        property bool isMatch: !rangeFilterActive || (searchMask && searchMask[dCell.index])

                                        width: Math.floor((deltaGrid.width - 24) / 13)
                                        height: Math.floor((deltaGrid.height - 24) / 13)
                                        radius: 3
                                        color: dCell.isMatch ? deltaBgColor(dCell.dVal, dCell.hasR) : "#0D1016"
                                        border.color: dCell.isLocked ? "#38BDF8" : (dCell.isHov && dCell.isMatch ? "#FFFFFF" : "#1E2430")
                                        border.width: (dCell.isLocked || (dCell.isHov && dCell.isMatch)) ? 2 : 1

                                        Column {
                                            anchors.centerIn: parent
                                            spacing: 1
                                            Text {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                text: dCell.modelData.hand || ""
                                                color: !dCell.isMatch ? "#262C38" : (dCell.hasR ? "#FFFFFF" : "#4B5563")
                                                font.family: Theme.fontMono
                                                font.pixelSize: Math.max(8, Math.min(11, Math.floor(dCell.width * 0.28)))
                                                font.weight: Font.Bold
                                            }
                                            Text {
                                                visible: dCell.isMatch && dCell.hasR && Math.abs(dCell.dVal) >= 2.0
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                text: (dCell.dVal >= 0 ? "+" : "") + Math.round(dCell.dVal)
                                                color: dCell.dVal > 0 ? "#FEE2E2" : "#D1FAE5"
                                                font.family: Theme.fontMono
                                                font.pixelSize: Math.max(7, Math.min(10, Math.floor(dCell.width * 0.24)))
                                                font.weight: Font.Bold
                                            }
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onEntered: hoveredCellIdx = dCell.index
                                            onClicked: selectedCellIdx = (selectedCellIdx === dCell.index) ? -1 : dCell.index
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // COMPARE MODE: Right Synchronized L vs R Suit-Combo Inspector (hover or click any cell!)
                Rectangle {
                    id: cmpInspPanel
                    visible: isCompare
                    Layout.preferredWidth: deltaMode ? 400 : 310
                    Layout.fillHeight: true
                    radius: 10
                    color: Theme.bgElevated
                    border.color: selectedCellIdx >= 0 ? "#38BDF8" : Theme.borderDefault
                    border.width: 1

                    property int inspectIdx: selectedCellIdx >= 0 ? selectedCellIdx : hoveredCellIdx
                    property var lCell: (inspectIdx >= 0 && filtLeft.cells && inspectIdx < filtLeft.cells.length) ? filtLeft.cells[inspectIdx] : null
                    property var rCell: (inspectIdx >= 0 && filtRight.cells && inspectIdx < filtRight.cells.length) ? filtRight.cells[inspectIdx] : null
                    property var lCombos: (inspectIdx >= 0 && st.leftPt !== undefined)
                                          ? filterComboList(tr.explorerCombosForCellInPot(Number(st.leftPt), inspectIdx), rangeSearchText, st.boardList || []) : []
                    property var rCombos: (inspectIdx >= 0 && st.rightPt !== undefined)
                                          ? filterComboList(tr.explorerCombosForCellInPot(Number(st.rightPt), inspectIdx), rangeSearchText, st.boardList || []) : []

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.preferredWidth: implicitWidth
                                text: cmpInspPanel.rCell ? String(cmpInspPanel.rCell.hand || "—") : "Hover any cell"
                                color: Theme.textPrimary
                                font.family: Theme.fontMono; font.pixelSize: 15; font.weight: Font.Black
                            }
                            Text {
                                visible: cmpInspPanel.rCell !== null
                                Layout.preferredWidth: implicitWidth
                                property real dAgg: cellAggPct(cmpInspPanel.rCell) - cellAggPct(cmpInspPanel.lCell)
                                text: "ΔAgg " + (dAgg >= 0 ? "+" : "") + dAgg.toFixed(0) + "%"
                                color: dAgg > 1 ? "#F87171" : (dAgg < -1 ? "#34D399" : Theme.textMuted)
                                font.family: Theme.fontMono; font.pixelSize: 11; font.weight: Font.Bold
                            }
                            Item { Layout.fillWidth: true }
                            Rectangle {
                                visible: selectedCellIdx >= 0
                                height: 18; width: cmpLockTxt.implicitWidth + 10; radius: 4
                                color: "#1B3A4B"; border.color: "#38BDF8"; border.width: 1
                                Text { id: cmpLockTxt; anchors.centerIn: parent; text: "LOCKED ✕"; color: "#7DD3FC"; font.family: Theme.fontMono; font.pixelSize: 8; font.weight: Font.Bold }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: selectedCellIdx = -1 }
                            }
                        }

                        // L vs R stacked combo cards
                        Text {
                            text: "L · " + String((st.left && st.left.potName) ? st.left.potName : "")
                            color: "#60A5FA"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 4
                            model: cmpInspPanel.lCombos
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                            delegate: Rectangle {
                                id: lcDel
                                required property var modelData
                                width: ListView.view.width; height: 38; radius: 5
                                color: Theme.bgCanvas; border.color: "#1E3A5F"; border.width: 1
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 4; spacing: 3
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        Row {
                                            spacing: 2
                                            Repeater {
                                                model: lcDel.modelData.combo && lcDel.modelData.combo.length >= 4 ? [lcDel.modelData.combo.substring(0, 2), lcDel.modelData.combo.substring(2, 4)] : []
                                                Rectangle {
                                                    width: 22; height: 16; radius: 3; color: "#F5F7FA"
                                                    Text { anchors.centerIn: parent; text: modelData.charAt(0) + suitSymbol(modelData); color: cardBadgeSuitColor(modelData); font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Black }
                                                }
                                            }
                                        }
                                        Row {
                                            spacing: 4
                                            Repeater {
                                                model: lcDel.modelData.probs || []
                                                Text {
                                                    visible: Number(modelData || 0) >= 2.0
                                                    text: ((lcDel.modelData.labels && lcDel.modelData.labels[index]) ? lcDel.modelData.labels[index] : "") + " " + Number(modelData || 0).toFixed(0) + "%"
                                                    color: (lcDel.modelData.colors && lcDel.modelData.colors[index]) ? lcDel.modelData.colors[index] : "#888"
                                                    font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                                }
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        Text { visible: Boolean(lcDel.modelData.hasEv); text: Number(lcDel.modelData.bestEv || 0).toFixed(1) + "bb"; color: "#93C5FD"; font.family: Theme.fontMono; font.pixelSize: 9 }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 5; radius: 2; color: "#151A22"; clip: true
                                        Row {
                                            anchors.fill: parent
                                            Repeater {
                                                model: lcDel.modelData.probs || []
                                                Rectangle { height: parent.height; width: parent.width * Math.max(0, Number(modelData || 0) / 100.0); color: (lcDel.modelData.colors && lcDel.modelData.colors[index]) ? lcDel.modelData.colors[index] : Theme.accent }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSubtle }

                        Text {
                            text: "R · " + String((st.right && st.right.potName) ? st.right.potName : "")
                            color: "#FBBF24"; font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Bold
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 4
                            model: cmpInspPanel.rCombos
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                            delegate: Rectangle {
                                id: rcDel
                                required property var modelData
                                width: ListView.view.width; height: 38; radius: 5
                                color: Theme.bgCanvas; border.color: "#78350F"; border.width: 1
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 4; spacing: 3
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 5
                                        Row {
                                            spacing: 2
                                            Repeater {
                                                model: rcDel.modelData.combo && rcDel.modelData.combo.length >= 4 ? [rcDel.modelData.combo.substring(0, 2), rcDel.modelData.combo.substring(2, 4)] : []
                                                Rectangle {
                                                    width: 22; height: 16; radius: 3; color: "#F5F7FA"
                                                    Text { anchors.centerIn: parent; text: modelData.charAt(0) + suitSymbol(modelData); color: cardBadgeSuitColor(modelData); font.family: Theme.fontMono; font.pixelSize: 10; font.weight: Font.Black }
                                                }
                                            }
                                        }
                                        Row {
                                            spacing: 4
                                            Repeater {
                                                model: rcDel.modelData.probs || []
                                                Text {
                                                    visible: Number(modelData || 0) >= 2.0
                                                    text: ((rcDel.modelData.labels && rcDel.modelData.labels[index]) ? rcDel.modelData.labels[index] : "") + " " + Number(modelData || 0).toFixed(0) + "%"
                                                    color: (rcDel.modelData.colors && rcDel.modelData.colors[index]) ? rcDel.modelData.colors[index] : "#888"
                                                    font.family: Theme.fontMono; font.pixelSize: 9; font.weight: Font.Bold
                                                }
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        Text { visible: Boolean(rcDel.modelData.hasEv); text: Number(rcDel.modelData.bestEv || 0).toFixed(1) + "bb"; color: "#FDE68A"; font.family: Theme.fontMono; font.pixelSize: 9 }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 5; radius: 2; color: "#151A22"; clip: true
                                        Row {
                                            anchors.fill: parent
                                            Repeater {
                                                model: rcDel.modelData.probs || []
                                                Rectangle { height: parent.height; width: parent.width * Math.max(0, Number(modelData || 0) / 100.0); color: (rcDel.modelData.colors && rcDel.modelData.colors[index]) ? rcDel.modelData.colors[index] : Theme.accent }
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
