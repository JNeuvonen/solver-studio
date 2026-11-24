import QtQuick
import SolverStudio

Rectangle {
    id: root
    property string card: "As"
    property bool compact: false

    readonly property string rankChar: card.length >= 1 ? card.charAt(0).toUpperCase() : "?"
    readonly property string suitChar: card.length >= 2 ? card.charAt(1).toLowerCase() : "s"
    readonly property color suitColor: suitChar === "h" ? Theme.suitHeart
                                     : suitChar === "d" ? Theme.suitDiamond
                                     : suitChar === "c" ? Theme.suitClub
                                     : Theme.suitSpade
    readonly property string suitGlyph: suitChar === "h" ? "♥"
                                      : suitChar === "d" ? "♦"
                                      : suitChar === "c" ? "♣"
                                      : "♠"

    width: compact ? 28 : 34
    height: compact ? 24 : 30
    radius: Theme.radiusSm
    color: Theme.bgElevated
    border.width: 1
    border.color: Qt.rgba(suitColor.r, suitColor.g, suitColor.b, 0.35)

    Row {
        anchors.centerIn: parent
        spacing: 1
        Text {
            text: root.rankChar
            font.family: Theme.fontMono
            font.pixelSize: root.compact ? 11 : 13
            font.weight: Font.Bold
            color: root.suitColor
        }
        Text {
            text: root.suitGlyph
            font.family: Theme.fontSans
            font.pixelSize: root.compact ? 10 : 11
            color: root.suitColor
            anchors.baseline: parent.children[0].baseline
        }
    }
}
