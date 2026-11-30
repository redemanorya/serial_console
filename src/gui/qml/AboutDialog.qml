import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Window {
    id: root
    width: 470
    height: 430
    minimumWidth: 430
    minimumHeight: 400
    title: "关于串口调试平台"
    color: DesignSystem.bgSecondary
    flags: Qt.Dialog
    modality: Qt.NonModal

    function open() {
        show()
        raise()
        requestActivate()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 14

        Image {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 112
            Layout.preferredHeight: 112
            source: "qrc:/icons/logo-ui.png"
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            sourceSize.width: 448
            sourceSize.height: 448
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: "串口调试平台"
            color: DesignSystem.textPrimary
            font.family: DesignSystem.fontHead
            font.pixelSize: 24
            font.bold: true
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: "版本 " + appCore.currentVersion()
            color: DesignSystem.textPrimary
            font.family: DesignSystem.fontMono
            font.pixelSize: 14
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: "Qt 6 · C++17 · Windows x64"
            color: DesignSystem.textSecondary
            font.pixelSize: 12
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: DesignSystem.border }

        Label {
            Layout.fillWidth: true
            text: "MIT License"
            horizontalAlignment: Text.AlignHCenter
            color: DesignSystem.textPrimary
            font.bold: true
        }

        Label {
            Layout.fillWidth: true
            text: "本项目采用 MIT 开源许可。\nQt 6 及其他第三方组件遵循各自的开源许可证。"
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: DesignSystem.textSecondary
            lineHeight: 1.35
        }

        Label {
            Layout.fillWidth: true
            text: "Copyright © 2026 Project Contributors"
            horizontalAlignment: Text.AlignHCenter
            color: DesignSystem.textSecondary
            font.pixelSize: 11
        }

        Item { Layout.fillHeight: true }

        Button {
            Layout.alignment: Qt.AlignHCenter
            text: "关闭"
            onClicked: root.hide()
        }
    }
}
