pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    // Clear Frosted Glass palette (synced live from ~/.config/theme/generated/quickshell.json)
    property color backgroundColor: "#610d1018"
    property color surface0Color: "#18ffffff"
    property color surface1Color: "#29ffffff"
    property color surface2Color: "#47f4f7ff"
    property color textColor: "#f4f7ff"
    property color subtextColor: "#c8d0e2"
    property color textReverseColor: "#0d1018"
    property color accentColor: "#ffffff"
    property color errorColor: "#f38ba8"
    readonly property color scrimColor: "#000000"

    // Typography & spacing
    property string font: "JetBrainsMono Nerd Font Propo"

    FileView {
        id: centralThemeFile
        path: Quickshell.env("HOME") + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const th = JSON.parse(String(text() || "").trim());
                if (!th) return;
                if (th.popupBg) root.backgroundColor = th.popupBg;
                if (th.surface) root.surface1Color = th.surface;
                if (th.border) root.surface2Color = th.border;
                if (th.text) root.textColor = th.text;
                if (th.subtext) root.subtextColor = th.subtext;
                if (th.onAccent) root.textReverseColor = th.onAccent;
                if (th.accent) root.accentColor = th.accent;
                if (th.danger) root.errorColor = th.danger;
                if (th.fontUi) root.font = th.fontUi;
            } catch (e) {}
        }
    }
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
    readonly property string settingsPath: Qt.resolvedUrl("../settings.json").toString().replace("file://", "")

    // Defaults (exact match with lyne-dots + unified screen recording)
    readonly property var defaults: ({
        captureType: "screenshot",
        mode: "region",
        action: "save",
        folder: "",
        filename: "Screenshot_%Y-%m-%d_%H-%M-%S",
        colorFormat: "hex",
        ocrLanguages: ["eng"],
        dim: 60,
        guides: true,
        hints: true,
        animations: true,
        recordFolder: "",
        recordFilename: "Recording_%Y-%m-%d_%H-%M-%S",
        recordFps: 60,
        recordQuality: "native",
        recordCodec: "h264",
        recordContainer: "mp4",
        recordAudio: "output",
        recordCursor: true,
        recordCountdown: 0,
        recordCopyClipboard: true,
        recordShowOutline: true,
        recordAspectRatio: "free",
        replayEnabled: false,
        replaySeconds: 30
    })

    // Live mutable settings loaded from settings.json
    property var settings: Object.assign({}, root.defaults)

    readonly property string captureType: root.settings.captureType ?? root.defaults.captureType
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

    readonly property string recordFolder: root.settings.recordFolder ?? root.defaults.recordFolder
    readonly property string recordFilename: root.settings.recordFilename ?? root.defaults.recordFilename
    readonly property int recordFps: root.settings.recordFps ?? root.defaults.recordFps
    readonly property string recordQuality: root.settings.recordQuality ?? root.defaults.recordQuality
    readonly property string recordCodec: root.settings.recordCodec ?? root.defaults.recordCodec
    readonly property string recordContainer: root.settings.recordContainer ?? root.defaults.recordContainer
    readonly property string recordAudio: root.settings.recordAudio ?? root.defaults.recordAudio
    readonly property bool recordCursor: root.settings.recordCursor ?? root.defaults.recordCursor
    readonly property int recordCountdown: root.settings.recordCountdown ?? root.defaults.recordCountdown
    readonly property bool recordCopyClipboard: root.settings.recordCopyClipboard ?? root.defaults.recordCopyClipboard
    readonly property bool recordShowOutline: root.settings.recordShowOutline ?? root.defaults.recordShowOutline
    readonly property string recordAspectRatio: root.settings.recordAspectRatio ?? root.defaults.recordAspectRatio
    readonly property bool replayEnabled: root.settings.replayEnabled ?? root.defaults.replayEnabled
    readonly property int replaySeconds: root.settings.replaySeconds ?? root.defaults.replaySeconds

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
