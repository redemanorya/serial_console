import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

/// 串口参数重配置弹窗 — 右键 Tab "更改配置" 触发
Popup {
    id: root
    width: 420; height: 360
    modal: true; closePolicy: Popup.CloseOnEscape; padding: 0

    // ── 由调用方设置 ──
    property int    tabIndex: -1
    property bool   wasConnected: false
    property var    oldParams: ({})

    // 初始显示值 (从 oldParams 提取)
    property string initialPort: ""
    property int    initialBaud: 115200
    property int    initialDataBits: 8
    property int    initialParity: 0
    property int    initialStopBits: 1

    // 标记是否已保存 (防止 onClosed 重复处理)
    property bool _saved: false

    // 居中显示
    onOpened: {
        var p = parent
        if (p) {
            root.x = (p.width - root.width) / 2
            root.y = (p.height - root.height) / 2
        }
        _saved = false
        // 同步初始值到控件
        serialPortCombo.editText = root.initialPort

        // 波特率: 检查是否在预设列表中
        var baudList = ["115200","921600","460800","230400","57600","38400","19200","9600"]
        var baudIdx = -1
        for (var i = 0; i < baudList.length; i++) {
            if (parseInt(baudList[i]) === root.initialBaud) { baudIdx = i; break }
        }
        if (baudIdx >= 0) {
            baudCombo.currentIndex = baudIdx
        } else {
            baudCombo.currentIndex = baudCombo.count - 1  // "自定义..."
            customBaudInput.text = root.initialBaud.toString()
        }

        dataBitsCombo.currentIndex = dataBitsCombo.indexOfValue(root.initialDataBits)
        parityCombo.currentIndex = root.initialParity
        stopBitsCombo.currentIndex = stopBitsCombo.indexOfValue(root.initialStopBits)
    }

    // 弹窗关闭时 (点击X / Escape / 点击遮罩) — 若未保存则视为取消
    onClosed: {
        if (!_saved && root.wasConnected) {
            appCore.reconfigureTab(root.tabIndex, root.oldParams)
        }
    }

    background: Rectangle {
        color: DesignSystem.bgSecondary; radius: DesignSystem.radiusLg
        border.width: 1; border.color: DesignSystem.border
    }

    ColumnLayout {
        anchors.fill: parent; spacing: 0

        // ── 标题栏 ──
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: 44
            color: "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20; anchors.rightMargin: 12
                spacing: DesignSystem.spaceSm

                Text {
                    text: DesignSystem.iconSettings + " 更改配置"
                    color: DesignSystem.textPrimary
                    font.family: DesignSystem.fontBody
                    font.pixelSize: DesignSystem.fontSizeXl
                    font.bold: true
                }
                Item { Layout.fillWidth: true }
                Rectangle {
                    width: 28; height: 28; radius: DesignSystem.radiusSm
                    color: closeHover.containsMouse ? DesignSystem.error + "40" : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: DesignSystem.iconClose
                        color: closeHover.containsMouse ? DesignSystem.error : DesignSystem.textSecondary
                        font.pixelSize: 14; font.bold: true
                    }
                    MouseArea {
                        id: closeHover
                        anchors.fill: parent; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.close()
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: DesignSystem.border }

        // ── 参数编辑区 ──
        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.margins: 20; spacing: DesignSystem.spaceMd

            // 串口号
            ColumnLayout {
                spacing: 4; Layout.fillWidth: true
                Text {
                    text: "串口号"; color: DesignSystem.textSecondary
                    font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
                }
                ComboBox {
                    id: serialPortCombo
                    Layout.fillWidth: true; Layout.preferredHeight: 32
                    editable: true; currentIndex: -1
                    displayText: editText || "选择串口..."
                    model: appCore.availableSerialPorts
                    background: Rectangle {
                        color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                        border.width: 1; border.color: DesignSystem.border
                    }
                    contentItem: Text {
                        leftPadding: 10; rightPadding: 10
                        text: parent.displayText
                        color: parent.editText ? DesignSystem.textPrimary : DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            GridLayout {
                columns: 2; rowSpacing: 8; columnSpacing: 10; Layout.fillWidth: true

                // 波特率
                ColumnLayout {
                    spacing: 4; Layout.fillWidth: true
                    Text {
                        text: "波特率"; color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
                    }
                    Item {
                        Layout.fillWidth: true; Layout.preferredHeight: 32
                        ComboBox {
                            id: baudCombo
                            anchors.fill: parent
                            model: ["115200","921600","460800","230400","57600","38400","19200","9600","自定义..."]
                            visible: currentIndex !== count - 1
                            // 在 onOpened 中由脚本设置 currentIndex
                            background: Rectangle {
                                color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                                border.width: 1; border.color: DesignSystem.border
                            }
                            contentItem: Text {
                                leftPadding: 10; rightPadding: 10
                                text: parent.displayText
                                color: DesignSystem.textPrimary
                                font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        TextField {
                            id: customBaudInput
                            anchors.fill: parent
                            visible: baudCombo.currentIndex === baudCombo.count - 1
                            placeholderText: "输入波特率..."
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                            verticalAlignment: TextInput.AlignVCenter
                            inputMethodHints: Qt.ImhDigitsOnly
                            background: Rectangle {
                                color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                                border.width: 1
                                border.color: customBaudInput.activeFocus ? DesignSystem.accent : DesignSystem.border
                            }
                        }
                    }
                }

                // 数据位
                ColumnLayout {
                    spacing: 4; Layout.fillWidth: true
                    Text {
                        text: "数据位"; color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
                    }
                    ComboBox {
                        id: dataBitsCombo
                        Layout.fillWidth: true; Layout.preferredHeight: 32
                        model: ["8","7","6","5"]
                        function indexOfValue(v) {
                            for (var i = 0; i < model.length; i++) {
                                if (parseInt(model[i]) === v) return i
                            }
                            return 0
                        }
                        background: Rectangle {
                            color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                            border.width: 1; border.color: DesignSystem.border
                        }
                        contentItem: Text {
                            leftPadding: 10; rightPadding: 10
                            text: parent.displayText
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                // 校验位
                ColumnLayout {
                    spacing: 4; Layout.fillWidth: true
                    Text {
                        text: "校验位"; color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
                    }
                    ComboBox {
                        id: parityCombo
                        Layout.fillWidth: true; Layout.preferredHeight: 32
                        model: ["无", "偶", "奇", "标记", "空格"]
                        // currentIndex 直接对应 QSerialPort::Parity 枚举值
                        background: Rectangle {
                            color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                            border.width: 1; border.color: DesignSystem.border
                        }
                        contentItem: Text {
                            leftPadding: 10; rightPadding: 10
                            text: parent.displayText
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                // 停止位
                ColumnLayout {
                    spacing: 4; Layout.fillWidth: true
                    Text {
                        text: "停止位"; color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
                    }
                    ComboBox {
                        id: stopBitsCombo
                        Layout.fillWidth: true; Layout.preferredHeight: 32
                        model: ["1","1.5","2"]
                        function indexOfValue(v) {
                            // v: 1=OneStop, 2=OneAndHalfStop, 3=TwoStop → 索引 0,1,2
                            return v - 1
                        }
                        background: Rectangle {
                            color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                            border.width: 1; border.color: DesignSystem.border
                        }
                        contentItem: Text {
                            leftPadding: 10; rightPadding: 10
                            text: parent.displayText
                            color: DesignSystem.textPrimary
                            font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            Item { Layout.fillHeight: true }
        }

        // ── 底部按钮 ──
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: 52
            color: "transparent"

            Rectangle {
                anchors.top: parent.top; width: parent.width; height: 1
                color: DesignSystem.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20; anchors.rightMargin: 20
                spacing: DesignSystem.spaceSm

                Item { Layout.fillWidth: true }

                // 取消 — 用旧参数重连
                Rectangle {
                    width: 72; height: 32; radius: DesignSystem.radiusMd
                    color: cancelBtnHover.containsMouse ? DesignSystem.hover : "transparent"
                    border.width: 1; border.color: DesignSystem.border
                    Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                    Text {
                        anchors.centerIn: parent
                        text: "取消"; color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                    }
                    MouseArea {
                        id: cancelBtnHover
                        anchors.fill: parent; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.wasConnected) {
                                appCore.reconfigureTab(root.tabIndex, root.oldParams)
                            }
                            root._saved = true  // 防止 onClosed 重复处理
                            root.close()
                        }
                    }
                }

                // 保存 — 用新参数重连
                Rectangle {
                    width: 72; height: 32; radius: DesignSystem.radiusMd
                    color: saveBtnHover.containsMouse ? DesignSystem.accentHover : DesignSystem.accent
                    Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                    Text {
                        anchors.centerIn: parent
                        text: "保存"; color: DesignSystem.textInverse
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                        font.bold: true
                    }
                    MouseArea {
                        id: saveBtnHover
                        anchors.fill: parent; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var port = serialPortCombo.editText.trim()
                            if (port === "") return

                            // 波特率: 自定义模式下从 TextField 读取
                            var baudVal = 115200
                            if (baudCombo.currentIndex === baudCombo.count - 1) {
                                baudVal = parseInt(customBaudInput.text) || 115200
                            } else {
                                baudVal = parseInt(baudCombo.currentText) || 115200
                            }

                            var params = {
                                "port": port,
                                "baud": baudVal,
                                "data_bits": parseInt(dataBitsCombo.currentText) || 8,
                                "parity": parityCombo.currentIndex,
                                "stop_bits": stopBitsCombo.currentIndex + 1
                            }
                            root._saved = true
                            appCore.reconfigureTab(root.tabIndex, params)
                            root.close()
                        }
                    }
                }

                Item { Layout.fillWidth: true }
            }
        }
    }
}
