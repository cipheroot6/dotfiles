pragma ComponentBehavior: Bound
import QtQuick
import Quickshell.Io
import "../core"


Item {
    id: dropzoneLayer

    property bool showCondition: false
    property string textFontFamily: ""
    property string iconFontFamily: ""

    anchors.fill: parent
    anchors.margins: 16
    opacity: showCondition ? 1 : 0
    visible: opacity > 0
    scale: showCondition ? 1 : 0.95

    Behavior on opacity { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: 400; easing.type: Easing.OutQuint } }

    Process {
        id: copyProcess
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        radius: 20
        border.color: "#24e6eaf2"
        border.width: 1

        Text {
            id: headerText
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: clearBtn.left
            anchors.topMargin: 16
            anchors.leftMargin: 20
            text: "Black Hole Shelf"
            color: "#e6eaf2"
            font.family: dropzoneLayer.textFontFamily
            font.pixelSize: 16
            font.bold: true
        }

        MouseArea {
            id: clearBtn
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: 16
            anchors.topMargin: 16
            width: 80
            height: 24
            cursorShape: Qt.PointingHandCursor
            
            Rectangle {
                anchors.fill: parent
                radius: 8
                color: clearBtn.containsMouse ? "#f38ba8" : "#28ffffff"
                Behavior on color { ColorAnimation { duration: 150 } }
                
                Text {
                    anchors.centerIn: parent
                    text: "Clear All"
                    color: "#e6eaf2"
                    font.family: dropzoneLayer.textFontFamily
                    font.pixelSize: 12
                }
            }
            
            onClicked: {
                UserConfig.dropzoneItems = [];
            }
        }

        GridView {
            id: dropzoneGrid
            anchors.top: headerText.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 20
            anchors.topMargin: 16
            clip: true
            
            cellWidth: 80
            cellHeight: 90
            
            model: UserConfig.dropzoneItems

            delegate: Item {
                id: dropItem
                required property int index
                required property var modelData

                width: 70
                height: 80

                Rectangle {
                    id: dropCard
                    anchors.fill: parent
                    radius: 12
                    color: itemMouseArea.containsMouse ? "#1affffff" : "transparent"
                    border.color: itemMouseArea.containsMouse ? "#24e6eaf2" : "transparent"
                    border.width: 1

                    readonly property string dataStr: typeof dropItem.modelData !== "undefined" ? String(dropItem.modelData) : ""
                    readonly property bool isFile: dataStr.indexOf("file://") === 0
                    readonly property string displayStr: isFile ? dataStr.substring(dataStr.lastIndexOf("/") + 1) : dataStr
                    readonly property bool isImage: isFile && (displayStr.endsWith(".png") || displayStr.endsWith(".jpg") || displayStr.endsWith(".jpeg") || displayStr.endsWith(".gif"))

                    Image {
                        id: thumb
                        anchors.top: parent.top
                        anchors.topMargin: 8
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 32
                        height: 32
                        source: dropCard.isImage ? dropCard.dataStr : ""
                        sourceSize: Qt.size(64, 64)
                        fillMode: Image.PreserveAspectCrop
                        visible: dropCard.isImage
                    }

                    Text {
                        anchors.top: parent.top
                        anchors.topMargin: 8
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: dropCard.isFile ? "󰈔" : "󰦨"
                        font.family: dropzoneLayer.iconFontFamily
                        font.pixelSize: 32
                        color: "#ffffff"
                        visible: !dropCard.isImage
                    }

                    Text {
                        id: itemText
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        text: dropCard.displayStr
                        font.family: dropzoneLayer.textFontFamily
                        font.pixelSize: 10
                        color: "#9ca3b8"
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }

                    Item {
                        id: dragItem
                        Drag.active: itemMouseArea.drag.active
                        Drag.dragType: Drag.Automatic
                        Drag.supportedActions: Qt.CopyAction
                        Drag.mimeData: {
                            let mime = {};
                            if (dropCard.isFile) {
                                mime["text/uri-list"] = dropCard.dataStr;
                            } else {
                                mime["text/plain"] = dropCard.dataStr;
                            }
                            return mime;
                        }
                    }

                    MouseArea {
                        id: itemMouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        drag.target: dragItem

                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) {
                                const newArr = [];
                                for (let i = 0; i < UserConfig.dropzoneItems.length; i++) {
                                    if (i !== dropItem.index) newArr.push(UserConfig.dropzoneItems[i]);
                                }
                                UserConfig.dropzoneItems = newArr;
                            } else {
                                const copyData = dropCard.isFile ? dropCard.dataStr.replace("file://", "") : dropCard.dataStr;
                                copyProcess.exec(["wl-copy", copyData]);

                                const oldText = dropCard.displayStr;
                                itemText.text = "Copied!";
                                itemText.color = "#a6e3a1";

                                Qt.callLater(() => {
                                    dropzoneLayer.setTimeout(() => {
                                        itemText.text = oldText;
                                        itemText.color = "#9ca3b8";
                                    }, 1000);
                                });
                            }
                        }
                    }
                }
            }
        }
    }
    
    // JS setTimeout polyfill for QML
    Timer {
        id: delayTimer
        property var cb
        repeat: false
        onTriggered: { if (cb) cb(); }
    }
    function setTimeout(cb, delay) {
        delayTimer.cb = cb;
        delayTimer.interval = delay;
        delayTimer.start();
    }
}
