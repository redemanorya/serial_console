import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

ResizablePopup {
    id: root
    objectName: "serialReconfigure"
    title: DesignSystem.iconSettings + " 更改配置"
    defaultWidth: 420
    defaultHeight: 406
    minimumWidth: 335
    minimumHeight: 220

    property var page: null
    property string saveError: ""

    onOpened: {
        if (!page) { close(); return }

        appCore.refreshSerialPorts()
        const params = page.connParams()
        const port = params["port"] || page.portName
        portCombo.model = [port].concat(appCore.availableSerialPorts.filter(item => item !== port))
        portCombo.currentIndex = 0
        portCombo.editText = port

        baudCombo.rate = String(params["baud"] || 115200)
        baudCombo.syncIndex()
        flow.currentIndex = params["flow_control"] || 0
        dataBitsCombo.currentIndex = Math.max(0, dataBitsCombo.indexOfValue(params["data_bits"] ?? 8))
        parityCombo.currentIndex = Math.max(0, parityCombo.indexOfValue(params["parity"] ?? 0))
        stopBitsCombo.currentIndex = Math.max(0, stopBitsCombo.indexOfValue(params["stop_bits"] ?? 1))
        formScroll.contentY = 0
        saveError = ""
    }

    function save() {
        const index = appCore.indexOfTabPage(page)
        if (index < 0) { close(); return }

        const port = portCombo.editText.trim()
        if (!port || !baudCombo.valid) {
            saveError = "请输入串口号和有效的波特率"
            return
        }

        const params = Object.assign({}, page.connParams(), {
            "port": port,
            "baud": Number(baudCombo.rate),
            "flow_control": flow.currentIndex,
            "data_bits": dataBitsCombo.currentValue,
            "parity": parityCombo.currentValue,
            "stop_bits": stopBitsCombo.currentValue
        })
        const error = appCore.reconfigureTab(index, params)
        if (error) {
            saveError = error
            return
        }
        close()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Flickable {
            id: formScroll
            objectName: "serialReconfigureScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: form.implicitHeight + 2 * form.y
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            GridLayout {
                id: form
                x: DesignSystem.spaceMd
                y: DesignSystem.spaceMd
                width: formScroll.width - 2 * x
                columns: 2
                uniformCellWidths: true
                columnSpacing: DesignSystem.spaceMd
                rowSpacing: DesignSystem.spaceSm

                ConfigField {
                    label: "串口号"
                    Layout.columnSpan: 2
                    ConfigCombo {
                        id: portCombo
                        objectName: "serialReconfigurePort"
                        Accessible.name: "串口号"
                        editable: true
                        onEditTextChanged: root.saveError = ""
                    }
                }
                ConfigField {
                    label: "波特率"
                    BaudPicker {
                        id: baudCombo
                        objectName: "serialReconfigureBaud"
                        anchors.fill: parent
                    }
                }
                ConfigField {
                    label: "数据位"
                    ConfigCombo {
                        id: dataBitsCombo
                        objectName: "serialReconfigureDataBits"
                        Accessible.name: "数据位"
                        model: [8, 7, 6, 5]
                    }
                }
                ConfigField {
                    label: "校验位"
                    ConfigCombo {
                        id: parityCombo
                        objectName: "serialReconfigureParity"
                        Accessible.name: "校验位"
                        textRole: "label"
                        valueRole: "value"
                        // Qt QSerialPort::Parity 的值与显示顺序不同。
                        model: [
                            { label: "无", value: 0 }, { label: "偶", value: 2 }, { label: "奇", value: 3 },
                            { label: "标记", value: 5 }, { label: "空格", value: 4 }
                        ]
                    }
                }
                ConfigField {
                    label: "停止位"
                    ConfigCombo {
                        id: stopBitsCombo
                        objectName: "serialReconfigureStopBits"
                        Accessible.name: "停止位"
                        textRole: "label"
                        valueRole: "value"
                        model: [{ label: "1", value: 1 }, { label: "1.5", value: 3 }, { label: "2", value: 2 }]
                    }
                }
                ConfigField {
                    label: "流控"; Layout.columnSpan: 2
                    ConfigCombo { id: flow; objectName: "serialReconfigureFlow"; model: ["无","硬件 RTS/CTS","软件 XON/XOFF"] }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: DesignSystem.border
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: DesignSystem.spaceSm
            spacing: DesignSystem.spaceSm

            Label {
                Layout.fillWidth: true
                text: root.saveError
                color: DesignSystem.error
                wrapMode: Text.Wrap
            }
            Button {
                Layout.preferredWidth: 66
                objectName: "serialReconfigureCancel"
                text: "取消"
                onClicked: root.close()
            }
            Button {
                objectName: "serialReconfigureSave"
                Layout.preferredWidth: 66
                text: "保存"
                enabled: !!root.page
                palette.buttonText: DesignSystem.actionText
                background: Rectangle {
                    radius: DesignSystem.radiusMd
                    color: parent.enabled ? (parent.hovered ? DesignSystem.accentMuted : DesignSystem.actionFill)
                                          : DesignSystem.bgTertiary
                }
                onClicked: root.save()
            }
        }
    }

    component ConfigField: ColumnLayout {
        id: field
        default property alias editor: inputSlot.data
        property string label
        Layout.fillWidth: true
        spacing: DesignSystem.spaceXs

        Label {
            text: field.label
            color: DesignSystem.textSecondary
        }
        Item {
            id: inputSlot
            Layout.fillWidth: true
            Layout.preferredHeight: 32
        }
    }

    component ConfigCombo: ComboBox {
        id: combo
        anchors.fill: parent
        font.family: DesignSystem.fontBody
        font.pixelSize: DesignSystem.fontSizeLg
        palette.text: DesignSystem.textPrimary
        palette.buttonText: DesignSystem.textPrimary
        palette.windowText: DesignSystem.textPrimary
        palette.base: DesignSystem.bgPrimary

        background: Rectangle {
            radius: DesignSystem.radiusSm
            color: DesignSystem.bgTertiary
            border.width: 1
            border.color: combo.activeFocus ? DesignSystem.accent : DesignSystem.border
        }
    }
}
