import QtQuick 2.12

// 长按步进按钮：按下即开始连续步进，松开/取消必定停止，避免 Core 侧一直连调。
Rectangle {
    property alias text: label.text
    property alias active: mouse.pressed

    signal pressed()
    signal released()

    width: 84
    height: 44
    color: mouse.pressed ? "#1976d2" : "#37424f"
    border.color: mouse.pressed ? "#4fc3f7" : "#546e7a"
    border.width: mouse.pressed ? 2 : 1
    radius: 4

    Text {
        id: label
        anchors.centerIn: parent
        color: "#ffffff"
        font.pixelSize: 13
        font.bold: mouse.pressed
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        preventStealing: true
        onPressed: {
            parent.pressed()
        }
        onReleased: {
            parent.released()
        }
        onCanceled: {
            // 触摸被系统手势抢走时也要停止，不能让 Core 侧继续连调。
            if (mouse.pressed)
                parent.released()
        }
    }

    // 触手滑出按钮再松开时，MouseArea 仍会收到 released；这里只做视觉保底。
    onVisibleChanged: {
        if (!visible && mouse.pressed)
            released()
    }
}
