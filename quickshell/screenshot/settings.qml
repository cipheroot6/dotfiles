pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "qml"

// Standalone Screenshot Settings GUI mirroring lyne-dots's ScreenshotPage.qml
// Launch / toggle with:
//   $HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/screenshot/settings.qml
ShellRoot {
    id: root

    property string defaultFolder: "~/Pictures/Screenshots"
    readonly property string effectiveFolder: Theme.screenshotFolder !== "" ? Theme.screenshotFolder : root.defaultFolder
    property var ocrInstalled: null
    readonly property var ocrChoices: {
        const installed = root.ocrInstalled ?? [];
        return [...installed, ...Theme.screenshotOcrLanguages.filter(l => !installed.includes(l))];
    }
    readonly property var languageNames: ({
        eng: "English",
        por: "Português",
        spa: "Español",
        fra: "Français",
        deu: "Deutsch",
        ita: "Italiano",
        jpn: "日本語",
        chi_sim: "简体中文",
        chi_tra: "繁體中文",
        kor: "한국어",
        rus: "Русский"
    })

    function expandHome(path: string): string {
        return path.startsWith("~") ? Quickshell.env("HOME") + path.slice(1) : path;
    }

    function formatName(pattern: string): string {
        const now = new Date();
        const pad = n => String(n).padStart(2, "0");
        const fields = {
            Y: now.getFullYear(),
            y: pad(now.getFullYear() % 100),
            m: pad(now.getMonth() + 1),
            d: pad(now.getDate()),
            H: pad(now.getHours()),
            M: pad(now.getMinutes()),
            S: pad(now.getSeconds()),
            s: Math.floor(now.getTime() / 1000),
            F: `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`,
            T: `${pad(now.getHours())}:${pad(now.getMinutes())}:${pad(now.getSeconds())}`,
            "%": "%"
        };
        return pattern.replace(/%(.)/g, (match, field) => fields[field] ?? match).replace(/\//g, "-") + ".png";
    }

    function toggleLanguage(lang: string) {
        const current = Theme.screenshotOcrLanguages;
        const next = current.includes(lang) ? current.filter(l => l !== lang) : [...current, lang];
        if (next.length > 0)
            Theme.setSetting("ocrLanguages", next);
    }

    function takeScreenshot() {
        const overlayPath = Qt.resolvedUrl("shell.qml").toString().replace("file://", "");
        Quickshell.execDetached(["sh", "-c", 'sleep 0.28 && exec quickshell -p "$1"', "sh", overlayPath]);
        Qt.quit();
    }

    Process {
        running: true
        command: ["sh", "-c", 'dir="$(xdg-user-dir PICTURES 2>/dev/null)"; { [ -n "$dir" ] && [ "$dir" != "$HOME" ]; } || dir="$HOME/Pictures"; printf "%s/Screenshots" "$dir" | sed "s|^$HOME|~|"']
        stdout: StdioCollector {
            onStreamFinished: {
                if (text.trim() !== "")
                    root.defaultFolder = text.trim();
            }
        }
    }

    Process {
        running: true
        command: ["sh", "-c", "command -v tesseract >/dev/null && tesseract --list-langs 2>/dev/null | tail -n +2"]
        stdout: StdioCollector {
            onStreamFinished: {
                root.ocrInstalled = text.split("\n").map(l => l.trim()).filter(l => l !== "" && l !== "osd");
            }
        }
    }

    Process {
        id: folderPicker
        command: ["sh", "-c", 'command -v zenity >/dev/null && zenity --file-selection --directory --title="Screenshots folder" --filename="$1/" 2>/dev/null', "sh", root.expandHome(root.effectiveFolder)]
        stdout: StdioCollector {
            onStreamFinished: {
                const p = text.trim();
                if (p !== "")
                    Theme.setSetting("folder", p.replace(new RegExp("^" + Quickshell.env("HOME")), "~"));
            }
        }
    }

    // Reusable UI pieces
    component SectionCard: Rectangle {
        id: card
        property string title: ""
        default property alias content: cardCol.data

        Layout.fillWidth: true
        implicitHeight: outerCol.implicitHeight + 28
        radius: 14
        color: "#12ffffff"
        border.width: 1
        border.color: Theme.surface1Color

        ColumnLayout {
            id: outerCol
            anchors.fill: parent
            anchors.margins: 14
            spacing: 12

            Text {
                text: card.title
                color: Theme.accentColor
                font.family: Theme.font
                font.pixelSize: 12
                font.bold: true
            }

            ColumnLayout {
                id: cardCol
                Layout.fillWidth: true
                spacing: 12
            }
        }
    }

    component SettingLabel: ColumnLayout {
        id: sLabel
        property string title: ""
        property string description: ""

        Layout.fillWidth: true
        spacing: 2

        Text {
            Layout.fillWidth: true
            text: sLabel.title
            color: Theme.textColor
            font.family: Theme.font
            font.pixelSize: 13
            font.bold: true
            elide: Text.ElideRight
        }

        Text {
            Layout.fillWidth: true
            text: sLabel.description
            color: Theme.subtextColor
            font.family: Theme.font
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    component SegmentPicker: Rectangle {
        id: seg
        property var options: []   // [{ label, value, icon? }]
        property string currentValue: ""
        signal picked(string value)

        implicitHeight: 34
        implicitWidth: segRow.implicitWidth + 6
        radius: 9
        color: Theme.surface0Color
        border.width: 1
        border.color: Theme.surface1Color

        RowLayout {
            id: segRow
            anchors.fill: parent
            anchors.margins: 3
            spacing: 3

            Repeater {
                model: seg.options

                Rectangle {
                    id: opt
                    required property var modelData
                    readonly property bool active: String(opt.modelData.value) === seg.currentValue

                    Layout.fillHeight: true
                    Layout.preferredWidth: optRow.implicitWidth + 18
                    radius: 6
                    color: opt.active ? Theme.accentColor : (optMouse.containsMouse ? Theme.surface1Color : "transparent")

                    Behavior on color { ColorAnimation { duration: 120 } }

                    Row {
                        id: optRow
                        anchors.centerIn: parent
                        spacing: 6

                        Text {
                            visible: (opt.modelData.icon ?? "") !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            text: opt.modelData.icon ?? ""
                            font.family: Theme.font
                            font.pixelSize: 13
                            color: opt.active ? Theme.textReverseColor : Theme.subtextColor
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: opt.modelData.label
                            font.family: Theme.font
                            font.pixelSize: 11
                            font.bold: opt.active
                            color: opt.active ? Theme.textReverseColor : Theme.textColor
                        }
                    }

                    MouseArea {
                        id: optMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: seg.picked(opt.modelData.value)
                    }
                }
            }
        }
    }

    component TogglePill: Rectangle {
        id: tog
        property bool checked: false
        signal toggled(bool value)

        width: 44
        height: 24
        radius: 12
        color: tog.checked ? Theme.accentColor : Theme.surface1Color
        Behavior on color { ColorAnimation { duration: 120 } }

        Rectangle {
            width: 18
            height: 18
            radius: 9
            y: 3
            x: tog.checked ? parent.width - width - 3 : 3
            color: tog.checked ? Theme.textReverseColor : Theme.textColor
            Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: tog.toggled(!tog.checked)
        }
    }

    PanelWindow {
        id: win

        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "qs-overlay"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.OnDemand
        color: "transparent"

        // Dim backdrop — click outside to close
        Rectangle {
            anchors.fill: parent
            color: "#66000000"

            MouseArea {
                anchors.fill: parent
                onClicked: Qt.quit()
            }
        }

        Shortcut {
            sequence: "Escape"
            onActivated: Qt.quit()
        }

        // Centered settings panel
        Rectangle {
            id: panel
            anchors.centerIn: parent
            width: Math.min(win.width - 64, 680)
            height: Math.min(win.height - 64, 720)
            radius: 18
            color: Theme.backgroundColor
            border.width: 1
            border.color: Theme.surface2Color

            // Swallow clicks inside the card
            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 14

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        width: 38
                        height: 38
                        radius: 10
                        color: Qt.alpha(Theme.accentColor, 0.16)

                        Text {
                            anchors.centerIn: parent
                            text: "\u{f0e51}"
                            font.family: Theme.font
                            font.pixelSize: 19
                            color: Theme.accentColor
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            text: "Screenshot Settings"
                            color: Theme.textColor
                            font.family: Theme.font
                            font.pixelSize: 16
                            font.bold: true
                        }

                        Text {
                            text: "Capture overlay · Print · saved in settings.json"
                            color: Theme.subtextColor
                            font.family: Theme.font
                            font.pixelSize: 11
                        }
                    }

                    Item { Layout.fillWidth: true }

                    ActionBtn {
                        text: "Reset"
                        size: 32
                        baseColor: Theme.surface0Color
                        hoverColor: Theme.surface1Color
                        onClicked: Theme.resetDefaults()
                    }

                    ActionBtn {
                        icon: "\u{f0156}"
                        size: 32
                        baseColor: Qt.alpha(Theme.errorColor, 0.12)
                        hoverColor: Qt.alpha(Theme.errorColor, 0.25)
                        textColor: Theme.errorColor
                        onClicked: Qt.quit()
                    }
                }

                // Scrollable settings body
                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: bodyCol.implicitHeight + 8
                    boundsBehavior: Flickable.StopAtBounds

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    ColumnLayout {
                        id: bodyCol
                        width: parent.width - 6
                        spacing: 14

                        // ── Capture ──────────────────────────────────────────
                        SectionCard {
                            title: "Capture"

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                SettingLabel {
                                    title: "Opens in"
                                    description: {
                                        switch (Theme.screenshotMode) {
                                        case "window":
                                            return "Picks the window under the cursor; R, W, S and C switch modes";
                                        case "screen":
                                            return "Takes the whole monitor under the cursor; R, W, S and C switch modes";
                                        case "color":
                                            return "Magnifies the pixels under the cursor, a click copies the color";
                                        default:
                                            return "Drag to draw a region; R, W, S and C switch modes";
                                        }
                                    }
                                }

                                SegmentPicker {
                                    Layout.fillWidth: false
                                    currentValue: Theme.screenshotMode
                                    options: [
                                        { label: "Region", value: "region", icon: "\u{f0a6d}" },
                                        { label: "Window", value: "window", icon: "\u{f05af}" },
                                        { label: "Screen", value: "screen", icon: "\u{f0379}" },
                                        { label: "Color",  value: "color",  icon: "\u{f020a}" }
                                    ]
                                    onPicked: v => Theme.setSetting("mode", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                SettingLabel {
                                    title: "Color format"
                                    description: "How color mode copies it, like " + ({
                                        hex: "#e6eaf2",
                                        rgb: "rgb(230, 234, 242)",
                                        hsl: "hsl(220, 33%, 93%)"
                                    }[Theme.screenshotColorFormat] ?? "#e6eaf2")
                                }

                                SegmentPicker {
                                    currentValue: Theme.screenshotColorFormat
                                    options: [
                                        { label: "HEX", value: "hex" },
                                        { label: "RGB", value: "rgb" },
                                        { label: "HSL", value: "hsl" }
                                    ]
                                    onPicked: v => Theme.setSetting("colorFormat", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                SettingLabel {
                                    title: "Take a screenshot"
                                    description: "Closes Settings and opens the capture overlay · Print"
                                }

                                ActionBtn {
                                    icon: "\u{f0e51}"
                                    text: "Capture"
                                    size: 34
                                    baseColor: Theme.accentColor
                                    hoverColor: Qt.lighter(Theme.accentColor, 1.1)
                                    textColor: Theme.textReverseColor
                                    onClicked: root.takeScreenshot()
                                }
                            }
                        }

                        // ── After capture ────────────────────────────────────
                        SectionCard {
                            title: "After capture"

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                SettingLabel {
                                    title: "Action"
                                    description: {
                                        switch (Theme.screenshotAction) {
                                        case "copy":
                                            return "Copies it only; the notification can still save it";
                                        case "edit":
                                            return "Opens it in Satty first; saved and copied once you save there";
                                        default:
                                            return "Saves the file and copies it; the notification opens, edits or deletes it";
                                        }
                                    }
                                }

                                SegmentPicker {
                                    currentValue: Theme.screenshotAction
                                    options: [
                                        { label: "Save & copy", value: "save", icon: "\u{f0193}" },
                                        { label: "Copy only",   value: "copy", icon: "\u{f018f}" },
                                        { label: "Edit first",  value: "edit", icon: "\u{f03eb}" }
                                    ]
                                    onPicked: v => Theme.setSetting("action", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                SettingLabel {
                                    title: "Folder"
                                    description: "Empty uses your Pictures/Screenshots folder; ~ means home"
                                }

                                TextField {
                                    Layout.preferredWidth: 210
                                    text: Theme.screenshotFolder
                                    placeholderText: root.defaultFolder
                                    placeholderTextColor: Theme.surface2Color
                                    color: Theme.textColor
                                    font.family: Theme.font
                                    font.pixelSize: 11
                                    background: Rectangle {
                                        radius: 8
                                        color: Theme.surface0Color
                                        border.width: 1
                                        border.color: parent.activeFocus ? Theme.accentColor : Theme.surface1Color
                                    }
                                    onEditingFinished: Theme.setSetting("folder", text.trim())
                                }

                                ActionBtn {
                                    icon: "\u{f03cc}"
                                    size: 32
                                    baseColor: Theme.surface0Color
                                    hoverColor: Theme.surface1Color
                                    onClicked: Quickshell.execDetached(["sh", "-c", 'mkdir -p "$1" && xdg-open "$1"', "sh", root.expandHome(root.effectiveFolder)])
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                SettingLabel {
                                    title: "File name"
                                    description: root.formatName(Theme.screenshotFilename) + " · %Y %m %d %H %M %S"
                                }

                                TextField {
                                    Layout.preferredWidth: 250
                                    text: Theme.screenshotFilename
                                    placeholderText: Theme.defaults.filename
                                    placeholderTextColor: Theme.surface2Color
                                    color: Theme.textColor
                                    font.family: Theme.font
                                    font.pixelSize: 11
                                    background: Rectangle {
                                        radius: 8
                                        color: Theme.surface0Color
                                        border.width: 1
                                        border.color: parent.activeFocus ? Theme.accentColor : Theme.surface1Color
                                    }
                                    onEditingFinished: {
                                        const val = text.trim();
                                        Theme.setSetting("filename", val !== "" ? val : Theme.defaults.filename);
                                    }
                                }
                            }
                        }

                        // ── Copy text (OCR) ──────────────────────────────────
                        SectionCard {
                            title: "Copy text (OCR)"

                            SettingLabel {
                                title: "Languages"
                                description: {
                                    if (root.ocrInstalled === null)
                                        return "Looking for tesseract…";
                                    if (root.ocrInstalled.length === 0)
                                        return "Install tesseract and tesseract-data-<lang> to copy text from a selection";
                                    return "Text (T in the overlay) reads the selection in these languages";
                                }
                            }

                            Flow {
                                Layout.fillWidth: true
                                visible: (root.ocrInstalled ?? []).length > 0
                                spacing: 6

                                Repeater {
                                    model: root.ocrChoices

                                    Rectangle {
                                        id: chip
                                        required property string modelData
                                        readonly property bool active: Theme.screenshotOcrLanguages.includes(modelData)
                                        readonly property bool missing: !(root.ocrInstalled ?? []).includes(modelData)

                                        width: chipText.implicitWidth + 24
                                        height: chipText.implicitHeight + 12
                                        radius: height / 2
                                        color: chip.missing
                                            ? Qt.alpha(Theme.errorColor, 0.2)
                                            : (chip.active ? Theme.accentColor : (chipMouse.containsMouse ? Theme.surface2Color : Theme.surface1Color))

                                        Text {
                                            id: chipText
                                            anchors.centerIn: parent
                                            text: chip.missing
                                                ? (root.languageNames[chip.modelData] ?? chip.modelData) + " · missing"
                                                : (root.languageNames[chip.modelData] ?? chip.modelData)
                                            font.family: Theme.font
                                            font.pixelSize: 11
                                            font.bold: chip.active
                                            color: chip.missing ? Theme.errorColor : (chip.active ? Theme.textReverseColor : Theme.textColor)
                                        }

                                        MouseArea {
                                            id: chipMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.toggleLanguage(chip.modelData)
                                        }
                                    }
                                }
                            }
                        }

                        // ── Overlay ──────────────────────────────────────────
                        SectionCard {
                            title: "Overlay"

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                SettingLabel {
                                    title: "Dimming"
                                    description: "How dark the screen gets outside the selection"
                                }

                                Text {
                                    text: Math.round(dimSlider.value) + "%"
                                    color: Theme.textColor
                                    font.family: Theme.font
                                    font.pixelSize: 12
                                    font.bold: true
                                    Layout.preferredWidth: 38
                                    horizontalAlignment: Text.AlignRight
                                }

                                Slider {
                                    id: dimSlider
                                    Layout.preferredWidth: 160
                                    from: 0
                                    to: 90
                                    stepSize: 5
                                    value: Theme.settings.dim ?? Theme.defaults.dim
                                    onMoved: Theme.setSetting("dim", Math.round(value))

                                    background: Rectangle {
                                        x: dimSlider.leftPadding
                                        y: dimSlider.topPadding + dimSlider.availableHeight / 2 - height / 2
                                        width: dimSlider.availableWidth
                                        height: 6
                                        radius: 3
                                        color: Theme.surface1Color

                                        Rectangle {
                                            width: dimSlider.visualPosition * parent.width
                                            height: parent.height
                                            radius: 3
                                            color: Theme.accentColor
                                        }
                                    }

                                    handle: Rectangle {
                                        x: dimSlider.leftPadding + dimSlider.visualPosition * (dimSlider.availableWidth - width)
                                        y: dimSlider.topPadding + dimSlider.availableHeight / 2 - height / 2
                                        width: 16
                                        height: 16
                                        radius: 8
                                        color: Theme.textColor
                                        border.width: 2
                                        border.color: Theme.accentColor
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Guides"
                                    description: "Dashed lines from the cursor and region to the screen edges"
                                }
                                TogglePill {
                                    checked: Theme.screenshotGuides
                                    onToggled: v => Theme.setSetting("guides", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Key hints"
                                    description: "Show shortcut hints under the control bar"
                                }
                                TogglePill {
                                    checked: Theme.screenshotHints
                                    onToggled: v => Theme.setSetting("hints", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Animations"
                                    description: "Animate window and screen selection transitions"
                                }
                                TogglePill {
                                    checked: Theme.screenshotAnimations
                                    onToggled: v => Theme.setSetting("animations", v)
                                }
                            }
                        }

                        SectionCard {
                            title: "Screen Recording"

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Frame rate"
                                    description: "Target FPS for gpu-screen-recorder"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "30", value: 30 },
                                        { label: "60", value: 60 },
                                        { label: "120", value: 120 }
                                    ]
                                    currentValue: Theme.recordFps
                                    onPicked: v => Theme.setSetting("recordFps", Number(v))
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Quality"
                                    description: "Output resolution for gpu-screen-recorder"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "Native", value: "native" },
                                        { label: "720p", value: "1280x720" },
                                        { label: "1080p", value: "1920x1080" },
                                        { label: "1440p", value: "2560x1440" },
                                        { label: "2160p", value: "3840x2160" }
                                    ]
                                    currentValue: Theme.recordQuality
                                    onPicked: v => Theme.setSetting("recordQuality", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Codec"
                                    description: "Hardware video encoder"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "H.264", value: "h264" },
                                        { label: "HEVC", value: "hevc" },
                                        { label: "AV1", value: "av1" }
                                    ]
                                    currentValue: Theme.recordCodec
                                    onPicked: v => Theme.setSetting("recordCodec", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Container"
                                    description: "Output file format"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "MP4", value: "mp4" },
                                        { label: "MKV", value: "mkv" },
                                        { label: "GIF", value: "gif" }
                                    ]
                                    currentValue: Theme.recordContainer
                                    onPicked: v => Theme.setSetting("recordContainer", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Audio"
                                    description: "Default audio source for recordings"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "Mute", value: "none" },
                                        { label: "System", value: "output" },
                                        { label: "Mic", value: "input" },
                                        { label: "Both", value: "both" }
                                    ]
                                    currentValue: Theme.recordAudio
                                    onPicked: v => Theme.setSetting("recordAudio", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Countdown"
                                    description: "Delay before recording starts (recorder only)"
                                }
                                SegmentPicker {
                                    options: [
                                        { label: "0s", value: 0 },
                                        { label: "3s", value: 3 },
                                        { label: "5s", value: 5 },
                                        { label: "10s", value: 10 }
                                    ]
                                    currentValue: Theme.recordCountdown
                                    onPicked: v => Theme.setSetting("recordCountdown", Number(v))
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Show cursor"
                                    description: "Include mouse cursor in recordings"
                                }
                                TogglePill {
                                    checked: Theme.recordCursor
                                    onToggled: v => Theme.setSetting("recordCursor", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Recording frame outline"
                                    description: "Show a click-through border around the recorded area"
                                }
                                TogglePill {
                                    checked: Theme.recordShowOutline
                                    onToggled: v => Theme.setSetting("recordShowOutline", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Copy file to clipboard"
                                    description: "Copy recording URI to clipboard when finished"
                                }
                                TogglePill {
                                    checked: Theme.recordCopyClipboard
                                    onToggled: v => Theme.setSetting("recordCopyClipboard", v)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                SettingLabel {
                                    title: "Instant Replay buffer"
                                    description: "Record into a rolling buffer and save on demand"
                                }
                                TogglePill {
                                    checked: Theme.replayEnabled
                                    onToggled: v => Theme.setSetting("replayEnabled", v)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
