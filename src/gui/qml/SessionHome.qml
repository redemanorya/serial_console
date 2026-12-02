import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Item {
    id: root

    property var savedSession: ({})
    readonly property bool canResume: !!savedSession && typeof savedSession.index === "number"
    signal createRequested(int page)
    signal resumeRequested(int index)

    ColumnLayout {
        id: sections
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Math.min(48, root.width / 10)
        anchors.topMargin: Math.max(24, Math.min(76, root.height * 0.14))
        width: Math.min(640, root.width - anchors.leftMargin * 2)
        spacing: DesignSystem.spaceMd

        Text {
            text: "新建会话"
            color: DesignSystem.textPrimary
            font.family: DesignSystem.fontHead
            font.pixelSize: DesignSystem.fontSize3xl
            font.weight: Font.DemiBold
        }

        GridLayout {
            Layout.fillWidth: true
            columns: sections.width >= 460 ? 3 : 1
            rowSpacing: DesignSystem.spaceSm
            columnSpacing: DesignSystem.spaceSm

            Repeater {
                model: [
                    { label: "串口", symbol: "\u26A1" },
                    { label: "本地终端", symbol: "\u2328" },
                    { label: "SSH", symbol: "\u25CE" }
                ]

                delegate: Button {
                    id: typeButton
                    required property int index
                    required property var modelData
                    objectName: "newSessionType" + index
                    text: modelData.label
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 56
                    leftPadding: DesignSystem.spaceMd
                    rightPadding: DesignSystem.spaceMd
                    hoverEnabled: true
                    onClicked: root.createRequested(index)

                    background: Rectangle {
                        radius: DesignSystem.radiusMd
                        color: typeButton.down ? DesignSystem.bgTertiary
                                             : (typeButton.hovered ? DesignSystem.paneChrome : DesignSystem.bgSecondary)
                        border.width: 1
                        border.color: typeButton.visualFocus || typeButton.index === 0
                                      ? DesignSystem.accentMuted : DesignSystem.border
                    }

                    contentItem: RowLayout {
                        spacing: DesignSystem.spaceSm

                        Text {
                            text: typeButton.modelData.symbol + "\uFE0E"
                            color: DesignSystem.accent
                            font.family: "Segoe UI Symbol"
                            font.pixelSize: DesignSystem.fontSize2xl
                            horizontalAlignment: Text.AlignHCenter
                            Layout.preferredWidth: 20
                        }

                        Text {
                            text: typeButton.text
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: DesignSystem.fontSizeLg
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }

        ColumnLayout {
            objectName: "resumeSection"
            visible: root.canResume
            Layout.fillWidth: true
            Layout.topMargin: DesignSystem.spaceLg
            spacing: DesignSystem.spaceSm

            Text {
                text: "继续会话"
                color: DesignSystem.textPrimary
                font.family: DesignSystem.fontHead
                font.pixelSize: DesignSystem.fontSize3xl
                font.weight: Font.DemiBold
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: resumeRow.implicitHeight + 2 * DesignSystem.spaceMd
                color: DesignSystem.paneChrome
                border.width: 1
                border.color: DesignSystem.border
                radius: DesignSystem.radiusMd

                RowLayout {
                    id: resumeRow
                    anchors.fill: parent
                    anchors.margins: DesignSystem.spaceMd
                    spacing: DesignSystem.spaceMd

                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: DesignSystem.accent
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: root.canResume ? root.savedSession.summary : ""
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: DesignSystem.fontSizeLg
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            visible: root.canResume && root.savedSession.serial
                            text: "可用"
                            color: DesignSystem.textSecondary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: DesignSystem.fontSizeSm
                        }
                    }

                    Button {
                        id: resumeButton
                        objectName: "openSavedSession"
                        text: "打开会话"
                        enabled: root.canResume
                        leftPadding: DesignSystem.spaceMd
                        rightPadding: DesignSystem.spaceMd
                        Layout.preferredHeight: 34
                        hoverEnabled: true
                        onClicked: root.resumeRequested(root.savedSession.index)

                        background: Rectangle {
                            radius: DesignSystem.radiusMd
                            color: resumeButton.hovered ? DesignSystem.accentHover : DesignSystem.accent
                            border.width: resumeButton.visualFocus ? 2 : 0
                            border.color: DesignSystem.textPrimary
                        }

                        contentItem: Text {
                            text: resumeButton.text
                            color: DesignSystem.textInverse
                            font.family: DesignSystem.fontBody
                            font.pixelSize: DesignSystem.fontSizeMd
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }
}
