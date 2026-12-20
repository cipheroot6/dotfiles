pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Quickshell.Io

Item {
    id: volumeMixerLayer

    property bool showCondition: false
    property string textFontFamily: ""
    property color backgroundColor: "transparent"
    property color textColor: "#e6eaf2"
    property color accentColor: "#ffffff"

    property bool combineActive: false
    property int btCount: 0
    readonly property string mixerScript: decodeURIComponent(String(Qt.resolvedUrl("../../bin/get_volume_mixer.py")).replace(/^file:\/\//, ""))

    anchors.fill: parent
    anchors.margins: 12
    opacity: showCondition ? 1 : 0
    visible: opacity > 0
    scale: showCondition ? 1 : 0.95

    Behavior on opacity {
        NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
    }
    Behavior on scale {
        NumberAnimation { duration: 400; easing.type: Easing.OutQuint }
    }

    function applyState(payload) {
        combineActive = !!payload.combine_active;
        btCount = payload.bt_count || 0;

        const sinks = payload.sinks || [];
        sinkModel.clear();
        for (let s = 0; s < sinks.length; s++) {
            sinkModel.append(sinks[s]);
        }

        const apps = payload.apps || [];
        let rebuild = apps.length !== mixerModel.count;
        if (!rebuild) {
            for (let i = 0; i < apps.length; i++) {
                if (mixerModel.get(i).id !== apps[i].id) {
                    rebuild = true;
                    break;
                }
            }
        }
        if (rebuild) {
            mixerModel.clear();
            for (let j = 0; j < apps.length; j++) {
                mixerModel.append(apps[j]);
            }
        } else {
            for (let k = 0; k < apps.length; k++) {
                if (Math.abs(mixerModel.get(k).volume - apps[k].volume) > 2) {
                    mixerModel.setProperty(k, "volume", apps[k].volume);
                }
            }
        }
    }

    onShowConditionChanged: {
        if (showCondition) {
            mixerPoller.restart();
            mixerFetcher.exec(["python3", mixerScript]);
        } else {
            mixerPoller.stop();
        }
    }

    Timer {
        id: mixerPoller
        interval: 2000
        repeat: true
        onTriggered: {
            if (!mixerFetcher.running && !actionRunner.running) {
                mixerFetcher.exec(["python3", volumeMixerLayer.mixerScript]);
            }
        }
    }

    Process {
        id: mixerFetcher
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    if (text.trim() === "") return;
                    volumeMixerLayer.applyState(JSON.parse(text));
                } catch (e) {}
            }
        }
    }

    Process {
        id: actionRunner
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    if (text.trim() === "") return;
                    volumeMixerLayer.applyState(JSON.parse(text));
                } catch (e) {}
            }
        }
    }

    Process {
        id: volumeSetter
    }

    ListModel { id: sinkModel }
    ListModel { id: mixerModel }

    Rectangle {
        anchors.fill: parent
        color: volumeMixerLayer.backgroundColor
        radius: 20

        Text {
            id: titleText
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.topMargin: 14
            text: "Audio Mixer"
            color: volumeMixerLayer.textColor
            font.family: volumeMixerLayer.textFontFamily
            font.pixelSize: 15
            font.bold: true
        }

        Column {
            id: outputSection
            anchors.top: titleText.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.topMargin: 10
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 6

            Row {
                width: parent.width
                spacing: 8

                Text {
                    text: "Output Devices"
                    color: volumeMixerLayer.textColor
                    font.family: volumeMixerLayer.textFontFamily
                    font.pixelSize: 12
                    opacity: 0.7
                    anchors.verticalCenter: parent.verticalCenter
                }

                Item { width: Math.max(4, parent.width - 210); height: 1 }

                Rectangle {
                    visible: volumeMixerLayer.btCount >= 2
                    width: combineLabel.implicitWidth + 16
                    height: 22
                    radius: 11
                    color: volumeMixerLayer.combineActive ? volumeMixerLayer.accentColor : "#1effffff"
                    border.width: 1
                    border.color: volumeMixerLayer.combineActive ? volumeMixerLayer.accentColor : "#30ffffff"

                    Text {
                        id: combineLabel
                        anchors.centerIn: parent
                        text: volumeMixerLayer.combineActive ? "󰓃 All BT: ON" : "󰓃 Play All BT"
                        color: volumeMixerLayer.combineActive ? "#10121a" : volumeMixerLayer.textColor
                        font.family: volumeMixerLayer.textFontFamily
                        font.pixelSize: 11
                        font.bold: volumeMixerLayer.combineActive
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (!actionRunner.running) {
                                actionRunner.exec(["python3", volumeMixerLayer.mixerScript, "--toggle-combine"]);
                            }
                        }
                    }
                }
            }

            Flow {
                id: sinkFlow
                width: parent.width
                spacing: 6

                Repeater {
                    model: sinkModel
                    delegate: Rectangle {
                        id: sinkDelegate
                        required property string name
                        required property string label
                        required property bool is_default
                        required property bool is_bt

                        width: Math.min(sinkFlow.width, sinkText.implicitWidth + 18)
                        height: 26
                        radius: 10
                        color: (!volumeMixerLayer.combineActive && sinkDelegate.is_default) ? volumeMixerLayer.accentColor : "#18ffffff"
                        border.width: 1
                        border.color: (!volumeMixerLayer.combineActive && sinkDelegate.is_default) ? volumeMixerLayer.accentColor : "#28ffffff"

                        Text {
                            id: sinkText
                            anchors.centerIn: parent
                            text: (sinkDelegate.is_bt ? "󰂯 " : "󰕾 ") + sinkDelegate.label
                            color: (!volumeMixerLayer.combineActive && sinkDelegate.is_default) ? "#10121a" : volumeMixerLayer.textColor
                            font.family: volumeMixerLayer.textFontFamily
                            font.pixelSize: 11
                            font.bold: !volumeMixerLayer.combineActive && sinkDelegate.is_default
                            elide: Text.ElideRight
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (!actionRunner.running) {
                                    actionRunner.exec(["python3", volumeMixerLayer.mixerScript, "--set-sink", sinkDelegate.name]);
                                }
                            }
                        }
                    }
                }
            }
        }

        Text {
            id: appsHeader
            anchors.top: outputSection.bottom
            anchors.left: parent.left
            anchors.topMargin: 10
            anchors.leftMargin: 14
            text: "App Volumes"
            color: volumeMixerLayer.textColor
            font.family: volumeMixerLayer.textFontFamily
            font.pixelSize: 12
            opacity: 0.7
        }

        MouseArea {
            id: listViewScrollInterceptor
            anchors.top: appsHeader.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.topMargin: 6
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.bottomMargin: 12
            onWheel: (wheel) => { wheel.accepted = true; }

            ListView {
                id: listView
                anchors.fill: parent
                clip: true
                model: mixerModel
                spacing: 10

                delegate: Item {
                    id: mixerDelegate
                    required property int index
                    required property string id
                    required property string name
                    required property real volume

                    width: listView.width
                    height: 46

                    Text {
                        id: appNameText
                        anchors.top: parent.top
                        anchors.left: parent.left
                        text: mixerDelegate.name
                        color: volumeMixerLayer.textColor
                        font.family: volumeMixerLayer.textFontFamily
                        font.pixelSize: 13
                    }

                    Text {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        text: Math.round(mixerDelegate.volume) + "%"
                        color: volumeMixerLayer.textColor
                        font.family: volumeMixerLayer.textFontFamily
                        font.pixelSize: 12
                        opacity: 0.7
                    }

                    Slider {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 20
                        from: 0
                        to: 100
                        value: mixerDelegate.volume

                        onValueChanged: {
                            if (pressed) {
                                mixerModel.setProperty(mixerDelegate.index, "volume", value);
                                if (!volumeSetter.running) {
                                    volumeSetter.exec(["pactl", "set-sink-input-volume", mixerDelegate.id, Math.round(value) + "%"]);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
