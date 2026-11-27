import QtQuick 2.12
import QtQuick.Window 2.12

Window {
    id: root
    width: 1920
    height: 720
    color: "#1b1e24"
    visible: true

    property color panel: "#272c35"
    property color accent: "#4fc3f7"

    function fmtFreq(kHz) {
        return (kHz / 100).toFixed(2) + " MHz  (" + kHz + " kHz)"
    }

    Text {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: 16
        text: "HSRadio Core UI Test"
        color: root.accent
        font.pixelSize: 22
        font.bold: true
    }

    // —— 状态面板 ——
    Rectangle {
        id: statusPanel
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 16
        anchors.topMargin: 54
        height: 132
        color: root.panel
        radius: 6

        Text {
            id: freqText
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 14
            text: "频率: " + (radio.freqKHz > 0 ? root.fmtFreq(radio.freqKHz) : "--")
            color: "#ffffff"
            font.pixelSize: 26
        }
        Text {
            id: stateText
            anchors.top: freqText.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.topMargin: 8
            text: "Core=" + (radio.ready ? "ready" : "offline")
                  + "   波段=" + radio.band
                  + "   播放=" + (radio.playing ? "on" : "off")
                  + "   静音=" + (radio.hardwareMuted ? "on" : "off")
                  + "   搜台=" + (radio.searching ? "yes" : "no")
                  + "   连调=" + (radio.stepRepeating ? "yes" : "no")
            color: "#c8d0da"
            font.pixelSize: 14
        }
        Text {
            id: signalText
            anchors.top: stateText.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.topMargin: 6
            text: "RSSI=" + radio.rssi + "  USN=" + radio.usn + "  WAM=" + radio.wam
                  + "  OFFSET=" + radio.offset + "  MOD=" + radio.modulation
                  + "  STEREO=" + (radio.stereo ? "yes" : "no")
            color: "#90a4ae"
            font.pixelSize: 13
        }
        Text {
            id: statusLine
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.bottomMargin: 10
            text: "状态: " + radio.status
            color: root.accent
            font.pixelSize: 13
        }
    }

    // —— 操作按钮区 ——
    Rectangle {
        id: controlPanel
        anchors.top: statusPanel.bottom
        anchors.left: parent.left
        anchors.margins: 16
        anchors.topMargin: 12
        width: 380
        height: 420
        color: root.panel
        radius: 6

        Grid {
            anchors.fill: parent
            anchors.margins: 12
            rows: 7
            columns: 4
            spacing: 8

            Button { text: "Play";    onClicked: radio.play() }
            Button { text: "Stop";    onClicked: radio.stop() }
            Button { text: "FM";      onClicked: radio.setBand("FM") }
            Button { text: "AM";      onClicked: radio.setBand("AM") }

            Button { text: "Tune +";  onClicked: radio.tuneUp() }
            Button { text: "Tune -";  onClicked: radio.tuneDown() }
            Button { text: "Mute";    onClicked: radio.setMute(true) }
            Button { text: "Unmute";  onClicked: radio.setMute(false) }

            Button { text: "Seek +";  onClicked: radio.seek(true, "next") }
            Button { text: "Seek -";  onClicked: radio.seek(false, "next") }
            Button { text: "StopSeek";onClicked: radio.stopSeek() }
            Button { text: "Refresh"; onClicked: radio.refreshSignal() }

            Button { text: "Step +";  onPressed: radio.startStepRepeat(true);  onReleased: radio.stopStepRepeat() }
            Button { text: "Step -";  onPressed: radio.startStepRepeat(false); onReleased: radio.stopStepRepeat() }
            Button { text: "Restore"; onClicked: radio.restore() }
            Button { text: "Reset";   onClicked: radio.factoryReset() }

            Button { text: "AddFav";  onClicked: radio.addFavorite(radio.freqKHz > 0 ? radio.freqKHz : 94900, "UI") }
            Button { text: "DelFav";  onClicked: radio.removeFavorite(radio.band + "-" + (radio.freqKHz > 0 ? radio.freqKHz : 94900)) }
            Button { text: "Clear";   onClicked: radio.clearStations(radio.band) }
            Button { text: "Quit";    onClicked: radio.quit() }
        }
    }

    // —— 频率输入 ——
    Rectangle {
        id: freqPanel
        anchors.top: controlPanel.bottom
        anchors.left: parent.left
        anchors.margins: 16
        anchors.topMargin: 12
        width: 380
        height: 76
        color: root.panel
        radius: 6

        TextInput {
            id: freqInput
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            width: 220
            height: 30
            text: "94900"
            color: "#ffffff"
            font.pixelSize: 16
            inputMethodHints: Qt.ImhDigitsOnly
        }
        Button {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 12
            text: "Set kHz"
            onClicked: {
                var f = parseInt(freqInput.text, 10)
                if (!isNaN(f) && f > 0)
                    radio.setFrequency(f)
            }
        }
        Text {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.bottomMargin: 8
            text: "输入 kHz；FM 例 94900，AM 例 621"
            color: "#90a4ae"
            font.pixelSize: 12
        }
    }

    // —— 电台列表 ——
    Rectangle {
        id: listPanel
        anchors.top: statusPanel.bottom
        anchors.right: parent.right
        anchors.margins: 16
        anchors.topMargin: 12
        width: 430
        height: 250
        color: root.panel
        radius: 6

        Text {
            id: stationsTitle
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            text: "电台列表 (" + radio.band + ")"
            color: root.accent
            font.pixelSize: 15
        }
        ListView {
            anchors.top: stationsTitle.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 12
            clip: true
            model: radio.stations
            delegate: Text {
                text: modelData
                color: "#d7dee8"
                font.pixelSize: 12
                width: listPanel.width - 30
                elide: Text.ElideRight
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        var parts = modelData.split("  ")
                        if (parts.length >= 2) {
                            var f = parseInt(parts[1], 10)
                            if (!isNaN(f)) radio.setFrequency(f)
                        }
                    }
                }
            }
        }
    }

    // —— 收藏列表 ——
    Rectangle {
        id: favPanel
        anchors.top: listPanel.bottom
        anchors.right: parent.right
        anchors.margins: 16
        anchors.topMargin: 12
        width: 430
        height: 250
        color: root.panel
        radius: 6

        Text {
            id: favTitle
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            text: "收藏"
            color: root.accent
            font.pixelSize: 15
        }
        ListView {
            anchors.top: favTitle.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 12
            clip: true
            model: radio.favorites
            delegate: Text {
                text: modelData
                color: "#d7dee8"
                font.pixelSize: 12
                width: favPanel.width - 30
                elide: Text.ElideRight
            }
        }
    }

}
