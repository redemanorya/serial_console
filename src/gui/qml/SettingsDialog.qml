import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as NativeDialogs
import EmberDesign 1.0

/// 设置对话框 — 外观、日志、更新、快捷键
ResizablePopup {
    id: root
    objectName: "serialSettings"
    title: DesignSystem.iconSettings + " 设置"
    defaultWidth: 520
    defaultHeight: 500

    onOpened: {
        loadDraft(appCore.loadSettings())
        settingsScroll.contentY = 0
    }

    onClosed: {
        const saved = appCore.loadSettings()
        DesignSystem.applyAppearance(saved.theme, saved.fontSize)
    }

    property string themeName: "dark"
    property int fontSizeIdx: 1
    readonly property int fontSize: 10 + fontSizeIdx * 2
    property string logFontColor: ""
    readonly property color previewLogColor: logFontColor.length > 0 ? logFontColor
                                              : (DesignSystem.isDark ? "#D4E2F0" : "#0550AE")
    property bool autoScroll: true
    property bool autoCheckUpdate: true
    property string exportFormat: "json"  // "json" | "text"
    property string saveError: ""

    NativeDialogs.ColorDialog {
        id: logColorDialog
        objectName: "logFontColorDialog"
        title: "选择日志字体颜色"
        onAccepted: root.logFontColor = selectedColor.toString()
    }

    function previewAppearance() {
        DesignSystem.applyAppearance(root.themeName, root.fontSize)
    }

    function loadDraft(settings) {
        root.themeName = settings.theme === "light" ? "light" : "dark"
        root.fontSizeIdx = DesignSystem.fontSizeIndex(settings.fontSize)
        root.logFontColor = settings.logFontColor || ""
        maxLogLinesField.text = String(settings.maxLogLines ?? appCore.defaultSettings().maxLogLines)
        root.autoScroll = settings.autoScroll
        serialLimit.currentIndex = settings.maxSerialTabs - 1
        root.autoCheckUpdate = settings.autoCheckUpdate
        root.exportFormat = settings.exportFormat === "text" ? "text" : "json"
        root.saveError = ""
        previewAppearance()
    }

    function save() {
        if (!maxLogLinesField.acceptableInput) {
            root.saveError = "最大行数须在 100 至 1000000 之间"
            return
        }
        if (!appCore.saveSettings({
            theme: root.themeName,
            fontSize: root.fontSize,
            logFontColor: root.logFontColor,
            maxLogLines: Number(maxLogLinesField.text.replace(/,/g, "")),
            maxSerialTabs: serialLimit.currentIndex + 1,
            autoScroll: root.autoScroll,
            autoCheckUpdate: root.autoCheckUpdate,
            exportFormat: root.exportFormat
        })) {
            root.saveError = "无法写入配置，请检查文件权限"
            return
        }
        root.close()
    }

    function resetToDefaults() {
        loadDraft(appCore.defaultSettings())
        save()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ══ 滚动内容 ══
        Flickable {
            id: settingsScroll
            objectName: "settingsScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: contentCol.implicitHeight + 2 * contentCol.y
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                contentItem: Rectangle {
                    implicitWidth: 6
                    radius: 3
                    color: DesignSystem.border
                }
            }

            ColumnLayout {
                id: contentCol
                x: DesignSystem.spaceLg
                y: DesignSystem.spaceSm
                width: settingsScroll.width - 2 * x
                spacing: DesignSystem.spaceMd

                SectionHeader { text: "串口会话" }

                SettingRow {
                    label: "同时打开上限"
                    ComboBox {
                        id: serialLimit
                        objectName: "settingsSerialTabLimit"
                        Accessible.name: "同时打开的串口会话上限"
                        model: Array.from({ length: appCore.serialTabLimit }, (_, index) => String(index + 1))
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        palette.text: DesignSystem.textPrimary
                        palette.buttonText: DesignSystem.textPrimary
                        palette.base: DesignSystem.bgPrimary
                        background: Rectangle {
                            radius: DesignSystem.radiusSm
                            color: DesignSystem.bgPrimary
                            border.width: 1
                            border.color: serialLimit.activeFocus ? DesignSystem.accent : DesignSystem.border
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: DesignSystem.border
                }

                // ── 外观 ──
                SectionHeader { text: "外观" }

                SettingRow {
                    label: "主题"
                    ComboBox {
                        id: themeCombo
                        objectName: "settingsTheme"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        model: ["暗黑 (Default)", "明亮 (Light)"]
                        currentIndex: root.themeName === "light" ? 1 : 0
                        font.family: DesignSystem.fontBody
                        font.pixelSize: DesignSystem.fontSizeMd
                        background: SettingCBoxBg {}
                        contentItem: SettingCBoxText { t: parent.displayText }
                        indicator: SettingCBoxIndicator {}
                        onActivated: function(index) {
                            root.themeName = index === 1 ? "light" : "dark"
                            root.previewAppearance()
                        }
                    }
                }

                SettingRow {
                    label: "字体大小"
                    Slider {
                        id: fontSizeSlider
                        objectName: "settingsFontSize"
                        Layout.fillWidth: true
                        from: 0; to: 4
                        stepSize: 1
                        snapMode: Slider.SnapAlways
                        value: root.fontSizeIdx
                        onMoved: {
                            root.fontSizeIdx = Math.round(value)
                            root.previewAppearance()
                        }

                        background: Rectangle {
                            x: fontSizeSlider.leftPadding
                            y: fontSizeSlider.topPadding + fontSizeSlider.availableHeight / 2 - 2
                            implicitWidth: 200
                            implicitHeight: 4
                            width: fontSizeSlider.availableWidth
                            height: 4
                            radius: 2
                            color: DesignSystem.bgTertiary

                            Rectangle {
                                width: fontSizeSlider.visualPosition * parent.width
                                height: parent.height
                                radius: 2
                                color: DesignSystem.accent
                            }
                        }
                        handle: Rectangle {
                            x: fontSizeSlider.leftPadding + fontSizeSlider.visualPosition * (fontSizeSlider.availableWidth - width)
                            y: fontSizeSlider.topPadding + fontSizeSlider.availableHeight / 2 - height / 2
                            implicitWidth: 16; implicitHeight: 16
                            radius: 8
                            color: DesignSystem.accent
                            border.width: 2
                            border.color: DesignSystem.bgPrimary
                        }
                    }
                    Text {
                        text: root.fontSize + "px"
                        color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontMono
                        font.pixelSize: DesignSystem.fontSizeMd
                        Layout.preferredWidth: 36
                    }
                }

                SettingRow {
                    label: "日志字体颜色"
                    alignLabelTop: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        GridLayout {
                            id: colorControls
                            columns: width < colorStatus.implicitWidth + colorButtons.implicitWidth + columnSpacing ? 1 : 2
                            columnSpacing: DesignSystem.spaceSm
                            rowSpacing: DesignSystem.spaceXs
                            Layout.fillWidth: true
                            RowLayout {
                                id: colorStatus
                                Layout.fillWidth: true
                                Layout.preferredHeight: 30
                                spacing: DesignSystem.spaceXs
                                Rectangle {
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    radius: DesignSystem.radiusSm
                                    color: root.previewLogColor
                                    border.color: DesignSystem.border
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: root.logFontColor.length > 0 ? root.logFontColor.toUpperCase() : "跟随主题"
                                    font.family: DesignSystem.fontBody
                                    font.pixelSize: DesignSystem.fontSizeSm
                                    color: DesignSystem.textSecondary
                                }
                            }
                            RowLayout {
                                id: colorButtons
                                spacing: DesignSystem.spaceXs
                                Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                Button {
                                    text: "选择颜色…"
                                    font.pixelSize: DesignSystem.fontSizeSm
                                    Layout.preferredHeight: 30
                                    onClicked: {
                                        logColorDialog.selectedColor = root.previewLogColor
                                        logColorDialog.open()
                                    }
                                }
                                Button {
                                    text: "恢复默认"
                                    enabled: root.logFontColor.length > 0
                                    font.pixelSize: DesignSystem.fontSizeSm
                                    Layout.preferredHeight: 30
                                    onClicked: root.logFontColor = ""
                                }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(32, colorPreview.implicitHeight + 8)
                            color: DesignSystem.bgPrimary
                            radius: DesignSystem.radiusSm
                            border.color: DesignSystem.border

                            GridLayout {
                                id: colorPreview
                                anchors.fill: parent
                                anchors.leftMargin: DesignSystem.spaceSm
                                anchors.rightMargin: DesignSystem.spaceSm
                                anchors.topMargin: DesignSystem.spaceXs
                                anchors.bottomMargin: DesignSystem.spaceXs
                                columns: width < previewTimestamp.implicitWidth + previewMessage.implicitWidth + columnSpacing ? 1 : 2
                                columnSpacing: DesignSystem.spaceSm
                                rowSpacing: 0
                                Text {
                                    id: previewTimestamp
                                    text: "[15:21:13.041]"
                                    color: DesignSystem.isDark ? DesignSystem.textSecondary : "#4B5563"
                                    font.family: DesignSystem.fontMono
                                    font.pixelSize: root.fontSize
                                }
                                Text {
                                    id: previewMessage
                                    text: "LineIn Play Init"
                                    Layout.fillWidth: true
                                    color: root.previewLogColor
                                    font.family: DesignSystem.fontMono
                                    font.pixelSize: root.fontSize
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: DesignSystem.border
                }

                // ── 日志 ──
                SectionHeader { text: "日志" }

                SettingRow {
                    label: "最大行数"
                    TextField {
                        id: maxLogLinesField
                        objectName: "settingsMaxLogLines"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        color: DesignSystem.textPrimary
                        font.family: DesignSystem.fontMono
                        font.pixelSize: DesignSystem.fontSizeMd
                        selectByMouse: true
                        validator: IntValidator { bottom: 100; top: 1000000; locale: "C" }
                        onTextEdited: root.saveError = ""
                        background: Rectangle {
                            color: DesignSystem.bgPrimary
                            radius: DesignSystem.radiusMd
                            border.width: 1
                            border.color: DesignSystem.border
                        }
                    }
                }

                SettingRow {
                    label: "自动滚动"
                    SettingToggle {
                        id: autoScrollSwitch
                        objectName: "settingsAutoScroll"
                        checked: root.autoScroll
                        onToggled: root.autoScroll = checked
                    }
                    Item { Layout.fillWidth: true }
                }

                SettingRow {
                    label: "日志导出"
                    ComboBox {
                        id: exportFormatCombo
                        objectName: "settingsExportFormat"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        model: ["JSON", "纯文本"]
                        currentIndex: root.exportFormat === "text" ? 1 : 0
                        font.family: DesignSystem.fontBody
                        font.pixelSize: DesignSystem.fontSizeMd
                        background: SettingCBoxBg {}
                        contentItem: SettingCBoxText { t: parent.displayText }
                        indicator: SettingCBoxIndicator {}
                        onActivated: function(index) {
                            root.exportFormat = index === 1 ? "text" : "json"
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: DesignSystem.border
                }

                // ── 更新 ──
                SectionHeader { text: "更新" }

                SettingRow {
                    label: "自动检查更新"
                    SettingToggle {
                        id: updateSwitch
                        objectName: "settingsAutoUpdate"
                        checked: root.autoCheckUpdate
                        onToggled: root.autoCheckUpdate = checked
                    }
                    Item { Layout.fillWidth: true }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: DesignSystem.border
                }

                SettingRow {
                    label: "软件版本"
                    Label {
                        text: appCore.currentVersion()
                        color: DesignSystem.textSecondary
                    }
                    Button {
                        text: appCore.updateCheckInProgress ? "正在检查…" : "检查更新"
                        enabled: !appCore.updateCheckInProgress
                        onClicked: appCore.checkUpdate(true)
                    }
                }

                // ── 快捷键 ──
                SectionHeader { text: "快捷键" }

                Repeater {
                    model: [
                        { key: "Ctrl+T", desc: "新建会话" },
                        { key: "Ctrl+W", desc: "关闭当前 Tab" },
                        { key: "Ctrl+1~9", desc: "切换到第 N 个 Tab" },
                        { key: "Escape", desc: "关闭当前弹窗" },
                        { key: "Ctrl+Enter", desc: "发送面板发送数据" }
                    ]
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: DesignSystem.spaceMd
                        Rectangle {
                            Layout.preferredWidth: shortcutKey.implicitWidth + 12
                            Layout.preferredHeight: 22
                            radius: DesignSystem.radiusSm
                            color: DesignSystem.bgTertiary
                            border.width: 1
                            border.color: DesignSystem.border
                            Text {
                                id: shortcutKey
                                anchors.centerIn: parent
                                text: modelData.key
                                color: DesignSystem.accentHover
                                font.family: DesignSystem.fontMono
                                font.pixelSize: DesignSystem.fontSizeXs
                                font.bold: true
                            }
                        }
                        Text {
                            text: modelData.desc
                            color: DesignSystem.textSecondary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: DesignSystem.fontSizeSm
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }
        }

        // ══ 底部按钮 ══
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            color: "transparent"

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: DesignSystem.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: DesignSystem.spaceLg
                anchors.rightMargin: DesignSystem.spaceLg
                spacing: DesignSystem.spaceSm

                // 重置默认
                FooterButton {
                    objectName: "resetSettings"
                    text: "重置默认"
                    onClicked: root.resetToDefaults()
                }

                Text {
                    objectName: "settingsSaveError"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.saveError
                    color: DesignSystem.error
                    font.family: DesignSystem.fontBody
                    font.pixelSize: DesignSystem.fontSizeSm
                    wrapMode: Text.Wrap
                }

                // 保存
                FooterButton {
                    objectName: "saveSettings"
                    primary: true
                    text: "保存"
                    onClicked: root.save()
                }
            }
        }
    }

    // ═══════════════════════════════════════════════
    // 内联组件
    // ═══════════════════════════════════════════════

    component SectionHeader: Text {
        color: DesignSystem.textPrimary
        font.family: DesignSystem.fontBody
        font.pixelSize: DesignSystem.fontSizeXl
        font.bold: true
        Layout.topMargin: DesignSystem.spaceSm
    }

    component SettingRow: RowLayout {
        id: row
        property string label: ""
        property bool alignLabelTop: false
        Layout.fillWidth: true
        spacing: 10

        Text {
            text: row.label
            color: DesignSystem.textSecondary
            font.family: DesignSystem.fontBody
            font.pixelSize: DesignSystem.fontSizeMd
            Layout.preferredWidth: 100
            Layout.minimumWidth: Layout.preferredWidth
            Layout.preferredHeight: 30
            Layout.alignment: row.alignLabelTop ? Qt.AlignTop : Qt.AlignVCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    component SettingCBoxBg: Rectangle {
        color: DesignSystem.bgPrimary
        radius: DesignSystem.radiusMd
        border.width: 1
        border.color: DesignSystem.border
    }

    component SettingCBoxText: Text {
        property string t: ""
        leftPadding: 8
        text: t
        color: DesignSystem.textPrimary
        font.family: DesignSystem.fontBody
        font.pixelSize: DesignSystem.fontSizeMd
        verticalAlignment: Text.AlignVCenter
    }

    component SettingCBoxIndicator: Text {
        x: parent.width - 14
        y: (parent.height - 10) / 2
        text: "\u25BE"
        color: DesignSystem.textSecondary
        font.pixelSize: 10
    }

    component SettingToggle: Switch {
        id: toggle
        Layout.preferredHeight: 30
        padding: 0
        spacing: DesignSystem.spaceSm
        text: checked ? "开启" : "关闭"

        indicator: Rectangle {
            x: toggle.leftPadding
            y: Math.round((toggle.height - height) / 2)
            implicitWidth: 32
            implicitHeight: 18
            radius: 9
            color: toggle.checked ? DesignSystem.accent : DesignSystem.bgTertiary
            border.width: 1
            border.color: toggle.visualFocus ? DesignSystem.borderFocus : DesignSystem.border

            Rectangle {
                x: toggle.checked ? parent.width - width - 2 : 2
                y: (parent.height - height) / 2
                width: 14
                height: 14
                radius: 7
                color: toggle.checked ? DesignSystem.textInverse : DesignSystem.textSecondary
                Behavior on x { NumberAnimation { duration: DesignSystem.animFast } }
            }
        }

        contentItem: Text {
            leftPadding: toggle.indicator.width + toggle.spacing
            text: toggle.text
            color: toggle.checked ? DesignSystem.success : DesignSystem.textSecondary
            font.family: DesignSystem.fontBody
            font.pixelSize: DesignSystem.fontSizeSm
            verticalAlignment: Text.AlignVCenter
        }
    }

    component FooterButton: Button {
        id: button
        property bool primary: false
        Layout.preferredHeight: 32
        leftPadding: 12
        rightPadding: 12
        hoverEnabled: true
        font.family: DesignSystem.fontBody
        font.pixelSize: DesignSystem.fontSizeLg
        font.bold: primary

        contentItem: Text {
            text: button.text
            font: button.font
            color: button.primary ? DesignSystem.textInverse : DesignSystem.textSecondary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        background: Rectangle {
            radius: DesignSystem.radiusMd
            color: button.primary ? (button.hovered ? DesignSystem.accentHover : DesignSystem.accent)
                                  : (button.hovered ? DesignSystem.bgTertiary : "transparent")
            border.width: button.primary && !button.visualFocus ? 0 : 1
            border.color: button.visualFocus ? DesignSystem.borderFocus : DesignSystem.border
        }
    }
}
