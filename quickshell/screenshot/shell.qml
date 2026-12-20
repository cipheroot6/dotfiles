import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import "."

// Entry point for standalone screenshot overlay:
//   quickshell -p "$HOME/.config/quickshell/screenshot/shell.qml"
//
// Starts immediately in the configured mode (default: region), captures all
// monitors with `grim -l 0`, shows the overlay, and quits cleanly when finished
// or cancelled. Optional mode override via LYNE_SS_MODE=region|window|screen|color
// and action override via LYNE_SS_ACTION=save|copy|edit.
ShellRoot {
    id: root

    ScreenshotManager {
        id: manager

        onDone: Qt.quit()
    }

    Component.onCompleted: {
        const mode = Quickshell.env("LYNE_SS_MODE");
        const action = Quickshell.env("LYNE_SS_ACTION");
        manager.startCapture(mode || Theme.screenshotMode, action || Theme.screenshotAction);
    }
}
