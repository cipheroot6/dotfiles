import QtQuick
import Quickshell
import Quickshell.Io
import "shared"
import "style/common"
import "style/wallpaper"
import "style/overview"

ShellRoot {
    id: shell

    property var mine: null
    function own() { mine = World.palette(World.hue); Theme.saved = mine }
    Component.onCompleted: own()
    Connections { target: World; function onHueChanged() { shell.own() } }
    Connections { target: Theme; function onSavedChanged() { if (Theme.saved !== shell.mine) shell.own() } }

    Variants {
        model: Quickshell.screens
        Scope {
            id: per
            required property var modelData
            Wallpaper { screen: per.modelData }
        }
    }

    LazyLoader { id: map; Overview { onDone: map.active = false } }

    function run(what) {
        if (what === "world") return World.hop()
        if (what === "widgets") return WidgetStateShared.toggle()
        if (map.active) return map.item?.close()
        Ui.target = HyprShared.focusedScreen()
        map.active = true
    }

    IpcHandler {
        target: "space"
        function toggle(what: string): void { shell.run(what) }
    }
}
