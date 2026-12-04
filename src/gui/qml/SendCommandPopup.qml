pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import EmberDesign 1.0

Popup {
    id: root
    objectName: "sendCommandPopup"

    property SendCommandEditor editor
    property Item anchorItem: null
    property SerialTab targetPane: null
    property var targetPage: null
    property string targetPort: ""
    property bool historyTab: false
    property var historyEntries: []
    property string expandedUid: ""
    property string errorText: ""
    property string statusText: ""
    property bool selectingExport: false
    property var selectedCommandIds: []
    readonly property var commandIds: Array.from(appCore.quickCommands, command => command.uid)
    readonly property bool choosingFile: importDialog.visible || exportDialog.visible
    readonly property bool targetReady: !!(targetPane && targetPane.visible && targetPage
                                           && targetPane.tabPage === targetPage
                                           && targetPage.portName === targetPort)
    readonly property bool canSend: targetReady && targetPage.connected

    width: Math.min(460, Math.max(300, anchorItem ? anchorItem.width - 16 : 300))
    height: 336
    x: DesignSystem.spaceSm
    y: -height - DesignSystem.spaceXs
    margins: DesignSystem.spaceSm
    padding: 1
    focus: true
    z: 1
    closePolicy: choosingFile || (editor && editor.visible) ? Popup.NoAutoClose
                 : selectingExport ? Popup.CloseOnPressOutsideParent
                 : Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

    onTargetReadyChanged: {
        if (visible && !targetReady) {
            editor.close()
            close()
        }
    }
    onClosed: {
        importDialog.close()
        exportDialog.close()
        stopSelecting()
        targetPane = null
        targetPage = null
        targetPort = ""
        anchorItem = null
        historyEntries = []
    }
    onCommandIdsChanged: {
        if (selectingExport)
            selectedCommandIds = selectedCommandIds.filter(uid => commandIds.includes(uid))
    }

    function toggleFor(pane: SerialTab, anchor: Item) {
        const sameTarget = visible && targetPane === pane
        if (visible)
            close()
        if (sameTarget || !pane.tabPage || !pane.tabPage.portName)
            return

        targetPane = pane
        targetPage = pane.tabPage
        targetPort = targetPage.portName
        anchorItem = anchor
        showHistory(false)
        open()
    }

    function showHistory(enabled) {
        historyTab = enabled
        expandedUid = ""
        errorText = ""
        statusText = ""
        stopSelecting()
        historyEntries = enabled ? appCore.sendHistory(targetPort) : []
        commandList.positionViewAtBeginning()
    }

    function startSelecting() {
        selectingExport = true
        selectedCommandIds = []
        expandedUid = ""
        errorText = ""
        statusText = ""
        selectAllCheck.forceActiveFocus()
    }

    function stopSelecting() {
        selectingExport = false
        selectedCommandIds = []
    }

    function toggleSelection(uid) {
        if (selectedCommandIds.includes(uid))
            selectedCommandIds = selectedCommandIds.filter(selected => selected !== uid)
        else
            selectedCommandIds = selectedCommandIds.concat(uid)
    }

    function dismiss() {
        if (choosingFile)
            return
        if (selectingExport) {
            stopSelecting()
            errorText = ""
            exportTool.forceActiveFocus()
        } else {
            close()
        }
    }

    function recall(command) {
        if (!targetReady)
            return
        const pane = targetPane
        close()
        pane.fillCommand(command)
    }

    function send(command) {
        if (canSend) {
            statusText = ""
            errorText = targetPane.sendCommand(command) > 0 ? "" : "发送失败，请检查串口连接。"
        }
    }

    function timeLabel(value) {
        if (!value)
            return ""
        return "[" + Qt.formatDateTime(new Date(value), "MM-dd hh:mm:ss.zzz") + "]"
    }

    Connections {
        target: appCore
        enabled: root.visible && root.historyTab
        function onSendHistoryChanged() {
            root.historyEntries = appCore.sendHistory(root.targetPort)
        }
    }

    FileDialog {
        id: importDialog
        objectName: "importQuickCommandsDialog"
        title: "导入快捷命令"
        fileMode: FileDialog.OpenFile
        nameFilters: ["JSON 文件 (*.json)"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            const previousCount = appCore.quickCommands.length
            root.errorText = appCore.importQuickCommands(selectedFile)
            if (!root.errorText) {
                const imported = appCore.quickCommands.length - previousCount
                root.statusText = "已追加 " + imported + " 条快捷命令"
                commandList.positionViewAtEnd()
            }
        }
    }

    FileDialog {
        id: exportDialog
        objectName: "exportQuickCommandsDialog"
        title: "导出快捷命令"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["JSON 文件 (*.json)"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            const count = root.selectedCommandIds.length
            root.errorText = appCore.exportQuickCommands(selectedFile, root.selectedCommandIds)
            if (!root.errorText) {
                root.stopSelecting()
                root.statusText = "已导出 " + count + " 条快捷命令"
            }
        }
    }

    background: Rectangle {
        color: DesignSystem.bgSecondary
        border.width: 1
        border.color: DesignSystem.border
        radius: DesignSystem.radiusLg
    }

    contentItem: ColumnLayout {
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 40
            Layout.leftMargin: DesignSystem.spaceSm
            Layout.rightMargin: DesignSystem.spaceSm

            Label {
                Layout.fillWidth: true
                text: "发送到 " + root.targetPort
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: DesignSystem.textPrimary
                font.pixelSize: DesignSystem.fontSizeLg
                font.weight: DesignSystem.fontWeightMedium
            }
            CommandButton {
                text: DesignSystem.iconClose
                Accessible.name: "关闭命令面板"
                onClicked: root.close()
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: DesignSystem.border }

        Item {
            id: commandToolbar
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.margins: DesignSystem.spaceSm
            Layout.preferredHeight: stacked ? tabs.height + DesignSystem.spaceXs + tools.height
                                             : Math.max(tabs.height, tools.visible ? tools.height : 0)
            readonly property bool stacked: tools.visible
                                            && tabs.implicitWidth + DesignSystem.spaceSm + tools.implicitWidth > width

            Row {
                id: tabs
                spacing: DesignSystem.spaceXs
                CommandButton {
                    text: "快捷命令"
                    selected: !root.historyTab
                    onClicked: root.showHistory(false)
                }
                CommandButton {
                    objectName: "sendHistoryTab"
                    text: "发送记录"
                    selected: root.historyTab
                    onClicked: root.showHistory(true)
                }
            }
            Row {
                id: tools
                anchors.right: parent.right
                y: commandToolbar.stacked ? tabs.height + DesignSystem.spaceXs : 0
                visible: !root.selectingExport
                spacing: DesignSystem.spaceXs

                CommandButton {
                    objectName: "importQuickCommands"
                    visible: !root.historyTab
                    text: "导入"
                    onClicked: {
                        root.errorText = ""
                        root.statusText = ""
                        importDialog.open()
                    }
                }
                CommandButton {
                    id: exportTool
                    objectName: "exportQuickCommands"
                    visible: !root.historyTab
                    enabled: root.commandIds.length > 0
                    text: "导出"
                    onClicked: root.startSelecting()
                }
                CommandButton {
                    objectName: "sendCommandTools"
                    text: root.historyTab ? "上限 " + appCore.sendHistoryLimit : "+ 新建"
                    onClicked: {
                        if (root.historyTab)
                            root.editor.openLimit()
                        else
                            root.editor.openCommand({}, false)
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.leftMargin: DesignSystem.spaceSm
            Layout.rightMargin: DesignSystem.spaceXs
            implicitHeight: transferHeader.implicitHeight
            visible: root.selectingExport
            color: DesignSystem.bgTertiary
            radius: DesignSystem.radiusSm

            RowLayout {
                id: transferHeader
                anchors.fill: parent
                anchors.rightMargin: DesignSystem.spaceSm
                spacing: DesignSystem.spaceXs

                ExportCheckBox {
                    id: selectAllCheck
                    objectName: "selectAllQuickCommands"
                    text: "全选"
                    tristate: true
                    checkState: root.selectedCommandIds.length === 0 ? Qt.Unchecked
                              : root.selectedCommandIds.length === root.commandIds.length ? Qt.Checked
                              : Qt.PartiallyChecked
                    nextCheckState: function() {
                        return checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
                    }
                    onClicked: root.selectedCommandIds = checkState === Qt.Checked ? root.commandIds.slice() : []
                }
                Item { Layout.fillWidth: true }
                Label {
                    color: DesignSystem.textSecondary
                    font.pixelSize: DesignSystem.fontSizeSm
                    text: "已选 " + root.selectedCommandIds.length + " / " + root.commandIds.length + " 条"
                }
            }
        }

        ListView {
            id: commandList
            objectName: "sendCommandList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: DesignSystem.spaceSm
            Layout.rightMargin: DesignSystem.spaceXs
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.historyTab ? root.historyEntries : appCore.quickCommands
            ScrollBar.vertical: ScrollBar { id: listScrollbar }

            Label {
                x: (commandList.width - width) / 2
                y: (commandList.height - height) / 2
                visible: commandList.count === 0
                text: root.historyTab ? "此串口暂无发送记录" : "暂无快捷命令"
                color: DesignSystem.textSecondary
                font.pixelSize: DesignSystem.fontSizeMd
            }

            delegate: ColumnLayout {
                id: row
                required property var modelData
                readonly property bool expanded: !root.historyTab && !root.selectingExport
                                                 && root.expandedUid === modelData.uid
                readonly property bool selectedForExport: root.selectingExport
                                                          && root.selectedCommandIds.includes(modelData.uid)
                width: commandList.width - (listScrollbar.visible ? listScrollbar.width : 0)
                spacing: DesignSystem.spaceXs

                RowLayout {
                    Layout.fillWidth: true
                    spacing: DesignSystem.spaceXs

                    ExportCheckBox {
                        objectName: "quickCommandExportCheckBox"
                        visible: root.selectingExport
                        checked: row.selectedForExport
                        Accessible.name: "导出 " + row.modelData.name
                        onClicked: root.toggleSelection(row.modelData.uid)
                    }
                    ItemDelegate {
                        id: recallButton
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        padding: DesignSystem.spaceXs
                        spacing: DesignSystem.spaceXs
                        Accessible.name: (root.selectingExport ? "选择命令 " : "填入发送栏 ")
                                         + (row.modelData.name || row.modelData.payload.slice(0, 40))
                        onClicked: {
                            if (root.selectingExport)
                                root.toggleSelection(row.modelData.uid)
                            else
                                root.recall(row.modelData)
                        }

                        background: Rectangle {
                            radius: DesignSystem.radiusSm
                            color: row.selectedForExport ? DesignSystem.accent15
                                  : recallButton.hovered ? DesignSystem.bgTertiary : "transparent"
                            border.color: DesignSystem.accent
                            border.width: recallButton.visualFocus ? 1 : 0
                        }
                        contentItem: ColumnLayout {
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: (row.modelData.name || row.modelData.payload).slice(0, 200)
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                color: DesignSystem.textPrimary
                                font.pixelSize: DesignSystem.fontSizeLg
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: DesignSystem.spaceXs
                                Label {
                                    objectName: "sendCommandFormat"
                                    text: row.modelData.format === "hex" ? "HEX" : "文本"
                                    color: DesignSystem.commandFormat
                                    font.pixelSize: DesignSystem.fontSizeSm
                                    font.weight: DesignSystem.fontWeightMedium
                                    Layout.alignment: Qt.AlignTop
                                }
                                Label {
                                    visible: root.historyTab || !!row.modelData.note
                                    text: "·"
                                    color: DesignSystem.textSecondary
                                    Layout.alignment: Qt.AlignTop
                                }
                                Label {
                                    objectName: "sendCommandNote"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    visible: root.historyTab || !!row.modelData.note
                                    text: root.historyTab
                                          ? root.historyDetails(row.modelData)
                                          : (row.modelData.note || "").slice(0, 200)
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    color: root.historyTab ? DesignSystem.textSecondary : DesignSystem.commandNote
                                    font.pixelSize: DesignSystem.fontSizeSm
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: root.historyTab && !!row.modelData.name
                                text: row.modelData.payload.slice(0, 200)
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: DesignSystem.textSecondary
                                font.pixelSize: DesignSystem.fontSizeSm
                            }
                        }
                    }
                    CommandButton {
                        objectName: "sendCommandRow"
                        text: "发送"
                        primary: true
                        visible: !root.selectingExport
                        enabled: root.canSend
                        onClicked: root.send(row.modelData)
                    }
                    CommandButton {
                        visible: !root.selectingExport
                        text: root.historyTab ? "存为命令" : "⋯"
                        Accessible.name: root.historyTab ? text : "编辑或删除 " + row.modelData.name
                        selected: row.expanded
                        onClicked: {
                            if (root.historyTab)
                                root.editor.openCommand(row.modelData, false)
                            else
                                root.expandedUid = row.expanded ? "" : row.modelData.uid
                        }
                    }
                }
                RowLayout {
                    Layout.leftMargin: DesignSystem.spaceXs
                    visible: row.expanded
                    spacing: DesignSystem.spaceXs
                    CommandButton {
                        text: "编辑"
                        onClicked: root.editor.openCommand(row.modelData, true)
                    }
                    CommandButton {
                        text: "删除"
                        destructive: true
                        onClicked: root.editor.openDelete(row.modelData)
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: DesignSystem.border }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.margins: visible ? DesignSystem.spaceSm : 0
            text: root.errorText || root.statusText
            textFormat: Text.PlainText
            visible: text.length > 0
            color: root.errorText ? DesignSystem.error : DesignSystem.success
            wrapMode: Text.Wrap
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: DesignSystem.border
            visible: root.selectingExport
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.margins: DesignSystem.spaceSm
            visible: root.selectingExport
            spacing: DesignSystem.spaceXs

            Item { Layout.fillWidth: true }
            CommandButton {
                text: "取消"
                onClicked: root.dismiss()
            }
            CommandButton {
                objectName: "exportSelectedQuickCommands"
                text: "导出所选"
                primary: true
                enabled: root.selectedCommandIds.length > 0
                onClicked: {
                    const folder = exportDialog.currentFolder.toString()
                    if (folder)
                        exportDialog.selectedFile = folder.replace(/\/$/, "") + "/serial-console-commands.json"
                    exportDialog.open()
                }
            }
        }
    }

    component ExportCheckBox: CheckBox {
        id: check
        leftPadding: DesignSystem.spaceXs
        rightPadding: DesignSystem.spaceXs
        topPadding: DesignSystem.spaceXs
        bottomPadding: DesignSystem.spaceXs
        spacing: DesignSystem.spaceSm
        font.pixelSize: DesignSystem.fontSizeMd

        indicator: Rectangle {
            width: 16
            height: 16
            x: check.leftPadding
            y: Math.round((check.height - height) / 2)
            radius: DesignSystem.radiusSm
            border.width: 1
            border.color: check.visualFocus ? DesignSystem.accent : DesignSystem.border
            color: check.checkState !== Qt.Unchecked ? DesignSystem.actionFill : DesignSystem.bgPrimary
            Text {
                anchors.centerIn: parent
                color: DesignSystem.actionText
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

    function historyDetails(command) {
        const parts = [timeLabel(command.timestamp), command.source]
        if (command.format === "text")
            parts.push(command.ending === "NONE" ? "无行尾" : command.ending)
        return parts.join(" · ")
    }
}
