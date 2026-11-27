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

    // 项目口径：频率一律 kHz；FM 87500~108000 kHz → 87.5~108.0 MHz（除以 1000）。
    // AM 531~1602 kHz 用 MHz 显示不直观（0.53~1.60），直接显示 kHz。
    function fmtFreq(kHz, band) {
        if (band === "AM")
            return kHz + " kHz"
        return (kHz / 1000).toFixed(1) + " MHz  (" + kHz + " kHz)"
    }

    Text {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: 16
        text: qsTr("Radio Test UI")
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
            text: "Freq: " + (Radio.freqKHz > 0 ? root.fmtFreq(Radio.freqKHz, Radio.band) : "--")
            color: "#ffffff"
            font.pixelSize: 26
        }
        Text {
            id: stateText
            anchors.top: freqText.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.topMargin: 8
            text: "Core=" + (Radio.ready ? "ready" : "offline")
                  + "   Band=" + Radio.band
                  + "   Playing=" + (Radio.playing ? "on" : "off")
                  + "   Favorite=" + (Radio.currentFavorite ? "yes" : "no")
                  + "   Muted=" + (Radio.hardwareMuted ? "on" : "off")
                  + "   Searching=" + (Radio.searching ? ("yes @" + Radio.seekProgressKHz + " kHz") : "no")
                  + "   Stepping=" + (Radio.stepRepeating ? "yes" : "no")
            color: "#c8d0da"
            font.pixelSize: 14
        }
        Text {
            id: signalText
            anchors.top: stateText.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.topMargin: 6
            text: "RSSI=" + Radio.rssi + "  USN=" + Radio.usn + "  WAM=" + Radio.wam
                  + "  OFFSET=" + Radio.offset + "  MOD=" + Radio.modulation
                  + "  STEREO=" + (Radio.stereo ? "yes" : "no")
            color: "#90a4ae"
            font.pixelSize: 13
        }
        Text {
            id: statusLine
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.bottomMargin: 10
            text: "Status: " + Radio.status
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
        height: 380
        color: root.panel
        radius: 6

        Grid {
            anchors.fill: parent
            anchors.margins: 12
            rows: 8
            columns: 4
            spacing: 8

            Button { text: "Play";    onClicked: Radio.play() }
            Button { text: "Stop";    onClicked: Radio.stop() }
            Button { text: "FM";      onClicked: Radio.setBand("FM") }
            Button { text: "AM";      onClicked: Radio.setBand("AM") }

            Button { text: "Tune +";  onClicked: Radio.tuneUp() }
            Button { text: "Tune -";  onClicked: Radio.tuneDown() }
            Button { text: "Mute";    onClicked: Radio.setMute(true) }
            Button { text: "Unmute";  onClicked: Radio.setMute(false) }

            Button { text: "Full +";  onClicked: Radio.seek(true, "full") }
            Button { text: "Full -";  onClicked: Radio.seek(false, "full") }
            Button { text: "Next +";  onClicked: Radio.seek(true, "next") }
            Button { text: "Next -";  onClicked: Radio.seek(false, "next") }

            Button { text: "Cancel";    onClicked: Radio.stopSeek() }
            Button { text: "Cancel300"; onClicked: Radio.seekCancelAfter(true, "next", 300) }
            Button { text: "CancelF300";onClicked: Radio.seekCancelAfter(true, "full", 300) }
            Button { text: "Refresh";   onClicked: Radio.refreshSignal() }

            StepButton { text: "Step +";  onPressed: Radio.startStepRepeat(true);  onReleased: Radio.stopStepRepeat() }
            StepButton { text: "Step -";  onPressed: Radio.startStepRepeat(false); onReleased: Radio.stopStepRepeat() }
            Button { text: "Restore"; onClicked: Radio.restore() }
            Button { text: "Reset";   onClicked: Radio.factoryReset() }

            Button { text: "AddFav";  onClicked: Radio.addFavorite(Radio.freqKHz > 0 ? Radio.freqKHz : 94900, "UI") }
            Button { text: "DelFav";  onClicked: Radio.removeFavorite(Radio.band + "-" + (Radio.freqKHz > 0 ? Radio.freqKHz : 94900)) }
            Button { text: "Clear";   onClicked: Radio.clearStations(Radio.band) }
            Button { text: "Quit";    onClicked: Radio.quit() }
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
        height: 150
        color: root.panel
        radius: 6

        // 车机没有物理/虚拟键盘：输入框只读，内容全部由下方数字键盘写入。
        Rectangle {
            id: freqField
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            width: 120
            height: 34
            color: "#1b2028"
            border.color: "#546e7a"
            border.width: 1
            radius: 3

            Text {
                anchors.centerIn: parent
                text: freqInput.text.length > 0 ? freqInput.text : "0"
                color: "#ffffff"
                font.pixelSize: 18
            }
        }
        TextInput {
            id: freqInput
            visible: false
            maximumLength: 6
            validator: RegExpValidator { regExp: /[0-9]{0,6}/ }
            text: "94900"
        }
        Row {
            id: btnInput
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 12
            spacing: 6
            Button {
                width: 84
                height: 34
                text: "Set kHz"
                onClicked: {
                    var f = parseInt(freqInput.text, 10)
                    if (!isNaN(f) && f > 0)
                        Radio.setFrequency(f)
                }
            }
            Button {
                width: 38
                height: 34
                text: "<"
                onClicked: freqInput.text = freqInput.text.slice(0, -1)
            }
            Button {
                width: 38
                height: 34
                text: "Del"
                onClicked: freqInput.text = ""
            }
        }
        // 数字键盘：0-9 追加一位、< 退格、Del 清空；输入框最多 6 位。
        Row {
            id: keypadRow
            anchors.top: btnInput.bottom
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.topMargin: 12
            spacing: 6
            Repeater {
                model: 10
                Button {
                    width: 30
                    height: 34
                    text: model.index
                    onClicked: {
                        var next = freqInput.text + model.index
                        freqInput.text = next.length > 6 ? next.slice(0, 6) : next
                    }
                }
            }
        }
        Text {
            anchors.top: keypadRow.bottom
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.topMargin: 4
            text: "Input kHz；FM e.g. 94900，AM e.g. 621"
            color: "#90a4ae"
            font.pixelSize: 12
        }
    }

    // —— 电台列表 ——
    Rectangle {
        id: listPanel
        anchors.top: statusPanel.bottom
        anchors.left: controlPanel.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        width: 430
        height: 250
        color: root.panel
        radius: 6

        Text {
            id: stationsTitle
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            text: "Stations (" + Radio.band + ")"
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
            model: Radio.stations
            delegate: Text {
                text: modelData
                color: "#d7dee8"
                font.pixelSize: 13
                width: listPanel.width - 30
                height: 24
                elide: Text.ElideRight
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        var parts = modelData.split("  ")
                        if (parts.length >= 2) {
                            var f = parseInt(parts[1], 10)
                            if (!isNaN(f)) Radio.setFrequency(f)
                        }
                    }
                }
            }
        }
    }

    // —— 收藏列表 ——
    Rectangle {
        id: favPanel
        anchors.top: statusPanel.bottom
        anchors.left: listPanel.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        width: 430
        height: 250
        color: root.panel
        radius: 6

        Text {
            id: favTitle
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 12
            text: "Favorites"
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
            model: Radio.favorites
            delegate: Text {
                text: modelData
                color: "#d7dee8"
                font.pixelSize: 13
                width: favPanel.width - 30
                height: 24
                elide: Text.ElideRight
            }
        }
    }

}
