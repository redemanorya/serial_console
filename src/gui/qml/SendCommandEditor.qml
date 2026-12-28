import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0
import "LineEndings.js" as Endings

ResizablePopup {
    id: root
    objectName: "sendCommandEditor"
    defaultWidth: 450
    defaultHeight: 440
    minimumWidth: 360
    minimumHeight: mode === "command" ? 260 : 195
    title: mode === "limit" ? "发送记录上限"
           : mode === "delete" ? "删除快捷命令"
           : commandUid ? "编辑快捷命令" : "新建快捷命令"

    property string mode: "command"
    property string commandUid: ""
    property string commandName: ""
    property string errorText: ""

    palette.base: DesignSystem.bgPrimary
    palette.text: DesignSystem.textPrimary
    palette.button: DesignSystem.bgTertiary
    palette.buttonText: DesignSystem.textPrimary
    palette.highlight: DesignSystem.accent
    palette.highlightedText: DesignSystem.textInverse

    function openCommand(command, editing) {
        mode = "command"
        commandUid = editing ? command.uid : ""
        nameInput.text = command.name || ""
        noteInput.text = command.note || ""
        payloadInput.text = command.payload || ""
        formatInput.currentIndex = command.format === "hex" ? 1 : 0
        endingInput.currentIndex = Math.max(0, endingInput.indexOfValue(command.ending))
        errorText = ""
        requestedGeometry = Qt.rect(-1, -1, defaultWidth, defaultHeight)
        open()
        nameInput.forceActiveFocus()
    }

    function openDelete(command) {
        mode = "delete"
        commandName = command.name
        commandUid = command.uid
        errorText = ""
        requestedGeometry = Qt.rect(-1, -1, defaultWidth, 205)
        open()
    }

    function openLimit() {
        mode = "limit"
        limitInput.value = appCore.sendHistoryLimit
        errorText = ""
        requestedGeometry = Qt.rect(-1, -1, defaultWidth, 205)
        open()
    }

    function submit() {
        if (mode === "delete") {
            errorText = appCore.removeQuickCommand(commandUid)
        } else if (mode === "limit") {
            errorText = appCore.setSendHistoryLimit(limitInput.value)
        } else {
            errorText = appCore.saveQuickCommand({
                uid: commandUid,
                name: nameInput.text,
                note: noteInput.text,
                format: formatInput.currentIndex === 1 ? "hex" : "text",
                ending: endingInput.currentValue,
                payload: payloadInput.text
            })
        }
        if (!errorText)
            close()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: DesignSystem.spaceMd
        spacing: DesignSystem.spaceSm

        ScrollView {
            id: formScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: formScroll.availableWidth
                spacing: DesignSystem.spaceSm

                ColumnLayout {
                    visible: root.mode === "command"
                    Layout.fillWidth: true
                    spacing: DesignSystem.spaceSm

                    FormLabel { text: "名称" }
                    CommandField {
                        id: nameInput
                        objectName: "quickCommandName"
                        Accessible.name: "命令名称"
                    }
                    FormLabel { text: "备注（可选）" }
                    CommandField {
                        id: noteInput
                        objectName: "quickCommandNote"
                        Accessible.name: "命令备注"
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: DesignSystem.spaceSm
                        FormLabel { text: "格式" }
                        ComboBox {
                            id: formatInput
                            objectName: "quickCommandFormat"
                            Layout.preferredWidth: 84
                            model: ["文本", "HEX"]
                            Accessible.name: "发送格式"
                        }
                        FormLabel { visible: endingInput.visible; text: "行尾" }
                        ComboBox {
                            id: endingInput
                            objectName: "quickCommandEnding"
                            visible: formatInput.currentIndex === 0
                            Layout.preferredWidth: 124
                            model: Endings.choices
                            textRole: "label"
                            valueRole: "code"
                            Accessible.name: "文本行尾"
                        }
                        Item { Layout.fillWidth: true }
                    }

                    FormLabel { text: "发送内容" }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 108
                        contentWidth: availableWidth
                        clip: true
                        background: Rectangle {
                            color: DesignSystem.bgPrimary
                            border.color: payloadInput.activeFocus ? DesignSystem.accent : DesignSystem.border
                            radius: DesignSystem.radiusSm
                        }
                        TextArea {
                            id: payloadInput
                            objectName: "quickCommandPayload"
                            Accessible.name: "发送内容"
                            placeholderText: formatInput.currentIndex === 1 ? "例如 4F 52 45 50" : "输入要发送的文本"
                            placeholderTextColor: DesignSystem.textSecondary
                            color: DesignSystem.textPrimary
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            font.family: DesignSystem.fontMono
                            font.pixelSize: DesignSystem.fontSizeMd
                            background: null
                        }
                    }
                }

                FormLabel {
                    visible: root.mode === "delete"
                    Layout.fillWidth: true
                    text: "删除“" + root.commandName + "”？"
                }
                RowLayout {
                    visible: root.mode === "limit"
                    FormLabel { text: "每个串口保留条数" }
                    SpinBox {
                        id: limitInput
                        objectName: "sendHistoryLimit"
                        from: 1
                        to: appCore.maxSendHistoryLimit
                        editable: true
                        Accessible.name: "每个串口保留条数"
                    }
                }
                FormLabel {
                    visible: root.mode === "limit"
                    Layout.fillWidth: true
                    color: DesignSystem.textSecondary
                    text: "降低上限会移除最早的记录。"
                }
            }
        }

        FormLabel {
            visible: root.errorText.length > 0
            Layout.fillWidth: true
            color: DesignSystem.error
            text: root.errorText
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            CommandButton { text: "取消"; onClicked: root.close() }
            CommandButton {
                objectName: "saveSendCommand"
                text: root.mode === "delete" ? "删除" : "保存"
                primary: root.mode !== "delete"
                destructive: root.mode === "delete"
                onClicked: root.submit()
            }
        }
    }

    component FormLabel: Label {
        color: DesignSystem.textPrimary
        font.pixelSize: DesignSystem.fontSizeMd
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    component CommandField: TextField {
        id: field
        Layout.fillWidth: true
        Layout.preferredHeight: 30
        color: DesignSystem.textPrimary
        font.pixelSize: DesignSystem.fontSizeMd
        selectByMouse: true
        background: Rectangle {
            color: DesignSystem.bgPrimary
            border.color: field.activeFocus ? DesignSystem.accent : DesignSystem.border
            radius: DesignSystem.radiusSm
        }
    }
}
