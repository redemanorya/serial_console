import QtQuick
import QtQuick.Controls
import EmberDesign 1.0

CheckBox {
    id: check
    hoverEnabled: true
    opacity: enabled ? 1 : 0.6
    leftPadding: DesignSystem.spaceXs
    rightPadding: DesignSystem.spaceXs
    topPadding: DesignSystem.spaceXs
    bottomPadding: DesignSystem.spaceXs
    spacing: DesignSystem.spaceSm
    font.pixelSize: DesignSystem.fontSizeMd

    indicator: Rectangle {
        implicitWidth: 16
        implicitHeight: 16
        x: check.leftPadding
        y: Math.round((check.height - height) / 2)
        radius: DesignSystem.radiusSm
        border.width: check.visualFocus ? 2 : 1
        border.color: check.visualFocus || check.hovered || check.checkState !== Qt.Unchecked
                      ? DesignSystem.accent : DesignSystem.textSecondary
        color: check.checkState !== Qt.Unchecked ? DesignSystem.accent : DesignSystem.bgPrimary
        Text {
            anchors.centerIn: parent
            color: DesignSystem.textInverse
            font.pixelSize: 13
            font.bold: true
            text: check.checkState === Qt.Checked ? "✓" : check.checkState === Qt.PartiallyChecked ? "−" : ""
        }
    }
    contentItem: Text {
        leftPadding: check.indicator.width + (check.text ? check.spacing : 0)
        text: check.text
        color: DesignSystem.textPrimary
        font: check.font
        verticalAlignment: Text.AlignVCenter
    }
}
