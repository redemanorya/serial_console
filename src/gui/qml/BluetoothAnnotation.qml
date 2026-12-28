import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

// Only derived values are rendered here. Copy, search and export use the
// unmodified log row, never the visual contents of this component.
Rectangle {
    id: panel
    required property var frame
    property bool expanded: !!frame.expanded
    property int pixels: DesignSystem.fontSizeMd
    readonly property int bodySize: Math.max(12, pixels)
    readonly property bool invalid: frame.validation === "invalid"
    readonly property bool mixed: !!frame.mixed_log
    readonly property color ink: {
        const dark = DesignSystem.isDark
        if (!frame.complete || invalid || mixed) return dark ? "#F4CB8E" : "#814C0F"
        switch (frame.type) {
        case "EVT": return dark ? "#91DEBC" : "#106444"
        case "LMP": return dark ? "#CEB5FB" : "#68459D"
        case "ACL": return dark ? "#8ADCDC" : "#04646D"
        case "SCO": return dark ? "#F1ADC6" : "#90375F"
        case "ISO": return dark ? "#DDD99A" : "#65580C"
        default: return dark ? "#9ACBFF" : "#155A9A"
        }
    }
    color: DesignSystem.bgSecondary
    radius: 4
    implicitHeight: stack.implicitHeight + 10
    Rectangle { width: 3; height: parent.height; color: panel.ink; radius: 1 }
    ColumnLayout {
        id: stack
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.leftMargin: 9; anchors.rightMargin: 8; anchors.topMargin: 5
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 5
            Text {
                text: panel.expanded ? "▾" : "▸"
                font.pixelSize: panel.bodySize
                color: panel.ink
                Layout.alignment: Qt.AlignTop
            }
            Text {
                objectName: "btFrameTitle"
                Layout.fillWidth: true
                Layout.minimumWidth: 1
                text: (frame.direction ? frame.direction + "  " : "")
                      + (panel.mixed ? "疑似日志混入 · " : "")
                      + (panel.invalid ? "参数异常 · " : "") + (frame.title || "")
                textFormat: Text.PlainText
                color: panel.ink
                font.family: DesignSystem.fontBody
                font.pixelSize: panel.bodySize
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
        }
        Loader {
            Layout.fillWidth: true
            active: panel.expanded
            visible: active
            sourceComponent: ColumnLayout {
                spacing: 3
                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 1
                    text: (panel.frame.raw || "") + (panel.invalid
                          ? "    " + panel.frame.size + " / " + panel.frame.expected_size + " B" : "")
                    textFormat: Text.PlainText
                    color: DesignSystem.textPrimary
                    font.family: DesignSystem.fontMono
                    font.pixelSize: panel.bodySize
                    wrapMode: Text.Wrap
                }
                Text {
                    objectName: "btFrameWarnings"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 1
                    text: (panel.frame.warnings || []).join("\n")
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    color: panel.ink
                    font.pixelSize: panel.bodySize
                    wrapMode: Text.Wrap
                }
                Text {
                    objectName: "btFrameHint"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 1
                    text: panel.frame.context_hint ? "推测 · " + panel.frame.context_hint : ""
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    color: DesignSystem.textSecondary
                    font.pixelSize: panel.bodySize
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: panel.frame.fields || []
                    delegate: GridLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        columns: panel.width >= panel.bodySize*17 ? 2 : 1
                        rowSpacing: 0
                        columnSpacing: 9
                        Text {
                            Layout.preferredWidth: parent.columns===1 ? -1 : panel.bodySize*7
                            Layout.fillWidth: parent.columns===1
                            Layout.alignment: Qt.AlignTop
                            text: modelData.label
                            textFormat: Text.PlainText
                            color: panel.ink
                            wrapMode: Text.Wrap
                            font.pixelSize: panel.bodySize
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 1
                            Layout.alignment: Qt.AlignTop
                            text: modelData.value
                            textFormat: Text.PlainText
                            color: DesignSystem.textPrimary
                            wrapMode: Text.Wrap
                            font.pixelSize: panel.bodySize
                        }
                    }
                }
            }
        }
    }
}
