import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Window {
    id: root
    width: 540
    height: 174
    minimumWidth: 500
    minimumHeight: 174
    maximumHeight: 174
    title: "查找串口日志"
    color: DesignSystem.bgSecondary
    flags: Qt.Tool
    modality: Qt.NonModal

    property var views: []
    property var matches: []
    property int currentMatch: -1
    signal matchActivated(var view, int row, int start, int length)

    onViewsChanged: if (visible) refresh(false)

    Shortcut { sequence: "F3"; onActivated: root.next() }
    Shortcut { sequence: "Shift+F3"; onActivated: root.previous() }

    function showAndActivate(initialText) {
        if (initialText && initialText.length > 0)
            query.text = initialText
        show()
        raise()
        requestActivate()
        query.forceActiveFocus()
        query.selectAll()
        refresh()
    }

    function refresh(activate) {
        const old = matches[currentMatch]
        const found = []
        let oldIndex = -1
        if (query.text.length > 0) {
            for (const view of views) {
                if (!view || !view.tabPage) continue
                const hits = view.tabPage.logModel.findMatches(query.text, caseBox.checked,
                                                              regexBox.checked, wholeBox.checked)
                for (const hit of hits) {
                    if (old && old.view === view && old.row === hit.row && old.start === hit.start)
                        oldIndex = found.length
                    found.push({ view: view, row: hit.row, start: hit.start, length: hit.length })
                }
            }
        }
        matches = found
        currentMatch = found.length ? (oldIndex >= 0 && activate === false ? oldIndex : 0) : -1
        if (currentMatch >= 0 && activate !== false) activateCurrent()
    }

    function activateCurrent() {
        if (currentMatch < 0 || currentMatch >= matches.length) return
        var match = matches[currentMatch]
        if (match.view && match.view.tabPage)
            matchActivated(match.view, match.row, match.start, match.length)
    }

    function next() {
        const hadMatch = currentMatch >= 0
        refresh(false)
        if (matches.length === 0) return
        if (hadMatch) currentMatch = (currentMatch + 1) % matches.length
        activateCurrent()
    }

    function previous() {
        refresh(false)
        if (matches.length === 0) return
        currentMatch = (currentMatch - 1 + matches.length) % matches.length
        activateCurrent()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label { text: "查找"; color: DesignSystem.textPrimary }
            TextField {
                id: query
                objectName: "workspaceSearchQuery"
                Layout.fillWidth: true
                color: DesignSystem.textPrimary
                selectByMouse: true
                font.family: DesignSystem.fontMono
                placeholderText: "搜索所有显示的串口"
                placeholderTextColor: DesignSystem.textSecondary
                onTextEdited: refreshTimer.restart()
                onAccepted: root.next()
                background: Rectangle {
                    color: DesignSystem.bgTertiary
                    border.color: query.activeFocus ? DesignSystem.accent : DesignSystem.border
                    border.width: 1
                    radius: DesignSystem.radiusSm
                }
            }
            Label {
                Layout.preferredWidth: 70
                horizontalAlignment: Text.AlignRight
                text: matches.length === 0 ? "0 / 0" : (currentMatch + 1) + " / " + matches.length
                color: DesignSystem.textSecondary
                font.family: DesignSystem.fontMono
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            CheckBox {
                id: caseBox
                text: "区分大小写"
                palette.windowText: DesignSystem.textPrimary
                onToggled: root.refresh()
            }
            CheckBox {
                id: wholeBox
                text: "全字匹配"
                palette.windowText: DesignSystem.textPrimary
                onToggled: root.refresh()
            }
            CheckBox {
                id: regexBox
                text: "正则表达式"
                palette.windowText: DesignSystem.textPrimary
                onToggled: root.refresh()
            }
            Item { Layout.fillWidth: true }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: {
                    const match = matches[currentMatch]
                    return match && match.view && match.view.tabPage ? match.view.tabPage.portName : ""
                }
                color: DesignSystem.accent
            }
            Item { Layout.fillWidth: true }
            Button { text: "上一个"; enabled: matches.length > 0; onClicked: root.previous() }
            Button { text: "下一个"; enabled: matches.length > 0; onClicked: root.next() }
            Button { text: "关闭"; onClicked: root.hide() }
        }
    }

    Timer { id: refreshTimer; interval: 150; repeat: false; onTriggered: root.refresh() }
}
