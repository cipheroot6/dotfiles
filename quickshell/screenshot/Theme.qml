pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    // Catppuccin Mocha palette (matches ~/.config/hypr/mocha.lua)
    readonly property color backgroundColor: "#1e1e2e"
    readonly property color surface0Color: "#313244"
    readonly property color surface1Color: "#45475a"
    readonly property color surface2Color: "#585b70"
    readonly property color textColor: "#cdd6f4"
    readonly property color subtextColor: "#a6adc8"
    readonly property color textReverseColor: "#11111b"
    readonly property color accentColor: "#89b4fa"
    readonly property color errorColor: "#f38ba8"
    readonly property color scrimColor: "#000000"

    // Typography & spacing
    readonly property string font: "JetBrainsMono Nerd Font Propo"
    readonly property int fontSizeSmall: 12
    readonly property int fontSizeNormal: 13
    readonly property int fontSizeIconSmall: 16
    readonly property int padding: 6
    readonly property int spacing: 8
    readonly property int radiusSmall: 6
    readonly property int radiusLarge: 14
    readonly property int barReservedHeight: 42

    // Animations
    readonly property int animDurationShort: 120
    readonly property int animDuration: 200
    readonly property int animDurationLong: 280
    readonly property real animPopupFromScale: 0.94
    readonly property int animPopupEasing: Easing.OutCubic

    // Settings file (shared between overlay and settings.qml)
    readonly property string settingsPath: Qt.resolvedUrl("settings.json").toString().replace("file://", "")

    // Defaults (exact match with lyne-dots)
    readonly property var defaults: ({
        mode: "region",
        action: "save",
        folder: "",
        filename: "Screenshot_%Y-%m-%d_%H-%M-%S",
        colorFormat: "hex",
        ocrLanguages: ["eng"],
        dim: 60,
        guides: true,
        hints: true,
        animations: true
    })

    // Live mutable settings loaded from settings.json
    property var settings: Object.assign({}, root.defaults)

    readonly property bool screenshotAnimations: root.settings.animations ?? root.defaults.animations
    readonly property real screenshotDim: (root.settings.dim ?? root.defaults.dim) / 100
    readonly property string screenshotMode: root.settings.mode ?? root.defaults.mode
    readonly property bool screenshotGuides: root.settings.guides ?? root.defaults.guides
    readonly property bool screenshotHints: root.settings.hints ?? root.defaults.hints
    readonly property string screenshotAction: root.settings.action ?? root.defaults.action
    readonly property string screenshotFolder: root.settings.folder ?? root.defaults.folder
    readonly property string screenshotFilename: root.settings.filename ?? root.defaults.filename
    readonly property string screenshotColorFormat: root.settings.colorFormat ?? root.defaults.colorFormat
    readonly property var screenshotOcrLanguages: root.settings.ocrLanguages ?? root.defaults.ocrLanguages

    function setSetting(key: string, value: var) {
        const next = Object.assign({}, root.settings);
        next[key] = value;
        root.settings = next;
        settingsFile.setText(JSON.stringify(next, null, 2) + "\n");
    }

    function resetDefaults() {
        const next = Object.assign({}, root.defaults);
        root.settings = next;
        settingsFile.setText(JSON.stringify(next, null, 2) + "\n");
    }

    FileView {
        id: settingsFile
        path: root.settingsPath
        watchChanges: true
        preload: true
        onLoaded: {
            try {
                const parsed = JSON.parse(text());
                if (parsed && typeof parsed === "object")
                    root.settings = Object.assign({}, root.defaults, parsed);
            } catch (e) {
                root.settings = Object.assign({}, root.defaults);
            }
        }
        onFileChanged: reload()
    }
}
