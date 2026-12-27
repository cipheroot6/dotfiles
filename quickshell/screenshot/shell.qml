import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import "qml"

// Entry point for unified capture overlay (screenshot + screen recording):
//   quickshell -p "$HOME/.config/quickshell/screenshot/shell.qml"
//
// Optional overrides:
//   LYNE_CAPTURE_TYPE=screenshot|record
//   LYNE_SS_MODE=region|window|screen|color
//   LYNE_SS_ACTION=save|copy|edit
ShellRoot {
    id: root

    ScreenshotManager {
        id: manager

        onDone: Qt.quit()
    }

    Component.onCompleted: {
        const captureType = Quickshell.env("LYNE_CAPTURE_TYPE");
        const mode = Quickshell.env("LYNE_SS_MODE");
        const action = Quickshell.env("LYNE_SS_ACTION");
        manager.startCapture(mode || Theme.screenshotMode, action || Theme.screenshotAction, captureType || Theme.captureType);
    }
}
