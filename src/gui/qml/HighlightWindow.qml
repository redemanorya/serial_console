import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Window {
    id: root
    width: 620
    height: 360
    minimumWidth: 560
    minimumHeight: 320
    title: "日志颜色标记"
    color: DesignSystem.bgSecondary
    flags: Qt.Tool
    modality: Qt.NonModal

    property var markPalette: [
        { color: "#0D1117", background: "#56D4DD" },
        { color: "#0D1117", background: "#E3B341" },
        { color: "#FFFFFF", background: "#F85149" },
        { color: "#FFFFFF", background: "#8957E5" },
        { color: "#FFFFFF", background: "#238636" }
    ]
    signal rulesChanged(var rules)

    ListModel { id: rulesModel }

    function defaults() {
        var values = []
        for (var i = 0; i < 5; ++i) {
            values.push({ enabled: true, name: "标记格式 " + (i + 1), pattern: "",
                          color: markPalette[i].color, background: markPalette[i].background,
                          regularExpression: false, caseSensitive: false, wholeWord: false })
        }
        return values
    }

    function setRules(values) {
        rulesModel.clear()
        var source = values && values.length === 5 ? values : defaults()
        for (var i = 0; i < source.length; ++i) {
            rulesModel.append({ ruleEnabled: source[i].enabled,
                                name: source[i].name,
                                pattern: source[i].pattern,
                                foreground: source[i].color,
                                background: source[i].background,
                                regularExpression: source[i].regularExpression,
                                caseSensitive: source[i].caseSensitive,
                                wholeWord: source[i].wholeWord })
        }
        publish()
    }

    function exportedRules() {
        var values = []
        for (var i = 0; i < rulesModel.count; ++i) {
            var item = rulesModel.get(i)
            values.push({ enabled: item.ruleEnabled, name: item.name, pattern: item.pattern,
                          color: item.foreground, background: item.background,
                          regularExpression: item.regularExpression,
                          caseSensitive: item.caseSensitive, wholeWord: item.wholeWord })
        }
        return values
    }

    function publish() { rulesChanged(exportedRules()) }

    function setPattern(slot, text) {
        if (slot < 0 || slot >= rulesModel.count) return
        if (text && text.length > 0) rulesModel.setProperty(slot, "pattern", text)
        showAndActivate()
        publish()
    }

    function showAndActivate() {
        show()
        raise()
        requestActivate()
    }

    Component.onCompleted: setRules(defaults())

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        Label {
            text: "匹配字段将按规则着色；F5–F9 可把当前选中文本写入对应格式。"
            color: DesignSystem.textSecondary
            Layout.fillWidth: true
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: DesignSystem.border }

        Repeater {
            model: rulesModel
            delegate: RowLayout {
                required property int index
                id: ruleRow
                required property bool ruleEnabled
                required property string name
                required property string pattern
                required property string foreground
                required property string background
                required property bool regularExpression
                Layout.fillWidth: true
                spacing: 8

                CheckBox {
                    checked: ruleRow.ruleEnabled
                    onToggled: { rulesModel.setProperty(ruleRow.index, "ruleEnabled", checked); root.publish() }
                }
                Rectangle {
                    width: 24; height: 24; radius: 3
                    color: ruleRow.background
                    Label { anchors.centerIn: parent; text: ruleRow.index + 1; color: ruleRow.foreground; font.bold: true }
                }
                Label { text: ruleRow.name; color: DesignSystem.textPrimary; Layout.preferredWidth: 84 }
                TextField {
                    Layout.fillWidth: true
                    text: ruleRow.pattern
                    placeholderText: "输入关键词"
                    placeholderTextColor: DesignSystem.textSecondary
                    color: DesignSystem.textPrimary
                    selectByMouse: true
                    font.family: DesignSystem.fontMono
                    onEditingFinished: {
                        rulesModel.setProperty(ruleRow.index, "pattern", text)
                        root.publish()
                    }
                    background: Rectangle {
                        color: DesignSystem.bgTertiary
                        border.color: parent.activeFocus ? DesignSystem.accent : DesignSystem.border
                        border.width: 1; radius: DesignSystem.radiusSm
                    }
                }
                CheckBox {
                    text: "正则"
                    palette.windowText: DesignSystem.textPrimary
                    checked: ruleRow.regularExpression
                    onToggled: {
                        rulesModel.setProperty(ruleRow.index, "regularExpression", checked)
                        root.publish()
                    }
                }
                Label { text: "F" + (ruleRow.index + 5); color: DesignSystem.textSecondary; font.family: DesignSystem.fontMono }
            }
        }

        Item { Layout.fillHeight: true }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                text: "清除全部"
                onClicked: {
                    for (var i = 0; i < rulesModel.count; ++i)
                        rulesModel.setProperty(i, "pattern", "")
                    root.publish()
                }
            }
            Button { text: "关闭"; onClicked: root.hide() }
        }
    }
}
