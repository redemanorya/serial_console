import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0
import "ReleaseNotes.js" as Releases

Window {
    id: root
    width: 540; height: 510
    minimumWidth: 470; minimumHeight: 430
    title: "关于与更新"
    color: DesignSystem.bgPrimary
    flags: Qt.Dialog
    modality: Qt.NonModal
    readonly property var updater: appCore.updater
    readonly property var info: updater.state
    readonly property string stage: appCore.updateCheckInProgress ? "checking" : (info.stage || "idle")
    readonly property bool windows: Qt.platform.os==="windows"
    readonly property string channel: windows ? (updater.installed ? "Windows 安装版" : "Windows 便携版") : Qt.platform.os
    property bool confirming: false
    property string warning
    readonly property var currentNotes: Releases.notes[appCore.currentVersion()] || []
    readonly property bool hasNotes: !!info.hasUpdate || currentNotes.length > 0
    property bool showCredits: false
    readonly property bool canVerify: windows && typeof integrityCheck !== "undefined"
    readonly property bool integrityAlert: canVerify &&
        (integrityCheck.software.state === "failed" || integrityCheck.software.state === "unavailable")
    property bool showSecurity: false
    function open() {
        showSecurity = integrityAlert && !info.hasUpdate && stage !== "error"
        showCredits = !hasNotes
        notesScroll.contentY = 0
        show()
        raise()
        requestActivate()
    }
    onShowCreditsChanged: notesScroll.contentY = 0
    onVisibleChanged: if (!visible) confirming=false
    onStageChanged: confirming=false
    function mb(n) {return ((n||0)/1048576).toFixed(1)+" MB"}
    component Caption: Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        color: DesignSystem.textSecondary
        font.family: DesignSystem.fontBody
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
    component SectionTab: AbstractButton {
        id: tab
        required property bool selected
        implicitHeight: 30
        implicitWidth: titleText.implicitWidth + 8
        hoverEnabled: true
        contentItem: Text {
            id: titleText
            text: tab.text
            font.pixelSize: 14
            font.bold: tab.selected
            color: tab.selected || tab.hovered || tab.visualFocus ? DesignSystem.accent : DesignSystem.textSecondary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 5
            color: tab.hovered || tab.visualFocus ? DesignSystem.accent10 : "transparent"
            Rectangle {
                visible: tab.selected
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: DesignSystem.accent
            }
        }
    }
    component NoteRow: RowLayout {
        id: row
        required property string category
        required property string detail
        Layout.fillWidth: true
        spacing: 12
        Rectangle {
            implicitWidth: 70
            implicitHeight: 24
            radius: 5
            color: DesignSystem.accent10
            Text {
                anchors.centerIn: parent
                text: row.category
                font.pixelSize: 12
                font.weight: Font.Medium
                color: DesignSystem.accent
            }
        }
        Caption { text: row.detail; color: DesignSystem.textPrimary }
    }
    component Card: Rectangle {
        Layout.fillWidth: true
        color: DesignSystem.bgSecondary; radius: 9; border.color: DesignSystem.border
    }
    ColumnLayout {
        anchors.fill:parent; anchors.margins:18; spacing:12
        Card {
            Layout.preferredHeight: 96
            RowLayout {
                anchors.fill:parent; anchors.margins:16; spacing:14
                Image {source:"qrc:/icons/logo-ui.png"; Layout.preferredWidth:56; Layout.preferredHeight:56; fillMode:Image.PreserveAspectFit}
                ColumnLayout {
                    Caption {text:"串口调试平台"; color:DesignSystem.textPrimary; font.pixelSize:20; font.bold:true}
                    Caption {text:"Serial Console   /   "+root.channel}
                }
                Rectangle {
                    implicitWidth:94; implicitHeight:30; color:DesignSystem.accent15; radius:6
                    Text {anchors.centerIn:parent; text:appCore.currentVersion(); color:DesignSystem.accent; font.bold:true}
                }
            }
        }
        Card {
            Layout.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 15
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16
                    SectionTab {
                        objectName: "aboutNotes"
                        visible: root.hasNotes
                        text: root.info.hasUpdate ? "更新内容  " + root.info.latestVersion : "近期更新"
                        selected: !root.showSecurity && !root.showCredits
                        onClicked: { root.showSecurity = false; root.showCredits = false }
                    }
                    SectionTab {
                        objectName: "aboutCredits"
                        text: "关于应用"
                        selected: !root.showSecurity && (root.showCredits || !root.hasNotes)
                        onClicked: { root.showSecurity = false; root.showCredits = true }
                    }
                    SectionTab {
                        objectName: "aboutIntegrity"
                        visible: root.canVerify
                        text: root.integrityAlert ? "安全校验 !" : "安全校验"
                        selected: root.showSecurity
                        onClicked: root.showSecurity = true
                    }
                    Item { Layout.fillWidth: true }
                }
                Loader {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: root.showSecurity
                    active: root.showSecurity
                    source: "IntegrityPanel.qml"
                }
                Flickable {
                    id: notesScroll
                    visible: !root.showSecurity
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: body.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    ColumnLayout {
                        id: body
                        width: notesScroll.width - 12
                        spacing: 9
                        ColumnLayout {
                            visible: !root.showCredits && !root.info.hasUpdate
                            Layout.fillWidth: true
                            spacing: 9
                            Repeater {
                                model: root.currentNotes
                                NoteRow {
                                    required property var modelData
                                    category: modelData[0]
                                    detail: modelData[1]
                                }
                            }
                        }
                        TextEdit {
                            visible: !root.showCredits && !!root.info.hasUpdate
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: root.info.releaseNotes || root.info.packageName || ""
                            textFormat: TextEdit.PlainText
                            color: DesignSystem.textPrimary
                            font.pixelSize: 13
                            wrapMode: TextEdit.Wrap
                            readOnly: true
                            selectByMouse: true
                        }
                        ColumnLayout {
                            visible: root.showCredits || !root.hasNotes
                            Layout.fillWidth: true
                            spacing: 10
                            NoteRow { category: "开发框架"; detail: "Qt 6   ·   C++17" }
                            NoteRow { category: "开源许可"; detail: "MIT License" }
                            NoteRow { category: "版权信息"; detail: "© 2026 Project Contributors" }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: DesignSystem.border }
                            Caption { text: "Qt 6 及其他第三方组件遵循各自的开源许可证。" }
                        }
                    }
                }
            }
        }
        Card {
            visible: !root.showSecurity
            Layout.preferredHeight: process.implicitHeight+30
            border.color:DesignSystem.accent
            ColumnLayout {
                id:process
                anchors.fill:parent; anchors.margins:15; spacing:8
                RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Caption {
                            objectName: "updateTitle"
                            font.pixelSize:15; font.bold:true; color:DesignSystem.textPrimary
                            text: {
                                switch(root.stage) {
                                case "checking": return "正在检查更新…"
                                case "latest": return "未发现更高版本"
                                case "found": return "发现新版本 "+root.info.latestVersion
                                case "download": return "正在下载 "+root.info.latestVersion
                                case "verify": return "正在校验签名和 SHA-256…"
                                case "ready": return root.confirming?"确认退出并更新？":"更新已就绪"
                                case "apply": return "准备重启…"
                                case "error": return root.info.hasUpdate ? "更新未完成" : "检查更新失败"
                                default: return "在线更新"
                                }
                            }
                        }
                        Caption {
                            objectName: "updateDetail"
                            Layout.minimumWidth: 0
                            color:root.stage==="error"?DesignSystem.error:DesignSystem.textSecondary
                            text: {
                                if (root.stage==="error") return root.info.errorMsg || "请稍后重试"
                                if (root.stage==="download") return root.mb(root.info.received)+(root.info.total>0?" / "+root.mb(root.info.total)+"   "+Math.floor(100*root.info.received/root.info.total)+"%":"")
                                if (root.stage==="ready") return root.confirming ? root.warning :
                                    "校验通过。重启时更新到现有"+(root.updater.installed?"安装":"便携")+"目录，保留用户设置。"
                                if ((root.stage==="latest" || root.stage==="found") && root.info.checkedAt)
                                    return (root.info.cached ? "上次检查 " : "检查时间 ") +
                                        Qt.formatDateTime(new Date(root.info.checkedAt * 1000), "MM-dd hh:mm") +
                                        "   ·   " + root.info.source
                                return root.channel
                            }
                        }
                    }
                    CommandButton {
                        objectName:"onlineUpdateAction"
                        primary:true
                        visible: root.stage!=="verify" && root.stage!=="apply" && !root.confirming
                        text: {
                            switch(root.stage) {
                            case "checking": case "download": return "取消"
                            case "ready": return "更新并重启"
                            case "found": return root.windows ? "下载更新" : "打开发布页"
                            case "error": return root.info.hasUpdate ? "重新下载":"重新检查"
                            default: return "检查更新"
                            }
                        }
                        onClicked: {
                            if (root.stage==="checking") appCore.cancelCheck()
                            else if (root.stage==="download") root.updater.cancel()
                            else if (root.stage==="ready") {root.warning=appCore.restartWarning(); root.confirming=true}
                            else if (root.info.hasUpdate && root.windows) root.updater.download()
                            else if (root.info.hasUpdate) Qt.openUrlExternally(root.info.htmlUrl)
                            else appCore.checkUpdate(true)
                        }
                    }
                }
                ProgressBar {
                    Layout.fillWidth:true
                    visible:root.stage==="download" || root.stage==="verify"
                    indeterminate:visible && (root.stage==="verify" || !(root.info.total>0))
                    value:root.info.total>0?root.info.received/root.info.total:0
                    palette.highlight:DesignSystem.accent
                }
            }
        }
        RowLayout {
            CommandButton {
                text: "重新检查"
                visible: !root.showSecurity && !!root.info.hasUpdate && (root.stage==="found" || root.stage==="error")
                onClicked: appCore.checkUpdate(true)
            }
            Item {Layout.fillWidth:true}
            CommandButton {
                text:root.confirming?"返回":root.stage==="ready"?"稍后":root.stage==="download"?"后台下载":"关闭"
                onClicked: {if(root.confirming) root.confirming=false; else root.hide()}
            }
            CommandButton {visible:root.confirming; text:"确认重启"; primary:true; onClicked:root.updater.apply()}
        }
    }
}
