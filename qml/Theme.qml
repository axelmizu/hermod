// The ValkyrieOS look, read from ~/.config/valkyrie/settings.conf and
// followed live: theme, accent colour, text size and window opacity, with the
// palettes of Frigg — Settings.
pragma Singleton
import QtQuick
import Hermod

QtObject {
    readonly property var os: Backend.osSettings
    readonly property string themeId: os.theme || "dark"
    readonly property string accentId: os.accent || "ice"

    // background, surface, raised, border, text, secondary text
    readonly property var palettes: ({
        "dark":     ["#0D0F14", "#161A22", "#222834", "#2E3440", "#ECEFF4", "#A3B1C2"],
        "aurora":   ["#0F1B22", "#142630", "#1D3440", "#2A4652", "#ECEFF4", "#A9C6C6"],
        "light":    ["#ECEFF4", "#E5E9F0", "#D8DEE9", "#C3CCDA", "#2E3440", "#4C566A"],
        "contrast": ["#000000", "#000000", "#1A1A1A", "#FFFFFF", "#FFFFFF", "#E6E6E6"]
    })
    readonly property var pal: palettes[themeId]
        || (themeId.indexOf("contrast") >= 0 ? palettes.contrast : palettes.dark)
    readonly property bool isLight: themeId === "light"

    readonly property color bg: pal[0]
    readonly property color surface: pal[1]
    readonly property color raised: pal[2]
    readonly property color border: pal[3]
    readonly property color text: pal[4]
    readonly property color subtext: pal[5]

    readonly property var accents: ({
        "ice": "#88C0D0", "aurora": "#8FBCBB", "green": "#A3BE8C", "moss": "#A3BE8C",
        "sage": "#A3BE8C", "amber": "#EBCB8B", "ember": "#D08770", "crimson": "#BF616A",
        "violet": "#B48EAD"
    })
    readonly property color accent: accents[accentId]
        || (/^#[0-9a-fA-F]{6}$/.test(accentId) ? accentId : "#88C0D0")
    readonly property color accentInk: "#0D0F14"
    // Tab groups' colours.
    readonly property var groupColors: ({
        "blue": "#81A1C1", "ice": "#88C0D0", "green": "#A3BE8C", "amber": "#EBCB8B",
        "ember": "#D08770", "crimson": "#D0757E", "violet": "#B48EAD", "grey": "#A3B1C2"
    })
    readonly property var groupColorNames: ({
        "blue": "blue", "ice": "light blue", "green": "green", "amber": "yellow",
        "ember": "orange", "crimson": "red", "violet": "purple", "grey": "grey"
    })
    function groupColor(id) { return groupColors[id] || groupColors.blue }
    readonly property color danger: "#BF616A"
    readonly property color warning: isLight ? "#A8772C" : "#EBCB8B"
    readonly property color success: "#A3BE8C"
    readonly property color violet: "#B48EAD"

    readonly property real windowOpacity: {
        const v = Number(os.window_opacity)
        return v >= 50 && v <= 100 ? v / 100 : 0.88
    }
    readonly property real textScale: {
        const v = Number(os.text_size)
        return v >= 50 && v <= 300 ? v / 100 : 1
    }
    readonly property bool clock24h: os.clock_24h === "true"

    readonly property string monoFont: "JetBrainsMono Nerd Font"
    readonly property int animFast: 140
    readonly property int animMed: 240
    readonly property int animSlow: 340

    function px(n) { return Math.round(n * textScale) }
    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
}
