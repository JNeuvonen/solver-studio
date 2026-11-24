pragma Singleton
import QtQuick

QtObject {
    // Linear x TradingView x Zed — Deep Obsidian Tonal System (minimal borders, clear elevation)
    readonly property color bgCanvas: "#090B10"
    readonly property color bgRail: "#0C0F16"
    readonly property color bgSurface: "#10141D"
    readonly property color bgElevated: "#161B27"
    readonly property color bgHover: "#1D2434"
    readonly property color bgActive: "#232B3E"

    readonly property color borderSubtle: "#1B2130"
    readonly property color borderDefault: "#273045"
    readonly property color borderAccent: "#6366F1"

    readonly property color textPrimary: "#F1F5F9"
    readonly property color textSecondary: "#94A3B8"
    readonly property color textMuted: "#64748B"

    readonly property color accent: "#6366F1"
    readonly property color accentHover: "#818CF8"
    readonly property color positive: "#34D399"
    readonly property color warning: "#F59E0B"
    readonly property color danger: "#F43F5E"
    readonly property color info: "#38BDF8"

    // 4-color poker deck
    readonly property color suitSpade: "#E2E8F0"
    readonly property color suitHeart: "#FB7185"
    readonly property color suitDiamond: "#38BDF8"
    readonly property color suitClub: "#34D399"

    readonly property int radiusSm: 6
    readonly property int radiusMd: 10
    readonly property int radiusLg: 14

    readonly property string fontSans: "Inter, Ubuntu, Segoe UI, sans-serif"
    readonly property string fontMono: "JetBrains Mono, Fira Code, Ubuntu Mono, monospace"
}
