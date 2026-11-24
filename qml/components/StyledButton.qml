import QtQuick
import QtQuick.Controls.Basic
import SolverStudio

Button {
    id: root
    property bool primary: false
    property bool active: false

    implicitHeight: 30
    implicitWidth: Math.max(72, labelItem.implicitWidth + 24)
    hoverEnabled: true

    contentItem: Text {
        id: labelItem
        text: root.text
        font.family: Theme.fontSans
        font.pixelSize: 12
        font.weight: root.primary || root.active ? Font.DemiBold : Font.Medium
        color: root.primary ? "#FFFFFF"
             : (root.active ? Theme.textPrimary : (root.hovered ? Theme.textPrimary : Theme.textSecondary))
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: root.primary
               ? (root.down ? "#4338CA" : (root.hovered ? Theme.accentHover : Theme.accent))
               : (root.active ? Theme.bgActive : (root.hovered ? Theme.bgHover : Theme.bgElevated))
        border.width: root.primary ? 0 : 1
        border.color: root.active ? Theme.borderAccent : Theme.borderSubtle
        Behavior on color { ColorAnimation { duration: 90 } }
    }
}
