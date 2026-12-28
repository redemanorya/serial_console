import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import EmberDesign 1.0

Flickable {
    id: panel
    clip: true
    contentWidth: width
    contentHeight: body.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    readonly property var software: integrityCheck.software
    readonly property var pkg: integrityCheck.package
    readonly property bool busy: integrityCheck.busy
    readonly property bool compact: height < 220

    component LabelText: Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.family: DesignSystem.fontBody
        font.pixelSize: 13
        color: DesignSystem.textSecondary
    }
    component Status: LabelText {
        required property var details
        required property string emptyText
        text: details.message || emptyText
        color: details.state === "passed" ? DesignSystem.success :
               details.state === "failed" ? DesignSystem.error :
               details.state === "unavailable" ? DesignSystem.warning : DesignSystem.textSecondary
    }
    FileDialog {
        id: picker
        title: "选择待校验的 Windows 软件包"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Windows 软件包 (*.zip *.exe)"]
        onAccepted: integrityCheck.checkPackage(selectedFile)
    }

    ColumnLayout {
        id: body
        width: panel.width - 10
        spacing: panel.compact ? 5 : 10
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "当前软件"; color: DesignSystem.textPrimary; font.bold: true; font.pixelSize: 15 }
            CommandButton {
                objectName: "checkSoftware"
                text: panel.software.state === "checking" ? "取消检查" : "完整检查"
                enabled: !panel.busy || panel.software.state === "checking"
                onClicked: panel.busy ? integrityCheck.cancel() : integrityCheck.checkSoftware(true)
            }
        }
        Status {
            objectName: "softwareStatus"
            details: panel.software
            emptyText: "启动后自动检查关键文件。完整检查覆盖清单内的全部文件。"
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: DesignSystem.border
        }
        LabelText { text: "本地软件包"; color: DesignSystem.textPrimary; font.bold: true; font.pixelSize: 15 }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: dropLayout.implicitHeight + (panel.compact ? 14 : 24)
            color: drop.containsDrag ? DesignSystem.accent15 : DesignSystem.bgPrimary
            border.color: drop.containsDrag ? DesignSystem.accent : DesignSystem.border
            radius: 8
            DropArea {
                id: drop
                objectName: "integrityDrop"
                anchors.fill: parent
                enabled: !panel.busy
                onEntered: drag => { drag.accepted = drag.hasUrls && drag.urls.length === 1 }
                onDropped: event => {
                    if (event.hasUrls && event.urls.length === 1) {
                        integrityCheck.checkPackage(event.urls[0])
                        event.accept(Qt.CopyAction)
                    }
                }
            }
            ColumnLayout {
                id: dropLayout
                anchors.centerIn: parent
                width: parent.width - 24
                spacing: panel.compact ? 4 : 8
                RowLayout {
                    Layout.fillWidth: true
                    LabelText { text: "拖入 ZIP 或 Setup.exe"; color: DesignSystem.textPrimary }
                    CommandButton {
                        objectName: "choosePackage"
                        primary: true
                        text: panel.pkg.state === "checking" ? "取消校验" : "选择文件"
                        enabled: !panel.busy || panel.pkg.state === "checking"
                        onClicked: panel.busy ? integrityCheck.cancel() : picker.open()
                    }
                }
                LabelText {
                    visible: !!panel.pkg.file
                    text: panel.pkg.file || ""
                    font.pixelSize: 12
                }
                Status {
                    objectName: "packageStatus"
                    details: panel.pkg
                    emptyText: "缺少校验文件或签名时从 GitHub 获取。软件包仅在本机读取。"
                }
            }
        }
    }
}
