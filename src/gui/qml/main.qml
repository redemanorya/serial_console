import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import EmberInter 1.0
import EmberDesign 1.0

/// 串口调试平台 — Qt6 QML 主窗口
/// 侧边栏 + 串口分栏工作区或单个终端会话
/// 设计对齐: docs/design.pen + docs/交互设计文档.md
ApplicationWindow {
    id: root
    width: 1366
    height: 768
    minimumWidth: 960
    minimumHeight: 540
    title: "串口调试平台"
    visible: true
    property bool sharedTimestamps: true
    property var sharedHighlightRules: []
    property var serialViews: []
    readonly property bool serialWorkspaceVisible: {
        const loader = appCore.currentTabIndex >= 0 ? tabRepeater.itemAt(appCore.currentTabIndex) : null
        return loader ? loader.serial : appCore.serialTabCount > 0
    }

    // 启动时居中显示在屏幕正中 (防止超出屏幕上方无法拖动)
    Component.onCompleted: {
        var screen = Qt.application.screens[0]
        if (screen) {
            x = screen.virtualX + (screen.width - width) / 2
            y = screen.virtualY + (screen.height - height) / 2
        }
        applyTitleTheme()
        try {
            highlightWindow.setRules(highlightSettings.rulesJson
                                     ? JSON.parse(highlightSettings.rulesJson) : highlightWindow.defaults())
        } catch (error) {
            highlightWindow.setRules(highlightWindow.defaults())
        }
        sharedHighlightRules = highlightWindow.exportedRules()
    }

    color: DesignSystem.bgPrimary
    palette.window: DesignSystem.bgSecondary
    palette.windowText: DesignSystem.textPrimary
    palette.base: DesignSystem.bgPrimary
    palette.text: DesignSystem.textPrimary
    palette.button: DesignSystem.bgTertiary
    palette.buttonText: DesignSystem.textPrimary
    palette.highlight: DesignSystem.accent
    palette.highlightedText: DesignSystem.textInverse

    // ═══════════════════════════════════════════════
    // 键盘快捷键 (L4 交互规范)
    // ═══════════════════════════════════════════════
    Shortcut { sequence: "Ctrl+T";   onActivated: appCore.createConnection() }
    Shortcut { sequence: "Ctrl+W";   onActivated: appCore.closeCurrentTab() }
    Shortcut { sequence: "Ctrl+1";   onActivated: appCore.setCurrentTab(0) }
    Shortcut { sequence: "Ctrl+2";   onActivated: appCore.setCurrentTab(1) }
    Shortcut { sequence: "Ctrl+3";   onActivated: appCore.setCurrentTab(2) }
    Shortcut { sequence: "Ctrl+4";   onActivated: appCore.setCurrentTab(3) }
    Shortcut { sequence: "Ctrl+5";   onActivated: appCore.setCurrentTab(4) }
    Shortcut { sequence: "Ctrl+6";   onActivated: appCore.setCurrentTab(5) }
    Shortcut { sequence: "Ctrl+7";   onActivated: appCore.setCurrentTab(6) }
    Shortcut { sequence: "Ctrl+8";   onActivated: appCore.setCurrentTab(7) }
    Shortcut { sequence: "Ctrl+9";   onActivated: appCore.setCurrentTab(8) }
    Shortcut { sequence: "Escape";   onActivated: closeTopPopup() }
    Shortcut { sequence: "Ctrl+F"; enabled: root.serialWorkspaceVisible; onActivated: root.openSerialSearch() }
    Shortcut { sequence: "F3"; enabled: root.serialWorkspaceVisible; onActivated: searchWindow.next() }
    Shortcut { sequence: "Shift+F3"; enabled: root.serialWorkspaceVisible; onActivated: searchWindow.previous() }
    Shortcut { sequence: "F5"; enabled: root.serialWorkspaceVisible; onActivated: root.assignHighlight(0) }
    Shortcut { sequence: "F6"; enabled: root.serialWorkspaceVisible; onActivated: root.assignHighlight(1) }
    Shortcut { sequence: "F7"; enabled: root.serialWorkspaceVisible; onActivated: root.assignHighlight(2) }
    Shortcut { sequence: "F8"; enabled: root.serialWorkspaceVisible; onActivated: root.assignHighlight(3) }
    Shortcut { sequence: "F9"; enabled: root.serialWorkspaceVisible; onActivated: root.assignHighlight(4) }

    function closeTopPopup() {
        if (connectionWizard.opened) connectionWizard.close()
        else if (settingsDialog.opened) settingsDialog.close()
        else if (serialLimitDialog.opened) serialLimitDialog.close()
        else if (aboutDialog.visible) aboutDialog.hide()
    }

    function activeTabView() {
        if (!tabRepeater || appCore.currentTabIndex < 0) return null
        var loader = tabRepeater.itemAt(appCore.currentTabIndex)
        return loader ? loader.item : null
    }

    function activeSerialPage() {
        var view = activeTabView()
        return serialWorkspaceVisible && view ? view.tabPage : null
    }

    function applyTitleTheme() {
        for (const window of [root, searchWindow, highlightWindow, aboutDialog]) {
            if (window && window.visible)
                appCore.applyWindowTheme(window, DesignSystem.isDark, DesignSystem.titleBar.toString(),
                                         DesignSystem.textPrimary.toString())
        }
    }

    function refreshSerialViews() {
        const views = []
        for (let i = 0; i < tabRepeater.count; ++i) {
            const loader = tabRepeater.itemAt(i)
            if (loader && loader.serial && loader.item)
                views.push(loader.item)
        }
        serialViews = views
        if (!serialWorkspaceVisible || views.length !== appCore.serialTabCount || tabSplit.width <= 0 ||
                views.length === tabSplit.balancedSerialCount)
            return
        tabSplit.balancedSerialCount = views.length
        const available = tabSplit.width - Math.max(0, views.length - 1) * tabSplit.handleWidth
        const preferred = Math.floor(available / Math.max(1, views.length))
        for (let i = 0; i < tabRepeater.count; ++i) {
            const loader = tabRepeater.itemAt(i)
            if (loader && loader.serial)
                loader.SplitView.preferredWidth = preferred
        }
    }

    function openSerialSearch() {
        const view = activeTabView()
        if (serialWorkspaceVisible && view)
            searchWindow.showAndActivate(view.selectedText())
    }

    function assignHighlight(slot) {
        const view = activeTabView()
        if (serialWorkspaceVisible && view)
            highlightWindow.setPattern(slot, view.selectedText())
    }

    function editSerialConfig(index) {
        const page = appCore.getTabPage(index)
        if (!page) return
        const params = page.connParams()
        reconfigureDialog.tabIndex = index
        reconfigureDialog.wasConnected = page.connected
        reconfigureDialog.oldParams = params
        reconfigureDialog.initialPort = params["port"] || ""
        reconfigureDialog.initialBaud = params["baud"] || 115200
        reconfigureDialog.initialDataBits = params["data_bits"] || 8
        reconfigureDialog.initialParity = params["parity"] || 0
        reconfigureDialog.initialStopBits = params["stop_bits"] || 1
        if (page.connected) appCore.toggleConnection(index)
        reconfigureDialog.open()
    }

    function editTabName(index) {
        const page = appCore.getTabPage(index)
        if (!page) return
        renameDialog.tabIndex = index
        renameDialog.isSavedPort = false
        renameDialog.currentName = page.tabTitle
        renameDialog.open()
    }

    onSerialWorkspaceVisibleChanged: {
        if (!serialWorkspaceVisible) searchWindow.hide()
        Qt.callLater(refreshSerialViews)
    }

    Connections {
        target: DesignSystem
        function onThemeChanged() { root.applyTitleTheme() }
    }

    menuBar: MenuBar {
        background: Rectangle { color: DesignSystem.titleBar }
        palette.window: DesignSystem.titleBar
        palette.button: DesignSystem.titleBar
        Menu {
            title: "文件"
            MenuItem { text: "新建会话\tCtrl+T"; onTriggered: appCore.createConnection() }
            MenuItem {
                text: "导出日志"
                enabled: root.activeTabView() && root.activeTabView().openExport !== undefined
                onTriggered: root.activeTabView().openExport()
            }
            MenuSeparator {}
            MenuItem { text: "关闭当前标签\tCtrl+W"; onTriggered: appCore.closeCurrentTab() }
            MenuItem { text: "退出"; onTriggered: Qt.quit() }
        }
        Menu {
            title: "编辑"
            MenuItem { text: "复制\tCtrl+C"; onTriggered: { var v=root.activeTabView(); if (v && v.copySelection) v.copySelection() } }
            MenuItem { text: "全选\tCtrl+A"; onTriggered: { var v=root.activeTabView(); if (v && v.selectAllLogs) v.selectAllLogs() } }
            MenuSeparator {}
            MenuItem { text: "查找…\tCtrl+F"; enabled: root.serialWorkspaceVisible; onTriggered: root.openSerialSearch() }
            MenuItem { text: "查找下一个\tF3"; enabled: root.serialWorkspaceVisible; onTriggered: searchWindow.next() }
            MenuItem { text: "颜色标记…"; enabled: root.serialWorkspaceVisible; onTriggered: highlightWindow.showAndActivate() }
        }
        Menu {
            title: "串口"
            MenuItem { text: "重新连接"; enabled: root.serialWorkspaceVisible; onTriggered: root.activeSerialPage()?.reconnect() }
            MenuItem { text: "暂停/继续日志"; enabled: root.serialWorkspaceVisible; onTriggered: { const page = root.activeSerialPage(); if (page) page.setPaused(!page.paused) } }
            MenuItem { text: "清空日志"; enabled: root.serialWorkspaceVisible; onTriggered: root.activeSerialPage()?.clearLogs() }
        }
        Menu {
            title: "查看"
            Menu {
                title: "接收显示"
                enabled: root.activeSerialPage() !== null
                MenuItem { text: "自动"; checkable: true; checked: root.activeSerialPage()?.receiveDisplayMode === 0; onTriggered: root.activeSerialPage()?.setReceiveDisplayMode(0) }
                MenuItem { text: "文本"; checkable: true; checked: root.activeSerialPage()?.receiveDisplayMode === 1; onTriggered: root.activeSerialPage()?.setReceiveDisplayMode(1) }
                MenuItem { text: "HEX"; checkable: true; checked: root.activeSerialPage()?.receiveDisplayMode === 2; onTriggered: root.activeSerialPage()?.setReceiveDisplayMode(2) }
            }
            MenuItem { text: "时间戳"; checkable: true; checked: root.sharedTimestamps; enabled: root.serialWorkspaceVisible; onTriggered: root.sharedTimestamps = !root.sharedTimestamps }
        }
        Menu { title: "工具"; MenuItem { text: "设置"; onTriggered: settingsDialog.open() } }
        Menu { title: "帮助"; MenuItem { text: "关于串口调试平台"; onTriggered: aboutDialog.open() } }
    }

    // ═══════════════════════════════════════════════
    // AppCore 信号连接
    // ═══════════════════════════════════════════════
    Connections {
        target: appCore
        function onWizardRequested()     { console.log("[Main] wizardRequested"); connectionWizard.open() }
        function onSettingsRequested()   { console.log("[Main] settingsRequested, opening settingsDialog"); settingsDialog.open() }
        function onAboutRequested()      { console.log("[Main] aboutRequested, opening aboutDialog"); aboutDialog.open() }
        function onSerialTabCountChanged() { Qt.callLater(root.refreshSerialViews) }
        function onSerialTabLimitReached() { serialLimitDialog.open() }
        function onUpdateCheckResult(result) {
            updateDialog.details = result
            updateDialog.open()
        }
    }

    // ═══════════════════════════════════════════════
    // 主布局: 顶层 ColumnLayout (内容区 + 状态栏)
    // ═══════════════════════════════════════════════
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ───────────────────────────────────────────
        // 内容区: 侧边栏 + 主区域
        // ───────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

        // ───────────────────────────────────────────
        // 侧边栏 (Sidebar)
        // ───────────────────────────────────────────
        Rectangle {
            id: sidebar
            Layout.preferredWidth: 220
            Layout.minimumWidth: 48
            Layout.fillHeight: true
            color: DesignSystem.sidebar

            // 右侧薄边框
            Rectangle {
                anchors.right: parent.right
                width: 1; height: parent.height
                color: DesignSystem.border
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Logo 区 (h=48)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: DesignSystem.spaceLg
                        anchors.rightMargin: DesignSystem.spaceSm
                        spacing: DesignSystem.spaceSm

                        // 应用图标
                        Item {
                            width: 36; height: 36
                            Image {
                                anchors.fill: parent
                                anchors.margins: 1
                                source: "qrc:/icons/logo-ui.png"
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true
                                sourceSize.width: 144
                                sourceSize.height: 144
                            }
                        }

                        ColumnLayout {
                            spacing: 0
                            Text {
                                text: "串口平台"
                                color: DesignSystem.accentHover
                                font.family: DesignSystem.fontHead
                                font.pixelSize: 16
                                font.bold: true
                            }
                            Text {
                                text: "Serial Console"
                                color: DesignSystem.textSecondary
                                font.pixelSize: 9
                                font.letterSpacing: 1.5
                            }
                        }

                        Item { Layout.fillWidth: true }

                        // Tab 计数徽章
                        Rectangle {
                            width: 20; height: 20; radius: DesignSystem.radiusSm
                            color: DesignSystem.bgTertiary
                            visible: appCore.tabModel && appCore.tabModel.count > 0
                            Text {
                                anchors.centerIn: parent
                                text: appCore.tabModel ? appCore.tabModel.count : "0"
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontMono
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }
                    }
                }

                // 分隔线
                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: DesignSystem.spaceLg
                    Layout.rightMargin: DesignSystem.spaceLg
                    height: 1
                    color: DesignSystem.border
                }

                // "我的会话" 标题 + 新建按钮
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    Layout.topMargin: DesignSystem.spaceMd
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: DesignSystem.spaceMd
                        anchors.rightMargin: DesignSystem.spaceMd
                        spacing: 0

                        Text {
                            text: "我的会话"
                            color: DesignSystem.textSecondary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.5
                        }
                        Item { Layout.fillWidth: true }

                        // 新建会话 [+]
                        Rectangle {
                            width: 20; height: 20; radius: DesignSystem.radiusSm
                            color: addSessionHover.containsMouse ? DesignSystem.selected : DesignSystem.bgTertiary
                            Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }
                            Text {
                                anchors.centerIn: parent
                                text: "\u002B" // +
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontMono
                                font.pixelSize: 14
                                font.bold: true
                            }
                            MouseArea {
                                id: addSessionHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appCore.createConnection()
                            }
                        }
                    }
                }

                // 已保存会话列表
                ListView {
                    id: sessionList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: appCore.savedPorts
                    clip: true
                    spacing: 0
                    cacheBuffer: 200

                    // 空状态提示
                    footer: Item {
                        width: ListView.view.width
                        height: sessionList.count === 0 ? 28 : 0
                        visible: sessionList.count === 0
                        Text {
                            anchors.centerIn: parent
                            text: "点击 [+] 创建第一个会话"
                            color: DesignSystem.textSecondary
                            font.family: DesignSystem.fontBody
                            font.pixelSize: 10
                            opacity: 0.6
                        }
                    }

                    delegate: Rectangle {
                        id: sessionItem
                        readonly property bool currentSession: {
                            const activeIndex = appCore.currentTabIndex
                            return activeIndex >= 0 && appCore.findTabForSavedPort(index) === activeIndex
                        }
                        width: ListView.view.width
                        height: 36
                        color: currentSession ? DesignSystem.accent10
                                              : (sessionHover.containsMouse ? DesignSystem.hover : "transparent")
                        Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }
                        opacity: model.available ? 1.0 : 0.45

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: DesignSystem.spaceMd
                            anchors.rightMargin: DesignSystem.spaceMd
                            spacing: DesignSystem.spaceSm

                            // 类型指示器圆点
                            Rectangle {
                                width: 8; height: 8; radius: 4
                                color: {
                                    if (model.connected) return DesignSystem.success
                                    if (!model.available) return DesignSystem.textSecondary
                                    switch(model.type) {
                                        case 0: return DesignSystem.accent   // 串口
                                        case 1: return DesignSystem.warning  // 终端
                                        case 2: return DesignSystem.success  // SSH
                                        default: return DesignSystem.textSecondary
                                    }
                                }
                            }

                            Text {
                                text: model.summary
                                color: model.available ? DesignSystem.textPrimary : DesignSystem.textSecondary
                                font.family: DesignSystem.fontBody
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            // 不可用标记
                            Text {
                                text: "不可用"
                                color: DesignSystem.error
                                font.family: DesignSystem.fontBody
                                font.pixelSize: 10
                                visible: !model.available
                            }
                        }

                        MouseArea {
                            id: sessionHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    sessionContextMenu.sessionIndex = index
                                    sessionContextMenu.sessionType = model.type
                                    sessionContextMenu.sessionSummary = model.summary
                                    sessionContextMenu.connected = false
                                    // 检查是否已有对应 Tab 及其连接状态
                                    var tabIdx = appCore.findTabForSavedPort(index)
                                    sessionContextMenu.tabIndex = tabIdx
                                    if (tabIdx >= 0) {
                                        var page = appCore.getTabPage(tabIdx)
                                        sessionContextMenu.connected = page ? page.connected : false
                                    }
                                    sessionContextMenu.popup()
                                }
                                else if (model.type === 0) {
                                    const tab = appCore.findTabForSavedPort(index)
                                    if (tab >= 0) appCore.setCurrentTab(tab)
                                    else if (model.available) appCore.connectSavedPort(index)
                                }
                            }
                            onDoubleClicked: if (model.type !== 0) appCore.connectSavedPort(index)
                        }

                        // 右键菜单
                        Menu {
                            id: sessionContextMenu
                            property int sessionIndex: -1
                            property int sessionType: -1
                            property string sessionSummary: ""
                            property bool connected: false
                            property int tabIndex: -1

                            // 连接/断开 (串口/SSH) 或 打开/关闭 (终端)
                            MenuItem {
                                text: {
                                    if (sessionContextMenu.sessionType === 1) {
                                        return sessionContextMenu.connected ? "关闭终端" : "打开终端"
                                    } else {
                                        return sessionContextMenu.connected ? "断开连接" : "连接"
                                    }
                                }
                                onTriggered: appCore.toggleSavedPort(sessionContextMenu.sessionIndex)
                            }

                            MenuItem {
                                text: "重命名"
                                onTriggered: {
                                    renameDialog.savedPortIndex = sessionContextMenu.sessionIndex
                                    renameDialog.isSavedPort = true
                                    renameDialog.currentName = model.name
                                    renameDialog.open()
                                }
                            }

                            // 关闭 Tab (仅串口/SSH, CMD 终端直接打开/关闭, 没有常驻 Tab)
                            MenuItem {
                                text: "关闭"
                                visible: sessionContextMenu.sessionType === 0 || sessionContextMenu.sessionType === 1
                                height: visible ? implicitHeight : 0
                                onTriggered: appCore.closeTabForSavedPort(sessionContextMenu.sessionIndex)
                            }

                            MenuSeparator {
                                visible: sessionContextMenu.sessionType === 0 || sessionContextMenu.sessionType === 1
                                height: visible ? implicitHeight : 0
                            }

                            MenuItem {
                                text: "删除"
                                onTriggered: appCore.removeSavedPort(sessionContextMenu.sessionIndex)
                            }
                        }

                        ToolTip {
                            visible: sessionHover.containsMouse && !model.available
                            text: "端口未连接或不存在"
                            delay: 300
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                // 底部操作按钮
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: DesignSystem.spaceMd
                    Layout.leftMargin: DesignSystem.spaceMd
                    Layout.rightMargin: DesignSystem.spaceMd
                    spacing: 1

                    Rectangle {
                        Layout.fillWidth: true; height: 1
                        color: DesignSystem.border
                        Layout.bottomMargin: DesignSystem.spaceXs
                    }

                    // 设置按钮
                    Rectangle {
                        Layout.fillWidth: true
                        height: 32; radius: DesignSystem.radiusSm
                        color: settingsNavHover.containsMouse ? DesignSystem.hover : "transparent"
                        Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: DesignSystem.spaceSm
                            anchors.rightMargin: DesignSystem.spaceSm
                            spacing: DesignSystem.spaceSm
                            Text {
                                text: "设置"
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontBody; font.pixelSize: 12
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: DesignSystem.iconSettings
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontBody; font.pixelSize: 14
                            }
                        }
                        MouseArea {
                            id: settingsNavHover
                            anchors.fill: parent; hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                console.log("[Sidebar] 设置 clicked, opening directly")
                                settingsDialog.open()
                            }
                        }
                    }

                    // 关于按钮
                    Rectangle {
                        Layout.fillWidth: true
                        height: 32; radius: DesignSystem.radiusSm
                        color: aboutNavHover.containsMouse ? DesignSystem.hover : "transparent"
                        Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: DesignSystem.spaceSm
                            anchors.rightMargin: DesignSystem.spaceSm
                            spacing: DesignSystem.spaceSm
                            Text {
                                text: "关于"
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontBody; font.pixelSize: 12
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: DesignSystem.iconInfo
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontBody; font.pixelSize: 14
                            }
                        }
                        MouseArea {
                            id: aboutNavHover
                            anchors.fill: parent; hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                console.log("[Sidebar] 关于 clicked, opening directly")
                                aboutDialog.open()
                            }
                        }
                    }
                }
            }
        } // 侧边栏结束

        // ═══════════════════════════════════════════
        // 主内容区 (Content Area)
        // ═══════════════════════════════════════════
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ── 空状态页 (无 Tab 时显示) ──
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: DesignSystem.bgPrimary
                visible: !appCore.tabModel || appCore.tabModel.count === 0

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: DesignSystem.spaceLg

                    // Logo
                    Item {
                        Layout.alignment: Qt.AlignHCenter
                        width: 96; height: 96

                        Image {
                            anchors.fill: parent
                            source: "qrc:/icons/logo-ui.png"
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            mipmap: true
                            sourceSize.width: 384
                            sourceSize.height: 384
                        }
                    }

                    // 标题 + 标语
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: "串口调试平台"
                        color: DesignSystem.textPrimary
                        font.family: DesignSystem.fontHead
                        font.pixelSize: 22
                        font.bold: true
                    }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: "创建会话并开始收发串口数据"
                        color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody
                        font.pixelSize: 13
                    }

                    Item { height: DesignSystem.spaceSm }

                    // 操作按钮
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: DesignSystem.spaceMd

                        // 创建会话 (主按钮)
                        Rectangle {
                            id: emptyCreateBtn
                            width: emptyCreateText.implicitWidth + 32
                            height: 36; radius: DesignSystem.radiusMd
                            color: emptyCreateHover.containsMouse ? DesignSystem.accentHover : DesignSystem.accent
                            Behavior on color { ColorAnimation { duration: DesignSystem.animNormal } }

                            Text {
                                id: emptyCreateText
                                anchors.centerIn: parent
                                text: "创建会话"
                                color: DesignSystem.textInverse
                                font.family: DesignSystem.fontBody
                                font.pixelSize: 13
                                font.bold: true
                            }
                            MouseArea {
                                id: emptyCreateHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appCore.createConnection()
                            }
                        }

                        // 打开设置 (次要按钮)
                        Rectangle {
                            id: emptySettingsBtn
                            width: emptySettingsText.implicitWidth + 32
                            height: 36; radius: DesignSystem.radiusMd
                            color: emptySettingsHover.containsMouse ? DesignSystem.hover : DesignSystem.bgTertiary
                            border.width: 1; border.color: DesignSystem.border
                            Behavior on color { ColorAnimation { duration: DesignSystem.animNormal } }

                            Text {
                                id: emptySettingsText
                                anchors.centerIn: parent
                                text: "打开设置"
                                color: DesignSystem.textPrimary
                                font.family: DesignSystem.fontBody
                                font.pixelSize: 13
                            }
                            MouseArea {
                                id: emptySettingsHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appCore.openSettings()
                            }
                        }
                    }

                    Item { height: DesignSystem.spaceLg }

                    // 分隔线
                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 360; height: 1
                        color: DesignSystem.border
                    }

                    // 快速开始指南
                    ColumnLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: DesignSystem.spaceSm
                        Layout.topMargin: DesignSystem.spaceSm

                        Repeater {
                            model: [
                                "点击 [+] 创建串口或终端会话",
                                "CLI: serial-monitor-cli --list",
                                "CLI: serial-monitor-cli --connect COM3"
                            ]
                            RowLayout {
                                spacing: DesignSystem.spaceSm
                                Text {
                                    text: "\u276F" // ❯
                                    color: DesignSystem.accent
                                    font.family: DesignSystem.fontMono
                                    font.pixelSize: 11
                                }
                                Text {
                                    text: modelData
                                    color: DesignSystem.textSecondary
                                    font.family: DesignSystem.fontMono
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }
            } // 空状态页结束

            // ── TabBar + 内容区 (有 Tab 时显示) ──
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                visible: appCore.tabModel && appCore.tabModel.count > 0

                // 混合会话时保留标签，用于在串口工作区和终端之间切换。
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    visible: appCore.tabModel.count > appCore.serialTabCount
                    color: DesignSystem.bgSecondary

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width; height: 1
                        color: DesignSystem.border
                    }

                    RowLayout {
                        anchors.fill: parent
                        spacing: 0

                        // 可滚动 Tab 列表
                        ListView {
                            id: tabBarList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: appCore.tabModel
                            orientation: ListView.Horizontal
                            clip: true
                            spacing: 0
                            currentIndex: appCore.currentTabIndex

                            delegate: Rectangle {
                                id: tabDelegate
                                width: Math.max(140, Math.min(220, tabTitle.implicitWidth + 56))
                                height: ListView.view.height
                                color: {
                                    if (index === appCore.currentTabIndex) return DesignSystem.bgPrimary
                                    if (tabHoverArea.containsMouse) return DesignSystem.hover
                                    return "transparent"
                                }
                                Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                                // 底部激活指示线
                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width; height: 2
                                    color: index === appCore.currentTabIndex ? DesignSystem.accent : "transparent"
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: DesignSystem.spaceMd
                                    anchors.rightMargin: DesignSystem.spaceXs
                                    spacing: DesignSystem.spaceSm

                                    // 连接状态指示器
                                    Rectangle {
                                        width: 6; height: 6; radius: 3
                                        color: model.connected ? DesignSystem.success : DesignSystem.textSecondary
                                    }

                                    // Tab 标题
                                    Text {
                                        id: tabTitle
                                        text: model.title
                                        color: index === appCore.currentTabIndex ? DesignSystem.textPrimary : DesignSystem.textSecondary
                                        font.family: DesignSystem.fontBody
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    // 关闭按钮 (悬停或选中时显示)
                                    Rectangle {
                                        z: 10
                                        width: 20; height: 20; radius: DesignSystem.radiusSm
                                        color: tabCloseHover.containsMouse ? DesignSystem.error + "1A" : "transparent"
                                        visible: tabHoverArea.containsMouse || index === appCore.currentTabIndex

                                        Text {
                                            anchors.centerIn: parent
                                            text: "\u2715" // ✕
                                            color: tabCloseHover.containsMouse ? DesignSystem.error : DesignSystem.textSecondary
                                            font.pixelSize: 11
                                            font.bold: true
                                        }

                                        MouseArea {
                                            id: tabCloseHover
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            z: 10
                                            cursorShape: Qt.PointingHandCursor
                                            propagateComposedEvents: false
                                            onClicked: {
                                                appCore.closeTab(index)
                                                mouse.accepted = true
                                            }
                                        }
                                    }
                                }

                                // 点击切换 Tab (z:-1 确保不遮挡关闭按钮)
                                MouseArea {
                                    id: tabHoverArea
                                    anchors.fill: parent
                                    z: -1
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function(mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            tabContextMenu.tabIndex = index
                                            tabContextMenu.tabType = model.tabType
                                            tabContextMenu.connected = model.connected
                                            tabContextMenu.popup()
                                        } else {
                                            appCore.setCurrentTab(index)
                                        }
                                    }
                                }

                                // Tab 右键菜单
                                Menu {
                                    id: tabContextMenu
                                    property int tabIndex: -1
                                    property int tabType: -1
                                    property bool connected: false

                                    MenuItem {
                                        text: tabContextMenu.connected ? "断开连接" : "连接"
                                        visible: tabContextMenu.tabType === 0
                                        height: visible ? implicitHeight : 0
                                        onTriggered: appCore.toggleConnection(tabContextMenu.tabIndex)
                                    }

                                    MenuItem {
                                        text: "重命名"
                                        onTriggered: root.editTabName(tabContextMenu.tabIndex)
                                    }

                                    MenuItem {
                                        text: "更改配置"
                                        visible: tabContextMenu.tabType === 0
                                        height: visible ? implicitHeight : 0
                                        onTriggered: root.editSerialConfig(tabContextMenu.tabIndex)
                                    }

                                    MenuSeparator {
                                        visible: tabContextMenu.tabType === 0
                                        height: visible ? implicitHeight : 0
                                    }

                                    MenuItem {
                                        text: "关闭"
                                        onTriggered: appCore.closeTab(tabContextMenu.tabIndex)
                                    }
                                }
                            }
                        }

                        // 新建 Tab [+]
                        Rectangle {
                            id: newTabBtn
                            Layout.preferredWidth: 36
                            Layout.fillHeight: true
                            color: newTabHover.containsMouse ? DesignSystem.hover : "transparent"
                            Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                            Text {
                                anchors.centerIn: parent
                                text: "\u002B" // +
                                color: DesignSystem.textSecondary
                                font.family: DesignSystem.fontMono
                                font.pixelSize: 16
                                font.bold: true
                            }
                            MouseArea {
                                id: newTabHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appCore.createConnection()
                            }
                            ToolTip {
                                visible: newTabHover.containsMouse
                                text: "新建会话 (Ctrl+T)"
                                delay: 500
                            }
                        }

                        // 关闭当前 Tab [✕]
                        Rectangle {
                            id: closeTabBtn
                            Layout.preferredWidth: 36
                            Layout.fillHeight: true
                            color: closeTabHover.containsMouse ? DesignSystem.error + "1A" : "transparent"
                            Behavior on color { ColorAnimation { duration: DesignSystem.animFast } }

                            Text {
                                anchors.centerIn: parent
                                text: "\u2715" // ✕
                                color: closeTabHover.containsMouse ? DesignSystem.error : DesignSystem.textSecondary
                                font.pixelSize: 14
                            }
                            MouseArea {
                                id: closeTabHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: appCore.closeCurrentTab()
                            }
                            ToolTip {
                                visible: closeTabHover.containsMouse
                                text: "关闭当前 (Ctrl+W)"
                                delay: 500
                            }
                        }
                    }
                } // TabBar 结束

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    color: DesignSystem.bgSecondary
                    visible: root.serialWorkspaceVisible
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: DesignSystem.spaceSm
                        anchors.rightMargin: DesignSystem.spaceSm
                        spacing: 6
                        ToolButton {
                            objectName: "workspaceSearch"
                            text: "搜索"
                            onClicked: root.openSerialSearch()
                        }
                        ToolButton {
                            text: "标记"
                            onClicked: highlightWindow.showAndActivate()
                        }
                        ToolButton {
                            objectName: "workspaceTimestamps"
                            text: "时间戳"
                            checkable: true
                            checked: root.sharedTimestamps
                            onClicked: root.sharedTimestamps = checked
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: {
                                const page = root.activeSerialPage()
                                return (page ? "当前栏位 · " + page.portName + "   " : "")
                                       + appCore.serialTabCount + " / " + appCore.maxSerialTabs
                            }
                            color: DesignSystem.textSecondary
                        }
                    }
                }

                SplitView {
                    id: tabSplit
                    objectName: "serialWorkspace"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    orientation: Qt.Horizontal
                    readonly property int handleWidth: 8
                    property int balancedSerialCount: -1
                    onWidthChanged: if (balancedSerialCount < 0) Qt.callLater(root.refreshSerialViews)

                    handle: Item {
                        implicitWidth: tabSplit.handleWidth
                        Rectangle {
                            anchors.centerIn: parent
                            width: 1
                            height: parent.height
                            color: parent.SplitHandle.hovered || parent.SplitHandle.pressed
                                   ? DesignSystem.accent : DesignSystem.border
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 3
                            height: 25
                            radius: 1.5
                            color: parent.SplitHandle.hovered || parent.SplitHandle.pressed
                                   ? DesignSystem.accent : DesignSystem.textSecondary
                        }
                        HoverHandler { cursorShape: Qt.SplitHCursor }
                    }

                    Repeater {
                        id: tabRepeater
                        model: appCore.tabModel
                        onItemAdded: Qt.callLater(root.refreshSerialViews)
                        onItemRemoved: Qt.callLater(root.refreshSerialViews)

                        Loader {
                            id: tabLoader
                            readonly property bool serial: model.tabType === 0
                            readonly property int tabIndex: index
                            readonly property var page: model.page
                            readonly property bool current: tabIndex === appCore.currentTabIndex
                            visible: root.serialWorkspaceVisible ? serial : current
                            SplitView.minimumWidth: serial ? 232 : 0
                            sourceComponent: serial ? serialContent : terminalContent

                            Component {
                                id: serialContent
                                SerialTab {
                                    objectName: "serialPane"
                                    tabPage: tabLoader.page
                                    activePane: tabLoader.current
                                    sharedTimestamps: root.sharedTimestamps
                                    logFontColor: appCore.logFontColor
                                    highlightRules: root.sharedHighlightRules
                                    onActivateRequested: {
                                        if (!tabLoader.current) appCore.setCurrentTab(tabLoader.tabIndex)
                                    }
                                    onCloseRequested: appCore.closeTab(tabLoader.tabIndex)
                                    onSessionMenuRequested: {
                                        serialPaneMenu.page = tabLoader.page
                                        serialPaneMenu.popup()
                                    }
                                }
                            }
                            Component {
                                id: terminalContent
                                TerminalTab {
                                    tabPage: tabLoader.page
                                }
                            }
                            onLoaded: Qt.callLater(root.refreshSerialViews)
                        }
                    }
                }
            } // TabBar + 内容区结束
        } // 主内容区结束
    } // RowLayout (侧边栏+主内容区) 结束

    // ═══════════════════════════════════════════════
    // 状态栏 (StatusBar — 窗口最底部，仅主内容区宽度)
    // ═══════════════════════════════════════════════
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 24
        visible: !root.serialWorkspaceVisible
        color: DesignSystem.bgSecondary

        Rectangle {
            anchors.top: parent.top
            width: parent.width; height: 1
            color: DesignSystem.border
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: DesignSystem.spaceMd
            anchors.rightMargin: DesignSystem.spaceMd
            spacing: 12

            // 端口/状态文本
            Text {
                text: appCore.statusText || "就绪"
                color: appCore.hasActiveTab ? DesignSystem.success : DesignSystem.textSecondary
                font.family: DesignSystem.fontMono
                font.pixelSize: 11
            }

            // 端口配置
            Text {
                text: appCore.portConfigText
                color: DesignSystem.textSecondary
                font.family: DesignSystem.fontMono
                font.pixelSize: 11
                visible: appCore.hasActiveTab && text !== ""
            }

            // RX 统计
            Text {
                text: appCore.rxBytesText
                color: DesignSystem.info
                font.family: DesignSystem.fontMono
                font.pixelSize: 11
                visible: appCore.hasActiveTab
            }

            // TX 统计
            Text {
                text: appCore.txBytesText
                color: DesignSystem.warning
                font.family: DesignSystem.fontMono
                font.pixelSize: 11
                visible: appCore.hasActiveTab
            }

            // 运行时长
            Text {
                text: appCore.uptimeText
                color: DesignSystem.textSecondary
                font.family: DesignSystem.fontMono
                font.pixelSize: 11
                visible: appCore.hasActiveTab && text !== ""
            }
        }
    } // 状态栏结束
    } // 顶层 ColumnLayout 结束

    // ═══════════════════════════════════════════════
    // 弹出层 (Popups)
    // ═══════════════════════════════════════════════

    Settings {
        id: highlightSettings
        category: "serial-log-highlights"
        property string rulesJson: ""
    }

    SearchWindow {
        id: searchWindow
        objectName: "workspaceSearchWindow"
        transientParent: root
        views: root.serialWorkspaceVisible ? root.serialViews : []
        onVisibleChanged: if (visible) root.applyTitleTheme()
        onMatchActivated: function(view, row, start, length) {
            for (const pane of root.serialViews) {
                if (pane !== view) pane.clearSelection()
            }
            const index = appCore.indexOfTabPage(view.tabPage)
            if (index < 0) return
            appCore.setCurrentTab(index)
            view.selectRange(row, start, length)
        }
    }

    HighlightWindow {
        id: highlightWindow
        transientParent: root
        onVisibleChanged: if (visible) root.applyTitleTheme()
        onRulesChanged: function(rules) {
            root.sharedHighlightRules = rules
            highlightSettings.rulesJson = JSON.stringify(rules)
        }
    }

    Dialog {
        id: serialLimitDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        title: "串口工作区已满"
        modal: true
        standardButtons: Dialog.Ok
        Label { text: "最多同时打开 " + appCore.maxSerialTabs + " 个串口会话。请先关闭一个串口栏位。" }
    }

    Menu {
        id: serialPaneMenu
        property var page: null
        MenuItem {
            text: serialPaneMenu.page?.connected ? "断开连接" : "连接"
            enabled: serialPaneMenu.page !== null
            onTriggered: appCore.toggleConnection(appCore.indexOfTabPage(serialPaneMenu.page))
        }
        MenuItem { text: "重命名"; onTriggered: root.editTabName(appCore.indexOfTabPage(serialPaneMenu.page)) }
        MenuItem { text: "更改配置"; onTriggered: root.editSerialConfig(appCore.indexOfTabPage(serialPaneMenu.page)) }
        MenuSeparator {}
        MenuItem { text: "关闭会话"; onTriggered: appCore.closeTab(appCore.indexOfTabPage(serialPaneMenu.page)) }
    }

    // 重命名对话框 (支持 Tab 重命名和会话重命名)
    Dialog {
        id: renameDialog
        property int tabIndex: -1
        property int savedPortIndex: -1
        property bool isSavedPort: false
        property string currentName: ""
        anchors.centerIn: parent
        modal: true
        title: isSavedPort ? "重命名会话" : "重命名 Tab"
        background: Rectangle {
            color: DesignSystem.bgSecondary; radius: DesignSystem.radiusLg
            border.width: 1; border.color: DesignSystem.border
        }

        contentItem: ColumnLayout {
            spacing: DesignSystem.spaceMd
            TextField {
                id: renameInput
                text: renameDialog.currentName
                Layout.preferredWidth: 280
                font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeLg
                color: DesignSystem.textPrimary
                selectByMouse: true; focus: true
                background: Rectangle {
                    color: DesignSystem.bgTertiary; radius: DesignSystem.radiusSm
                    border.width: 1; border.color: renameInput.activeFocus ? DesignSystem.accent : DesignSystem.border
                }
                onAccepted: renameDialog.accept()
            }
        }

        footer: RowLayout {
            spacing: DesignSystem.spaceSm
            // 按钮居中显示
            Item { Layout.fillWidth: true }
            Rectangle {
                width: 72; height: 30; radius: DesignSystem.radiusSm
                color: cancelRenameHover.containsMouse ? DesignSystem.hover : DesignSystem.bgTertiary
                border.width: 1; border.color: DesignSystem.border
                Text { anchors.centerIn: parent; text: "取消"; color: DesignSystem.textSecondary; font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd }
                MouseArea { id: cancelRenameHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: renameDialog.reject() }
            }
            Rectangle {
                width: 72; height: 30; radius: DesignSystem.radiusSm
                color: confirmRenameHover.containsMouse ? DesignSystem.accentHover : DesignSystem.accent
                Text { anchors.centerIn: parent; text: "确定"; color: DesignSystem.textInverse; font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd; font.bold: true }
                MouseArea { id: confirmRenameHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: renameDialog.accept() }
            }
            Item { Layout.fillWidth: true }
        }

        onOpened: { renameInput.text = currentName; renameInput.selectAll(); renameInput.forceActiveFocus() }
        onAccepted: {
            if (renameInput.text.trim().length > 0) {
                if (isSavedPort) {
                    appCore.renameSavedPort(savedPortIndex, renameInput.text)
                } else {
                    appCore.renameTab(tabIndex, renameInput.text)
                }
            }
        }
    }

    // 连接向导
    ConnectionWizard {
        id: connectionWizard
        parent: Overlay.overlay
    }

    // 设置对话框
    Dialog {
        id: updateDialog
        objectName: "releaseUpdateDialog"
        property var details: ({})
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, root.width - 32)
        z: 10
        modal: false
        title: details.hasUpdate ? "发现新版本" : "检查更新"
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: {
                    const status = updateDialog.details
                    if (status.error) return status.errorMsg
                    if (!status.hasUpdate) return "当前版本没有可用更新。"
                    return "当前 " + appCore.currentVersion() + "　可用 " + status.latestVersion + "\n" + status.packageName
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                visible: !!updateDialog.details.releaseNotes
                contentWidth: availableWidth
                TextArea {
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    text: updateDialog.details.releaseNotes || ""
                }
            }
            Button {
                visible: !!updateDialog.details.hasUpdate
                text: "打开发布页"
                onClicked: Qt.openUrlExternally(updateDialog.details.htmlUrl)
            }
        }
    }

    SettingsDialog {
        id: settingsDialog
        parent: Overlay.overlay
    }

    // 关于 / 更新
    AboutDialog {
        id: aboutDialog
        transientParent: root
        onVisibleChanged: if (visible) root.applyTitleTheme()
    }

    // 串口参数重配置
    ReconfigureDialog {
        id: reconfigureDialog
        parent: Overlay.overlay
    }

} // ApplicationWindow 结束
