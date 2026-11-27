import QtQuick 2.12

Rectangle {
    width: 84
    height: 44
    property alias text: label.text
    signal clicked()
    signal pressed()
    signal released()

    color: mouse.pressed ? "#37474f" : "#37424f"
    border.color: "#546e7a"
    border.width: 1
    radius: 4

    Text {
        id: label
        anchors.centerIn: parent
        color: "#eceff1"
        font.pixelSize: 13
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        onClicked: parent.clicked()
        onPressed: parent.pressed()
        onReleased: parent.released()
    }
}
