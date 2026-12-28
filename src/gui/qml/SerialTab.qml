import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import EmberDesign 1.0
import "LineEndings.js" as Endings

/// 串口 Tab — 日志查看 + 数据发送面板
/// 设计对齐: docs/design.pen 中的 SerialTerminalPage
Rectangle {
    id: root
    anchors.fill: parent
    color: DesignSystem.bgPrimary

    property var tabPage: null
    property bool activePane: false
    property string logFontColor: ""
    property string timestampColor: ""
    readonly property int logPixels: tabPage && tabPage.zoom ? tabPage.zoom : DesignSystem.logFontSize
    readonly property bool compact: width<460
    readonly property bool shortPane: height<300
    readonly property bool floatDetails: height<420
    function showFrame(row) {
        const detail=logList.model.hciDetail(row)
        if (floatDetails) {
            floatingInspector.inspect(detail)
            framePopup.open()
        } else inspector.inspect(detail)
    }
    ResizablePopup {
        id: framePopup
        title:"HCI (H4) · "+(root.tabPage ? root.tabPage.portName : "")
        parent:Overlay.overlay
        defaultHeight:390; defaultWidth:520
        HciInspector {id:floatingInspector; anchors.fill: parent; allowCollapse:false}
    }
    readonly property bool hci: !!tabPage && tabPage.receiveDisplayMode===3
    readonly property bool tracing: !!tabPage && tabPage.logModel.traceEnabled
    readonly property bool hasSelection: selStartRow >= 0 && selEndRow >= 0 &&
                                         (selStartRow!==selEndRow || selStartColumn!==selEndColumn)
    function setTrace(enabled) {
        if (!root.tabPage || root.hci) return
        root.activateRequested()
        root.tabPage.logModel.traceEnabled=enabled
    }
    function analyzeSelected() {
        if (!root.tabPage || !root.hasSelection) return
        const range = root.orderedSelection()
        selectionResult.frames=logList.model.analyzeSelection(root.selectedText(), range.startRow, range.endRow)
        selectionResult.open()
    }
    Popup {
        id: logMenu
        objectName: "bluetoothLogMenu"
        parent: Overlay.overlay
        padding: 5
        focus: true
        width: 178
        function showAt(point) {
            x=Math.max(0,Math.min(point.x,parent.width-width))
            y=Math.max(0,Math.min(point.y,parent.height-implicitHeight))
            open()
        }
        background: Rectangle { color:DesignSystem.bgSecondary; border.color:DesignSystem.border; radius:6 }
        contentItem: Column {
            spacing: 3
            CommandButton {
                width:parent.width; text:"复制"; enabled:root.hasSelection
                onClicked:{ logMenu.close(); root.copySelection() }
            }
            CommandButton {
                objectName:"analyzeSelection"
                width:parent.width; text:"解析选中数据"; enabled:root.hasSelection && !root.hci
                onClicked:{ logMenu.close(); root.analyzeSelected() }
            }
            CommandButton {
                width:parent.width; text:"解析全部日志"; enabled:!root.hci && !root.tracing
                onClicked:{ logMenu.close(); root.setTrace(true) }
            }
            CommandButton {
                width:parent.width; text:"清除解析结果"; enabled:root.tracing && !root.hci
                onClicked:{ logMenu.close(); root.setTrace(false) }
            }
        }
    }
    ResizablePopup {
        id: selectionResult
        objectName:"bluetoothSelectionResult"
        parent: Overlay.overlay
        defaultWidth:560; defaultHeight:400
        property var frames: []
        title:"选区解析 · "+(root.tabPage ? root.tabPage.portName : "")+" · "+frames.length+" 帧"
        onClosed:frames=[]
        ListView {
            id: selectedFrames
            anchors.fill:parent; anchors.margins:8
            clip:true; spacing:6
            model:selectionResult.frames
            ScrollBar.vertical: ScrollBar {}
            delegate: BluetoothAnnotation {
                required property var modelData
                frame:modelData
                expanded:true
                TapHandler { onTapped: parent.expanded=!parent.expanded }
                width:selectedFrames.width-12
                pixels:Math.max(13,root.logPixels-1)
            }
            Text {
                anchors.centerIn:parent; width:parent.width-24
                visible:!selectedFrames.count
                horizontalAlignment:Text.AlignHCenter
                text:"未识别到协议帧，请选中完整的十六进制数据。"
                color:DesignSystem.textPrimary; wrapMode:Text.Wrap
            }
        }
    }
    property real wheelTravel: 0
    function zoomBy(step) {
        if (!tabPage) return
        const next=Math.min(36,Math.max(10,logPixels+step))
        tabPage.zoom=(!step || next===DesignSystem.logFontSize) ? 0 : next
        logList.scheduleTail()
    }
    Shortcut {sequence: "Ctrl+0"; enabled:root.activePane && root.visible && !tools.visible; onActivated:root.zoomBy(0)}
    SerialTools {id:tools; page:root.tabPage}
    onTimestampColorChanged: updateLogFontColor()
    onHciChanged: Qt.callLater(function(){if (inspector) inspector.inspect({})})
    property var highlightRules: []
    property bool commandUiVisible: false
    signal activateRequested()
    signal closeRequested()
    signal sessionMenuRequested()
    signal reconfigureRequested()
    signal commandsRequested(Item anchor)
    property bool selecting: false
    property int selStartRow: -1
    property int selStartColumn: 0
    property int selEndRow: -1
    property int selEndColumn: 0
    property int caretRow: -1
    property int caretColumn: 0
    property int activeSearchRow: -1
    property bool sendHexMode: false  // HEX发送模式切换

    // 断开状态下，回车键重新连接 (仅当前 Tab 可见时生效)
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: root.visible && root.activePane && root.tabPage &&
                 !root.tabPage.connected && !sendInput.activeFocus && !root.commandUiVisible
        onActivated: root.tabPage.reconnect()
    }

    Shortcut { sequence: "Ctrl+A"; enabled: selectionArea.activeFocus; onActivated: root.selectAllLogs() }
    Shortcut { sequence: "Ctrl+C"; enabled: selectionArea.activeFocus; onActivated: root.copySelection() }

    TapHandler {
        gesturePolicy: TapHandler.DragThreshold
        onPressedChanged: if (pressed) root.activateRequested()
    }

    FontMetrics {
        id: logMetrics
        font.family: DesignSystem.fontMono
        font.pixelSize: root.logPixels
    }

    function selectedText() {
        if (!logList.model || selStartRow < 0 || selEndRow < 0) return ""
        return logList.model.getRangeText(selStartRow, selStartColumn,
                                          selEndRow, selEndColumn)
    }

    function copySelection() {
        var text = selectedText()
        if (!text) return
        clipboardHelper.text = text
        clipboardHelper.selectAll()
        clipboardHelper.copy()
    }

    function selectAllLogs() {
        if (!logList.model || logList.count === 0) return
        root.selStartRow = 0
        root.selStartColumn = 0
        root.selEndRow = logList.count - 1
        root.selEndColumn = logList.model.getText(root.selEndRow).length
        root.caretRow = root.selEndRow
        root.caretColumn = root.selEndColumn
    }

    function clearSelection() {
        selStartRow = -1; selEndRow = -1
        activeSearchRow = -1
    }

    function orderedSelection() {
        var forward = selStartRow < selEndRow ||
                      (selStartRow === selEndRow && selStartColumn <= selEndColumn)
        return forward
            ? { startRow: selStartRow, startColumn: selStartColumn,
                endRow: selEndRow, endColumn: selEndColumn }
            : { startRow: selEndRow, startColumn: selEndColumn,
                endRow: selStartRow, endColumn: selStartColumn }
    }

    function selectionForRow(row, length) {
        if (selStartRow < 0 || selEndRow < 0) return { start: 0, end: 0 }
        var s = orderedSelection()
        if (row < s.startRow || row > s.endRow) return { start: 0, end: 0 }
        var begin = row === s.startRow ? Math.max(0, Math.min(length, s.startColumn)) : 0
        var end = row === s.endRow ? Math.max(0, Math.min(length, s.endColumn)) : length
        return { start: begin, end: end }
    }

    function selectRange(row, start, length) {
        selStartRow = row; selStartColumn = start
        selEndRow = row; selEndColumn = start + length
        caretRow = row; caretColumn = start + length
        activeSearchRow = row
        logList.positionViewAtIndex(row, ListView.Center)
    }

    function openExport() {
        if (!root.tabPage) return
        var s = appCore.loadSettings()
        exportDialog.defaultSuffix = (s.exportFormat === "text") ? "txt" : "json"
        exportDialog.open()
    }

    // 隐藏的 TextArea 用于复制选中文本到剪贴板
    TextArea {
        id: clipboardHelper
        visible: false
        width: 0; height: 0
    }

    onTabPageChanged: {
        applyThemeToModel()
        updateHighlights()
        updateLogFontColor()
    }
    onHighlightRulesChanged: updateHighlights()
    onLogFontColorChanged: updateLogFontColor()

    function updateLogFontColor() {
        if (root.tabPage) root.tabPage.logModel.timeColor=root.timestampColor
        if (root.tabPage) root.tabPage.logModel.logFontColor = root.logFontColor
    }

    Connections {
        target: root.tabPage
        function onShowTimestampChanged() { root.clearSelection() }
    }

    function updateHighlights() {
        if (root.tabPage) root.tabPage.logModel.setHighlightRules(root.highlightRules)
    }

    function applyThemeToModel() {
        if (root.tabPage && root.tabPage.logModel)
            root.tabPage.logModel.darkTheme = DesignSystem.isDark
    }

    Connections {
        target: DesignSystem
        function onThemeChanged() { root.applyThemeToModel() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: DesignSystem.paneChrome

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 2
                color: root.activePane ? DesignSystem.accent : DesignSystem.border
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onClicked: root.sessionMenuRequested()
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: DesignSystem.spaceSm
                anchors.rightMargin: DesignSystem.spaceXs
                spacing: 6
                Text {
                    objectName: "serialPaneTitle"
                    text: root.tabPage ? root.tabPage.tabTitle.replace(/^\[串口\]\s*/, "") : ""
                    color: DesignSystem.textPrimary
                    font.family: DesignSystem.fontMono
                    font.pixelSize: DesignSystem.fontSizeLg
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: root.tabPage && root.tabPage.connected ? "● 已连接" : "○ 未连接"
                    color: root.tabPage && root.tabPage.connected ? DesignSystem.success : DesignSystem.textSecondary
                    font.pixelSize: DesignSystem.fontSizeSm
                }
                ToolBtn {
                    visible:root.compact && root.shortPane
                    text:"⋯"; tooltip:"分包与控制信号"
                    onClicked:moreTools.open()
                    Popup {
                        id:moreTools
                        y:parent.height; x:parent.width-width
                        background:Rectangle {color:DesignSystem.bgSecondary; border.color:DesignSystem.border; radius:5}
                        contentItem:Loader {sourceComponent:extraTools}
                    }
                }
                ToolBtn {
                    objectName: "serialPaneConfigure"
                    text: DesignSystem.iconSettings
                    tooltip: "更改配置"
                    onClicked: root.reconfigureRequested()
                }
                ToolBtn {
                    text: DesignSystem.iconClose
                    tooltip: "关闭此串口会话"
                    dangerColor: true
                    onClicked: root.closeRequested()
                }
            }
        }

        // ─────────────────────────────────────────────
        // 工具栏 (h=36)
        // ─────────────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 35
            color: DesignSystem.paneChrome

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: DesignSystem.spaceXs
                anchors.rightMargin: DesignSystem.spaceXs
                spacing: root.width<260 ? 1 : 3

                ComboBox {
                    id: receiveMode
                    Layout.preferredWidth: root.compact ? 63 : 90
                    Layout.preferredHeight: 27
                    model: ["自动", "文本", "HEX", "HCI (H4)"]
                    displayText: root.compact && root.hci ? "HCI" : currentText
                    currentIndex: root.tabPage ? root.tabPage.receiveDisplayMode : 0
                    onActivated: function(index) {
                        if (root.tabPage) root.tabPage.setReceiveDisplayMode(index)
                    }
                    Accessible.name: "接收显示模式"
                    ToolTip.visible: hovered
                    ToolTip.text: "接收显示 · 自动 / 文本 / HEX / 蓝牙 HCI (H4)"
                    palette.text: DesignSystem.textPrimary
                    palette.windowText: DesignSystem.textPrimary
                    palette.buttonText: DesignSystem.textPrimary
                    palette.base: DesignSystem.bgSecondary
                    background: Rectangle {
                        color: DesignSystem.bgTertiary
                        radius: DesignSystem.radiusSm
                        border.color: receiveMode.activeFocus ? DesignSystem.accent : DesignSystem.border
                    }
                }

                Loader {active: !root.compact; visible:active; sourceComponent:extraTools}
                // 暂停/继续
                ToggleBtn {
                    Layout.preferredWidth: 26
                    text: root.tabPage && root.tabPage.paused ? DesignSystem.iconPlay : DesignSystem.iconPause
                    checked: root.tabPage && root.tabPage.paused
                    onClicked: {
                        console.log("[SerialTab] Pause clicked, tabPage=", root.tabPage)
                        if (root.tabPage) root.tabPage.setPaused(!root.tabPage.paused)
                    }
                    tooltip: root.tabPage && root.tabPage.paused ? "继续" : "暂停"
                    warnColor: true
                }

                // HEX 发送模式切换
                ToggleBtn {
                    Layout.preferredWidth: 32
                    text: "H-S"
                    checked: root.sendHexMode
                    onClicked: root.sendHexMode = !root.sendHexMode
                    tooltip: root.sendHexMode ? "HEX发送模式" : "ASCII发送模式"
                }

                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 20; color: DesignSystem.border }

                // 清空
                ToolBtn {
                    Layout.preferredWidth: 24
                    text: DesignSystem.iconClose; tooltip: "清空日志 (不可撤销)"
                    onClicked: {
                        console.log("[SerialTab] Clear clicked, tabPage=", root.tabPage)
                        if (root.tabPage) root.tabPage.clearLogs()
                    }
                    dangerColor: true
                }

                // 导出
                ToolBtn {
                    Layout.preferredWidth: 24
                    text: DesignSystem.iconExport; tooltip: "导出日志"
                    onClicked: root.openExport()
                }

                Item { Layout.fillWidth: true }

                ToggleBtn {
                    objectName: "serialPaneTimestamps"
                    Layout.preferredWidth: 30
                    text: "TS"
                    tooltip: "显示此会话的时间戳"
                    checked: !!root.tabPage && root.tabPage.showTimestamp
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: tooltip
                    Accessible.checked: checked
                    onClicked: {
                        if (root.tabPage) root.tabPage.setShowTimestamp(!root.tabPage.showTimestamp)
                    }
                }
            }
        }

        // 工具栏底部边框
        Loader {
            active:root.compact && !root.shortPane; visible:active
            Layout.leftMargin:4
            sourceComponent:extraTools
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: DesignSystem.border }

        // ─────────────────────────────────────────────
        // 日志视图 (ListView)
        // ─────────────────────────────────────────────
        ListView {
            id: logList
            objectName: "serialLogList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 35
            clip: true
            model: root.tabPage ? root.tabPage.logModel : null
            spacing: 0
            cacheBuffer: Math.min(height, 480)
            reuseItems: true
            pixelAligned: true

            Timer {
                id: autoScrollTimer
                interval: 24
                repeat: false
                onTriggered: {
                    if (!root.visible || !root.tabPage || !root.tabPage.autoScroll || root.selecting)
                        return
                    logList.positionViewAtEnd()
                }
            }

            // 等代理完成布局后再滚动，避免新日志到达时停在倒数一行。
            Connections {
                target: logList.model
                function onRowsInserted() { logList.scheduleTail() }
                function onTraceCaughtUp() { if (!root.hci) logList.scheduleTail() }
                function onDataChanged(first, last, roles) {
                    if (last.row === logList.count - 1 && !roles.length)
                        logList.scheduleTail()
                }
                function onModelReset() { root.clearSelection(); inspector.inspect({}); logList.scheduleTail() }
                function onRowsAboutToBeRemoved(parent,first,last) {
                    if(first!==0 || !root.hasSelection) return
                    if(Math.min(root.selStartRow,root.selEndRow)<=last) root.clearSelection()
                    else {
                        root.selStartRow-=last+1; root.selEndRow-=last+1
                        root.caretRow-=last+1
                    }
                }
            }

            onVisibleChanged: if (visible) scheduleTail()
            onCountChanged: if (!count && inspector) inspector.inspect({})

            function scheduleTail() {
                if (root.visible && root.tabPage && root.tabPage.autoScroll &&
                        !root.selecting && !autoScrollTimer.running)
                    autoScrollTimer.start()
            }

            delegate: Item {
                id: rowDelegate
                required property int index
                required property var model
                width: logList.width
                readonly property real logHeight: Math.max(DesignSystem.logLineHeight, logText.contentHeight + 4)
                readonly property var annotation: !root.hci && root.tracing ? model.btFrame : null
                height: logHeight + (note.active ? note.height + 5 : 0)
                property string plainText: model.plainDisplay || model.display
                readonly property real timestampWidth: root.tabPage && root.tabPage.showTimestamp && model.timestamp
                                                      ? logMetrics.advanceWidth("[" + model.timestamp + "] ") : 0
                readonly property string renderedHtml: {
                    const html = model.htmlDisplay || model.display
                    const indent = timestampWidth
                    return indent > 0 && width - indent - 16 > 36
                        ? "<p style='margin:0; margin-left:" + indent + "px; text-indent:-" +
                          indent + "px'>" + html + "</p>"
                        : html
                }
                property string selectionSignature: root.selStartRow + ":" + root.selStartColumn + ":" + root.selEndRow + ":" + root.selEndColumn

                function characterAt(px, py) {
                    return Math.max(0, Math.min(plainText.length,
                                               logText.positionAt(px - 8, py - 2)))
                }

                function wordRangeAt(column) {
                    var start = Math.max(0, Math.min(column, plainText.length))
                    var end = start
                    function isWord(ch) { return /[A-Za-z0-9_]/.test(ch) }
                    while (start > 0 && isWord(plainText.charAt(start - 1))) --start
                    while (end < plainText.length && isWord(plainText.charAt(end))) ++end
                    if (start === end && end < plainText.length) ++end
                    return { start: start, end: end }
                }

                function applySelection() {
                    var range = root.selectionForRow(index, plainText.length)
                    // cursorPosition 会折叠已有选区；只在没有选中文字时显示竖线光标。
                    if (root.caretRow === index && range.start === range.end) {
                        logText.cursorPosition = Math.max(0, Math.min(plainText.length, root.caretColumn))
                    }
                    logText.select(range.start, range.end)
                }

                onSelectionSignatureChanged: applySelection()
                onPlainTextChanged: applySelection()
                ListView.onReused: applySelection()
                Component.onCompleted: applySelection()

                Rectangle {
                    anchors.fill: parent
                    color: index === root.activeSearchRow ? DesignSystem.accent10 : "transparent"
                    border.width: index === root.activeSearchRow ? 1 : 0
                    border.color: DesignSystem.accent
                }

                TextEdit {
                    id: logText
                    objectName: "serialLogLine"
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.leftMargin: 8; anchors.rightMargin: 8
                    height: rowDelegate.logHeight
                    text: rowDelegate.renderedHtml
                    color: model.color
                    font.family: DesignSystem.fontMono; font.pixelSize: root.logPixels
                    readOnly: true
                    selectByMouse: false
                    activeFocusOnPress: false
                    wrapMode: TextEdit.Wrap
                    renderType: Text.NativeRendering
                    textFormat: TextEdit.RichText
                    selectionColor: DesignSystem.accent
                    selectedTextColor: DesignSystem.textInverse
                    cursorVisible: root.caretRow === index && root.selStartRow === root.selEndRow && root.selStartColumn === root.selEndColumn
                }
                Loader {
                    id:note
                    y:rowDelegate.logHeight
                    // Keep the annotation on the log's text column when it fits.
                    // Reclaim the timestamp gutter before stacking labels and values.
                    readonly property real fieldWidth: Math.max(280, 22+Math.max(12,root.logPixels-1)*17)
                    x:8 + (rowDelegate.width-rowDelegate.timestampWidth >= fieldWidth ? rowDelegate.timestampWidth : 0)
                    width:Math.max(1,rowDelegate.width-x-14)
                    active: !!rowDelegate.annotation && !!rowDelegate.annotation.title
                    sourceComponent: BluetoothAnnotation {
                        objectName:"bluetoothAnnotation"
                        frame:rowDelegate.annotation || ({})
                        pixels:Math.max(12,root.logPixels-1)
                    }
                }
            }

            // 鼠标选择处理 (覆盖在 ListView 上，阻止 Flickable 拦截拖动)
            MouseArea {
                id: selectionArea
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled:true
                cursorShape: containsMouse && !root.selecting && locationAt({x:mouseX,y:mouseY}).note
                             ? Qt.PointingHandCursor : Qt.IBeamCursor
                preventStealing: true
                propagateComposedEvents: false
                focus: true

                function locationAt(mouse) {
                    var idx = logList.indexAt(mouse.x, mouse.y + logList.contentY)
                    if (idx < 0 || idx >= logList.count) return { row: -1, column: 0 }
                    var item = logList.itemAtIndex(idx)
                    if (!item) return { row: idx, column: 0 }
                    var local = item.mapFromItem(selectionArea, mouse.x, mouse.y)
                    return { row: idx, column: item.characterAt(local.x, local.y), note: local.y>=item.logHeight }
                }

                onPressed: function(mouse) {
                    root.activateRequested()
                    forceActiveFocus()
                    var location = locationAt(mouse)
                    if(mouse.button===Qt.RightButton) {
                        logMenu.showAt(mapToItem(logMenu.parent,mouse.x,mouse.y))
                        return
                    }
                    if (location.row < 0) return
                    if(location.note) {
                        logList.model.toggleTraceRow(location.row)
                        return
                    }
                    if (root.hci) root.showFrame(location.row)
                    root.activeSearchRow = -1
                    root.selecting = true
                    if (!(mouse.modifiers & Qt.ShiftModifier) || root.selStartRow < 0) {
                        root.selStartRow = location.row
                        root.selStartColumn = location.column
                    }
                    root.selEndRow = location.row
                    root.selEndColumn = location.column
                    root.caretRow = location.row
                    root.caretColumn = location.column
                }
                onPositionChanged: function(mouse) {
                    if (!root.selecting) return
                    var location = locationAt(mouse)
                    if (location.row < 0) return
                    root.selEndRow = location.row
                    root.selEndColumn = location.column
                    root.caretRow = location.row
                    root.caretColumn = location.column
                }
                onReleased: {
                    root.selecting = false
                }
                onCanceled:root.selecting=false
                onDoubleClicked: function(mouse) {
                    var location = locationAt(mouse)
                    if(mouse.button!==Qt.LeftButton || location.note) return
                    var item = location.row >= 0 ? logList.itemAtIndex(location.row) : null
                    if (!item) return
                    root.activeSearchRow = -1
                    var range = item.wordRangeAt(location.column)
                    root.selStartRow = location.row; root.selStartColumn = range.start
                    root.selEndRow = location.row; root.selEndColumn = range.end
                    root.caretRow = location.row; root.caretColumn = range.end
                }
                onWheel: function(wheel) {
                    if (!(wheel.modifiers & Qt.ControlModifier)) {
                        root.wheelTravel=0
                        wheel.accepted=false
                        return
                    }
                    wheel.accepted=true
                    if (!root.activePane) return
                    root.wheelTravel+=wheel.angleDelta.y || wheel.pixelDelta.y*3
                    const n=Math.trunc(root.wheelTravel/120)
                    if (n) {
                        root.zoomBy(n)
                        root.wheelTravel-=n*120
                    }
                }

                Keys.onPressed: function(event) {
                    if (event.modifiers & Qt.ControlModifier) {
                        if (event.key === Qt.Key_C) { root.copySelection(); event.accepted = true; return }
                        if (event.key === Qt.Key_A) { root.selectAllLogs(); event.accepted = true; return }
                    }
                    if (event.key === Qt.Key_Escape) { root.clearSelection(); event.accepted = true; return }
                    if (root.caretRow < 0 || !logList.model) return
                    var row = root.caretRow
                    var column = root.caretColumn
                    if (event.key === Qt.Key_Left) column = Math.max(0, column - 1)
                    else if (event.key === Qt.Key_Right) column = Math.min(logList.model.getText(row).length, column + 1)
                    else if (event.key === Qt.Key_Up) row = Math.max(0, row - 1)
                    else if (event.key === Qt.Key_Down) row = Math.min(logList.count - 1, row + 1)
                    else return
                    column = Math.min(column, logList.model.getText(row).length)
                    if (!(event.modifiers & Qt.ShiftModifier)) {
                        root.selStartRow = row; root.selStartColumn = column
                    }
                    root.selEndRow = row; root.selEndColumn = column
                    root.caretRow = row; root.caretColumn = column
                    logList.positionViewAtIndex(row, ListView.Contain)
                    event.accepted = true
                }
            }

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AlwaysOn
                contentItem: Rectangle {
                    implicitWidth: 6; radius: 3
                    color: DesignSystem.border; opacity: 0.8
                }
            }

            // 空状态
            Rectangle {
                anchors.fill: parent; color: DesignSystem.bgPrimary
                visible: logList.count === 0
                ColumnLayout {
                    anchors.centerIn: parent; spacing: DesignSystem.spaceSm
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.tabPage && root.tabPage.waitingBytes ? "等待分包 · "+root.tabPage.waitingBytes+" B"
                            : root.tabPage && root.tabPage.connected ? (root.hci ? "等待 H4 数据…" : "等待数据...") : "会话未连接"
                        color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: 13
                    }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.tabPage && root.tabPage.connected
                            ? "串口已打开，等待接收数据"
                            : "请通过连接向导创建串口会话"
                        color: DesignSystem.textSecondary
                        font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeSm
                        opacity: 0.5
                    }
                }
            }
        }

        // ─────────────────────────────────────────────
        HciInspector { id:inspector; available:root.height; visible:root.hci && !root.floatDetails && !!packet.title }
        // 发送面板 (h=80, 多行输入)
        // ─────────────────────────────────────────────
        Rectangle {
            id: composer
            Layout.fillWidth: true
            Layout.preferredHeight: root.shortPane ? 66 : DesignSystem.sendPanelHeight + 26
            color: DesignSystem.paneChrome

            Rectangle {
                anchors.top: parent.top; width: parent.width; height: 1
                color: DesignSystem.border
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: root.shortPane ? 3 : DesignSystem.spaceSm
                spacing: 4

                RowLayout {
                    Layout.fillWidth:true
                    spacing:root.width<270 ? 2 : 5
                    SendCombo {
                        model: ["文本", "HEX"]
                        Accessible.name: "发送格式"
                        currentIndex: root.sendHexMode ? 1 : 0
                        onActivated: function(index) { root.sendHexMode = index === 1 }
                    }
                    SendCombo {
                        id: appendCombo
                        objectName: "serialLineEnding"
                        model: Endings.choices
                        textRole: "label"
                        valueRole: "code"
                        readonly property bool narrow: root.width < 310
                        Layout.preferredWidth: narrow ? (root.width < 270 ? 58 : 65) : 124
                        popup.width: Math.max(132, appendCombo.width)
                        displayText: narrow ? (currentValue === "NONE" ? "∅" : currentValue || "") : currentText
                        Accessible.name: "文本发送换行符"
                        visible: !root.sendHexMode
                    }
                    CommandButton {
                        Layout.preferredWidth:42
                        objectName: "serialCommandButton"
                        Layout.preferredHeight: 25
                        text: "命令"
                        enabled: !!(root.tabPage && root.tabPage.portName)
                        onClicked: {
                            root.activateRequested()
                            root.commandsRequested(composer)
                        }
                    }
                    CommandButton {
                        objectName:"serialTimed"
                        Layout.preferredWidth:42; Layout.preferredHeight:25
                        text:root.tabPage && root.tabPage.sending ? "停止":"定时"
                        destructive:!!root.tabPage && root.tabPage.sending
                        enabled:!!root.tabPage && root.tabPage.connected
                        onClicked: {
                            root.activateRequested()
                            if (root.tabPage.sending) root.tabPage.stopTimed()
                            else tools.show("定时发送", sendInput.text,root.sendHexMode,appendCombo.currentValue)
                        }
                    }
                    Item {Layout.fillWidth:true}
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: DesignSystem.spaceSm

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: DesignSystem.radiusMd
                        color: DesignSystem.bgTertiary
                        border.width: 1
                        border.color: sendInput.activeFocus ? DesignSystem.accent : DesignSystem.border

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 4
                            clip: true
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            TextArea {
                                id: sendInput
                                objectName: "serialSendInput"
                                width: parent ? parent.width : 0
                                placeholderText: root.sendHexMode ? "输入 HEX" : "输入要发送的数据"
                                placeholderTextColor: DesignSystem.textSecondary
                                color: DesignSystem.textPrimary
                                font.family: DesignSystem.fontMono
                                font.pixelSize: DesignSystem.fontSizeLg
                                wrapMode: TextEdit.WrapAnywhere
                                selectByMouse: true
                                background: null
                                onActiveFocusChanged: if (activeFocus) root.activateRequested()
                                Keys.onPressed: function(event) {
                                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                        && (event.modifiers & Qt.ControlModifier)) {
                                        root.sendData()
                                        event.accepted = true
                                    }
                                }
                            }
                        }
                    }
                    Button {
                        text: "发送"
                        enabled: !!(root.tabPage && root.tabPage.connected)
                        onClicked: root.sendData()
                        ToolTip.visible: hovered
                        ToolTip.text: "发送到本栏串口 (Ctrl+Enter)"
                        palette.buttonText: enabled ? DesignSystem.actionText : DesignSystem.textSecondary
                        background: Rectangle {
                            radius: DesignSystem.radiusSm
                            color: parent.enabled ? (parent.hovered ? DesignSystem.accentMuted : DesignSystem.actionFill)
                                                  : DesignSystem.bgTertiary
                            border.color: parent.activeFocus ? DesignSystem.accent : DesignSystem.border
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: counters.implicitHeight + 10
            color: DesignSystem.paneChrome
            Rectangle { width: parent.width; height: 1; color: DesignSystem.border }
            Flow {
                id: counters
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: root.shortPane ? 3 : 7
                Row {
                    visible: !root.shortPane
                    Repeater {
                        model:["−",root.logPixels+"px","+"]
                        delegate:CommandButton {
                            required property int index
                            required property string modelData
                            text:modelData; width:index===1?42:20; height:20
                            leftPadding:1; rightPadding:1
                            selected:index===1 && !!root.tabPage && !!root.tabPage.zoom
                            ToolTip.visible:hovered
                            ToolTip.text:index===1?"恢复全局字号 (Ctrl+0)":"临时缩放当前串口"
                            onClicked:{root.activateRequested();root.zoomBy(index-1)}
                        }
                    }
                }
                CounterLabel {
                    visible:!!root.tabPage && !!root.tabPage.waitingBytes && !root.shortPane
                    text:root.tabPage ? "待分包 "+root.tabPage.waitingBytes+" B" : ""
                }
                CounterLabel {
                    visible:!!root.tabPage && (!!root.tabPage.sentCount || !!root.tabPage.sendError)
                    color:DesignSystem.accent
                    text:root.tabPage ? root.tabPage.sendError || "定时 "+root.tabPage.sentCount+" 次" : ""
                }
                CounterLabel { visible: !root.shortPane || !root.tabPage || !root.tabPage.sentCount; text: root.tabPage ? root.tabPage.serialConfigText : "" }
                CounterLabel { objectName: "serialRxCount"; text: "RX " + (root.tabPage ? root.tabPage.rxBytes : 0); color: DesignSystem.info }
                CounterLabel { objectName: "serialTxCount"; text: "TX " + (root.tabPage ? root.tabPage.txBytes : 0); color: DesignSystem.warning }
                CounterLabel {
                    id: runningTime
                    objectName: "serialUptime"
                    property int tick: 0
                    text: {
                        void tick
                        return "运行 " + (root.tabPage && root.tabPage.connected ? root.tabPage.uptimeText() : "--:--:--")
                    }
                    Timer {
                        interval: 1000
                        repeat: true
                        running: !!(root.visible && root.tabPage && root.tabPage.connected)
                        triggeredOnStart: true
                        onTriggered: runningTime.tick++
                    }
                }
            }
        }
    }

    // ═══════════════════════════════════════════════
    // 导出文件对话框
    // ═══════════════════════════════════════════════
    FileDialog {
        id: exportDialog
        title: "导出日志"
        defaultSuffix: "json"
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DesktopLocation)
        onAccepted: {
            var path = currentFile.toString().replace("file:///", "")
            console.log("[SerialTab] export path:", path)
            // 读取设置中保存的导出格式
            var settings = appCore.loadSettings()
            var format = settings.exportFormat || "json"
            var ok
            if (format === "text") {
                ok = root.tabPage.exportLogsText(path)
            } else {
                ok = root.tabPage.exportLogs(path)
            }
            console.log("[SerialTab] export result:", ok, "format:", format)
            if (ok) {
                toastMsg.text = "已导出: " + path
                toastMsg.color = DesignSystem.success
            } else {
                toastMsg.text = "导出失败: " + path
                toastMsg.color = DesignSystem.error
            }
            toastMsg.show()
        }
    }

    // 导出成功提示
    Rectangle {
        id: toastMsg
        property string text: ""
        property bool visible_: false
        function show() {
            visible_ = true
            toastTimer.restart()
        }
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 90
        width: toastText.implicitWidth + 32
        height: 36
        radius: DesignSystem.radiusMd
        color: DesignSystem.success
        opacity: visible_ ? 1.0 : 0.0
        visible: visible_
        z: 100

        Behavior on opacity { NumberAnimation { duration: 200 } }

        Text {
            id: toastText
            anchors.centerIn: parent
            text: toastMsg.text
            color: DesignSystem.textInverse
            font.family: DesignSystem.fontBody; font.pixelSize: DesignSystem.fontSizeMd
            elide: Text.ElideRight
            maximumLineCount: 1
        }

        Timer {
            id: toastTimer
            interval: 3000
            onTriggered: toastMsg.visible_ = false
        }
    }

    // ═══════════════════════════════════════════════
    // 方法
    // ═══════════════════════════════════════════════
    function sendData() {
        if (!root.tabPage || !root.tabPage.connected) return
        var text = sendInput.text
        if (text.length === 0) return
        root.activateRequested()
        const ending = appendCombo.currentValue
        const bytes = root.sendHexMode ? root.tabPage.sendHex(text)
                                       : root.tabPage.sendText(text, ending)
        if (bytes > 0) sendInput.clear()
    }

    function fillCommand(command) {
        root.sendHexMode = command.format === "hex"
        if (!root.sendHexMode) {
            const ending = appendCombo.indexOfValue(command.ending)
            appendCombo.currentIndex = Math.max(0, ending)
        }
        sendInput.text = command.payload
        sendInput.forceActiveFocus()
        sendInput.cursorPosition = sendInput.length
    }

    function sendCommand(command) {
        if (!root.tabPage || !root.tabPage.connected) return 0
        root.activateRequested()
        const name = command.name || ""
        return command.format === "hex"
                ? root.tabPage.sendHex(command.payload, "GUI", name)
                : root.tabPage.sendText(command.payload, command.ending, "GUI", name)
    }

    // ═══════════════════════════════════════════════
    // 内联组件
    // ═══════════════════════════════════════════════

    component CounterLabel: Text {
        color: DesignSystem.textSecondary
        font.family: DesignSystem.fontMono
        font.pixelSize: DesignSystem.fontSizeSm
    }

    Component {
        id:extraTools
        Row {
            spacing:3
            CommandButton {
                objectName: "hciTraceButton"
                visible: !root.hci
                text:root.width<270 ? "HCI" : "HCI 解析"
                height:26
                selected:root.tracing
                Accessible.name:"HCI 解析"
                ToolTip.visible:hovered
                ToolTip.text:"解析当前栏已有和新增的蓝牙日志，保留原文"
                onClicked:{root.setTrace(!root.tracing);moreTools.close()}
            }
            CommandButton {
                text: root.hci ? "H4 分帧" : root.tabPage ? ["分包","空闲","定长","分隔符"][root.tabPage.splitMode] : "分包"
                height:26
                enabled: !root.hci
                selected:!!root.tabPage && root.tabPage.splitMode!==0 && !root.hci
                onClicked: {root.activateRequested(); tools.show("分包显示")}
            }
            CommandButton {
                text:"信号"; height:26
                enabled:!!root.tabPage && root.tabPage.connected
                onClicked: {root.activateRequested(); tools.show("控制信号")}
            }
        }
    }
    component SendCombo: ComboBox {
        id: combo
        Layout.preferredWidth: root.width<270 ? 58 : 65
        Layout.preferredHeight: 25
        palette.text: DesignSystem.textPrimary
        palette.buttonText: DesignSystem.textPrimary
        palette.base: DesignSystem.paneChrome
        background: Rectangle {
            color: DesignSystem.bgTertiary
            radius: DesignSystem.radiusSm
            border.color: combo.activeFocus ? DesignSystem.accent : DesignSystem.border
        }
    }

    /// 工具栏切换按钮
    component ToggleBtn: Rectangle {
        property string text: ""
        property bool checked: false
        property string tooltip: ""
        property bool warnColor: false
        signal clicked()

        width: label.implicitWidth + 16; height: 26; radius: DesignSystem.radiusSm
        color: checked ? DesignSystem.accent15 : (btnHover.containsMouse ? DesignSystem.bgTertiary : "transparent")
        border.width: checked ? 1 : 0
        border.color: checked ? DesignSystem.accent : "transparent"
        Behavior on color { ColorAnimation { duration: DesignSystem.animNormal } }

        Text {
            id: label; anchors.centerIn: parent; text: parent.text
            color: parent.checked
                ? (parent.warnColor ? DesignSystem.warning : DesignSystem.accentHover)
                : DesignSystem.textSecondary
            font.family: DesignSystem.fontMono; font.pixelSize: DesignSystem.fontSizeSm; font.bold: true
        }
        MouseArea {
            id: btnHover; anchors.fill: parent; hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                console.log("[ToggleBtn] mouse clicked, text=", text)
                parent.clicked()
            }
        }
        ToolTip {
            visible: btnHover.containsMouse && tooltip
            text: tooltip; delay: 500
        }
    }

    /// 工具栏操作按钮
    component ToolBtn: Rectangle {
        property string text: ""; property string tooltip: ""
        property bool dangerColor: false
        signal clicked()

        width: 30; height: 26; radius: DesignSystem.radiusSm
        color: btnHover.containsMouse
            ? (dangerColor ? DesignSystem.error15 : DesignSystem.bgTertiary) : "transparent"
        Behavior on color { ColorAnimation { duration: DesignSystem.animNormal } }

        Text {
            anchors.centerIn: parent; text: parent.text
            color: parent.dangerColor
                ? (btnHover.containsMouse ? DesignSystem.error : DesignSystem.textSecondary)
                : DesignSystem.textSecondary
            font.family: DesignSystem.fontMono; font.pixelSize: DesignSystem.fontSizeMd; font.bold: true
        }
        MouseArea {
            id: btnHover; anchors.fill: parent; hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                console.log("[ToolBtn] mouse clicked, text=", text)
                parent.clicked()
            }
        }
        ToolTip {
            visible: btnHover.containsMouse && tooltip
            text: tooltip; delay: 500
        }
    }
}
