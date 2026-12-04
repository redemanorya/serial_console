import QtQuick
import QtQuick.Controls
import EmberDesign 1.0

Button {
    id: control
    property bool primary: false
    property bool destructive: false
    property bool selected: false

    implicitHeight: 30
    leftPadding: 8
    rightPadding: 8
    font.family: DesignSystem.fontBody
    font.pixelSize: DesignSystem.fontSizeMd
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        color: !control.enabled ? DesignSystem.textSecondary
                                : control.primary ? DesignSystem.actionText
                                : control.destructive ? DesignSystem.error
                                : control.selected ? DesignSystem.accent : DesignSystem.textPrimary
        font: control.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: DesignSystem.radiusMd
        border.width: 1
        border.color: control.visualFocus || control.selected ? DesignSystem.accent
                      : control.enabled && control.destructive ? DesignSystem.error : DesignSystem.border
        color: {
            if (!control.enabled)
                return DesignSystem.bgTertiary
            if (control.primary)
                return control.hovered || control.down ? DesignSystem.accentMuted : DesignSystem.actionFill
            if (control.selected || control.down)
                return DesignSystem.accent15
            return control.hovered ? DesignSystem.bgTertiary : DesignSystem.bgSecondary
        }
    }
}
