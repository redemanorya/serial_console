import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

ComboBox {
    id: picker
    property string rate: "115200"
    readonly property bool valid: /^[0-9]+$/.test(rate) && Number(rate)>0 && Number(rate)<=2147483647
    Layout.fillWidth: true
    Layout.preferredHeight: 32
    model: Array.from(appCore.rates).concat(["自定义…","管理波特率…"])
    displayText: rate
    font.family: DesignSystem.fontBody
    font.pixelSize: DesignSystem.fontSizeLg
    function syncIndex() {
        currentIndex = model.indexOf(rate)
    }
    Component.onCompleted: syncIndex()
    onRateChanged: syncIndex()
    onModelChanged: Qt.callLater(syncIndex)
    Accessible.name: "波特率"
    palette.text: DesignSystem.textPrimary
    palette.buttonText: DesignSystem.textPrimary
    palette.windowText: DesignSystem.textPrimary
    palette.base: DesignSystem.bgTertiary
    background: Rectangle { radius: 4; color: DesignSystem.bgTertiary; border.color: DesignSystem.border }
    onActivated: index => {
        if (index<count-2) rate=model[index]
        else {
            ratesPopup.custom=index===count-2
            ratesPopup.open()
        }
    }
    ResizablePopup {
        id: ratesPopup
        objectName: picker.objectName + "Rates"
        onClosed: picker.syncIndex()
        parent: Overlay.overlay
        property bool custom
        property var items: []
        title: custom ? "自定义波特率" : "管理波特率"
        defaultHeight: 390
        minimumHeight: 250
        function commit(use) {
            const choice=items[list.currentIndex]
            if (!custom && !appCore.saveRates(items)) { error.text="无法保存列表，请至少保留一项"; return }
            if (custom) picker.rate=String(Number(input.text))
            else if (use && choice) picker.rate=choice
            close()
        }
        onAboutToShow: {
            items=Array.from(appCore.rates)
            list.currentIndex=items.indexOf(picker.rate)
            input.text=custom ? picker.rate : ""
            error.text=""
        }
        onOpened: {input.forceActiveFocus(); input.selectAll()}
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 12
            RowLayout {
                TextField {
                    id: input
                    objectName: picker.objectName + "Input"
                    Layout.fillWidth: true
                    placeholderText: "输入波特率，例如 512000"
                    placeholderTextColor: DesignSystem.textSecondary
                    color: DesignSystem.textPrimary
                    background: Rectangle {radius: 4; color: DesignSystem.bgPrimary; border.color: DesignSystem.border}
                    readonly property bool ok: /^[0-9]+$/.test(text) && Number(text)>0 && Number(text)<=2147483647
                    onAccepted: {if (ok) {if(ratesPopup.custom) ratesPopup.commit(false); else add.clicked()}}
                }
                CommandButton {
                    id: add
                    visible: !ratesPopup.custom; enabled: input.ok; text: "添加"
                    onClicked: {
                        const value=String(Number(input.text))
                        if (!ratesPopup.items.includes(value)) ratesPopup.items=ratesPopup.items.concat([value])
                        list.currentIndex=ratesPopup.items.indexOf(value)
                        list.positionViewAtIndex(list.currentIndex,ListView.Contain)
                        input.clear()
                    }
                }
            }
            ListView {
                id: list
                objectName: picker.objectName + "List"
                Layout.fillWidth: true; Layout.fillHeight: true
                visible: !ratesPopup.custom; clip: true; model: ratesPopup.items
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property int index
                    required property string modelData
                    width: list.width; height: 32
                    contentItem: Text {text: modelData; color: DesignSystem.textPrimary}
                    background: Rectangle {color: list.currentIndex===index ? DesignSystem.accent15 : DesignSystem.bgPrimary}
                    onClicked: list.currentIndex=index
                    onDoubleClicked: {list.currentIndex=index; ratesPopup.commit(true)}
                }
            }
            Item {Layout.fillHeight: true; visible: ratesPopup.custom}
            Text {id: error; visible: !!text; color: DesignSystem.error}
            RowLayout {
                CommandButton {
                    visible: !ratesPopup.custom
                    text: "删除"; enabled: list.currentIndex>=0 && list.count>1
                    onClicked: ratesPopup.items=ratesPopup.items.filter((v,i)=>i!==list.currentIndex)
                }
                CommandButton {
                    visible: !ratesPopup.custom; text: "一键排序"
                    onClicked: {
                        const current=ratesPopup.items[list.currentIndex]
                        ratesPopup.items=ratesPopup.items.slice().sort((a,b)=>Number(a)-Number(b))
                        list.currentIndex=ratesPopup.items.indexOf(current)
                    }
                }
                Item {Layout.fillWidth: true}
                CommandButton {objectName: picker.objectName + "Use"; visible: !ratesPopup.custom; enabled: list.currentIndex>=0; text: "选择并回填"; onClicked: ratesPopup.commit(true)}
                CommandButton {text: ratesPopup.custom ? "取消" : "取消保存"; onClicked: ratesPopup.close()}
                CommandButton {text: ratesPopup.custom ? "确定" : "保存"; enabled: !ratesPopup.custom || input.ok; onClicked: ratesPopup.commit(false)}
            }
        }
    }
}
