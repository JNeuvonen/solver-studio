pragma Singleton
import QtQuick

QtObject {
    // Solver Studio Design System (see DESIGN.md)
    readonly property color bgCanvas: "#111318"
    readonly property color bgRail: "#0E1015"
    readonly property color bgSurface: "#191C22"
    readonly property color bgElevated: "#20242C"
    readonly property color bgHover: "#272C36"
    readonly property color bgActive: "#2D3340"

    readonly property color borderSubtle: "#262A33"
    readonly property color borderDefault: "#2C3038"
    readonly property color borderAccent: "#5B6EF5"

    readonly property color textPrimary: "#E8EAF0"
    readonly property color textSecondary: "#9299A8"
    readonly property color textMuted: "#676E7D"

    readonly property color accent: "#5B6EF5"
    readonly property color accentHover: "#7283FF"
    readonly property color positive: "#34C78A"
    readonly property color warning: "#E5A93B"
    readonly property color danger: "#E55365"
    readonly property color info: "#4BA3E3"

    // 4-color poker deck
    readonly property color suitSpade: "#E2E6EE"
    readonly property color suitHeart: "#E85D75"
    readonly property color suitDiamond: "#4DA6E8"
    readonly property color suitClub: "#3CC486"

    readonly property int radiusSm: 4
    readonly property int radiusMd: 6
    readonly property int radiusLg: 8

    readonly property string fontSans: "Inter, Ubuntu, Segoe UI, sans-serif"
    readonly property string fontMono: "JetBrains Mono, Fira Code, Ubuntu Mono, monospace"
}
