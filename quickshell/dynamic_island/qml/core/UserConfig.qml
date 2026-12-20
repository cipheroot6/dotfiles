pragma Singleton
import QtQuick
import Quickshell
import IslandBackend

QtObject {
    id: userConfig

    property string wallpaperPath: BackendUserConfig.wallpaperPath
    property bool petEnabled: BackendUserConfig.petEnabled
    property real workspaceOverviewWindowRadius: 12
    property string iconFontFamily: BackendUserConfig.iconFontFamily
    property string textFontFamily: BackendUserConfig.textFontFamily
    property string heroFontFamily: BackendUserConfig.heroFontFamily
    property string timeFontFamily: BackendUserConfig.timeFontFamily
    property string clockFormat: BackendUserConfig.clockFormat
    property int islandWidth: BackendUserConfig.islandWidth
    property int islandHeight: BackendUserConfig.islandHeight
    property int islandBackgroundOpacity: BackendUserConfig.islandBackgroundOpacity
    property int islandExclusiveZone: BackendUserConfig.islandExclusiveZone
    property int islandTopMargin: BackendUserConfig.islandTopMargin
    property int islandPositionX: BackendUserConfig.islandPositionX
    property int bodyFontSize: BackendUserConfig.bodyFontSize
    property int titleFontSize: BackendUserConfig.titleFontSize
    property int iconFontSize: BackendUserConfig.iconFontSize
    property bool disableAutoExpandOnTrackChange: BackendUserConfig.disableAutoExpandOnTrackChange
    property int hoverExpandAction: BackendUserConfig.hoverExpandAction
    property bool islandAutoHideEnabled: BackendUserConfig.islandAutoHideEnabled
    property int islandAutoHideDelayMs: BackendUserConfig.islandAutoHideDelayMs
    property bool islandShowWorkspaceOnAutoHide: BackendUserConfig.islandShowWorkspaceOnAutoHide
    property string tlpPermissionMode: BackendUserConfig.tlpPermissionMode
    property string tlpSudoPassword: BackendUserConfig.tlpSudoPassword
    
    // Black Hole Dropzone Items
    property var dropzoneItems: []
    
    // Set these to `0` if you want to disable the in-overview key handling.
    property int overviewCloseKey: Qt.Key_Escape
    property int overviewPreviousWorkspaceKey: Qt.Key_Left
    property int overviewNextWorkspaceKey: Qt.Key_Right
    // This registers a Hyprland global shortcut action for the workspace overview.
    property string overviewGlobalShortcutAppid: "quickshell"
    property string overviewGlobalShortcutName: "dynamic-island-overview"
    // Workspace overview mouse bindings.
    property int workspaceOverviewWorkspaceActivateButton: 1
    property int workspaceOverviewWindowDragButton: BackendUserConfig.workspaceOverviewWindowDragButton
    property int workspaceOverviewWindowFocusButton: 1
    property int workspaceOverviewWindowCloseButton: 3

    property int dynamicIslandSwipeButton: 1
    property int dynamicIslandPrimaryButton: BackendUserConfig.dynamicIslandPrimaryButton
    property string dynamicIslandPrimaryAction: BackendUserConfig.dynamicIslandPrimaryAction
    property int dynamicIslandSecondaryButton: BackendUserConfig.dynamicIslandSecondaryButton
    property string dynamicIslandSecondaryAction: BackendUserConfig.dynamicIslandSecondaryAction
    property int dynamicIslandMiddleButton: 2
    property string dynamicIslandMiddleAction: "toggleAiPrompt"
    property var dynamicIslandLeftSwipeItems: BackendUserConfig.dynamicIslandLeftSwipeItems
    
    // AI Prompt Config
    property string ollamaEndpoint: BackendUserConfig.ollamaEndpoint
    property string ollamaModel: BackendUserConfig.ollamaModel
    property string ollamaApiKey: BackendUserConfig.ollamaApiKey

    readonly property string scriptDir: (Quickshell.env("HOME") || "") + "/.local/bin/quickshell_script"
    property var scriptPaths: ({
        "button_1": scriptDir + "/wifi-menu.sh",
        "button_2": scriptDir + "/bluetooth-menu.sh",
        "button_3": scriptDir + "/wallpaper-switch.sh",
        "button_4": scriptDir + "/powermenu"
    })
    property var controlCenterActions: ([{
        "icon": "󰹑",
        "command": "$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/screenshot/settings.qml"
    }, {
        "icon": "󰕾",
        "command": "__volume_mixer__"
    }, {
        "icon": "󰄬",
        "command": "__todo__"
    }])
    property var controlCenterIcons: ({
        "charging": "",
        "brightness": "󰃟",
        "volume": "󰕾"
    })
    property var statusIcons: ({
        "default": "🎧",
        "notification": "",
        "volume": "󰕾",
        "mute": "󰝟",
        "brightnessLow": "󰃞",
        "brightnessMedium": "󰃟",
        "brightnessHigh": "󰃠",
        "charging": "",
        "discharging": "",
        "cpu": "󰻠",
        "ram": "",
        "disk": "󰋊",
        "temp": "",
        "fan": "󰈐",
        "power": "",
        "capsLockOn": "",
        "capsLockOff": "",
        "bluetooth": "󰋋"
    })

    function mouseButton(button) {
        switch (button) {
        case 1:
            return Qt.LeftButton;
        case 2:
            return Qt.MiddleButton;
        case 3:
            return Qt.RightButton;
        default:
            return typeof button === "number" ? button : Qt.NoButton;
        }
    }

    function mouseButtonsMask(buttons) {
        if (buttons === undefined || buttons === null)
            return Qt.NoButton;

        if (typeof buttons !== "string" && typeof buttons.length === "number") {
            let mask = Qt.NoButton;
            for (let index = 0; index < buttons.length; index++) mask |= mouseButton(buttons[index])
            return mask;
        }
        return mouseButton(buttons);
    }
}
