import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0
import "LineEndings.js" as Endings

ResizablePopup {
    id: root
    parent: Overlay.overlay
    required property var page
    property string action
    property bool hex
    property string ending
    property string payload
    property int payloadBytes: 0
    property var pins: ({})
    readonly property bool timerMode: action==="定时发送"
    readonly property bool modemMode: action==="控制信号"
    title: action+" · "+(page ? page.portName : "")
    defaultWidth: 440
    defaultHeight: 340
    minimumWidth: 380
    minimumHeight: 304
    function show(kind, text="", binary=false, suffix="NONE") {
        if (!page) return
        action=kind
        payload=text
        hex=binary
        ending=binary || suffix==="∅" ? "NONE" : suffix
        payloadBytes=page.payloadSize(payload,hex,ending)
        error.text=""
        if (modemMode) {
            pins=page.modem("",false)
            dtr.checked=!!pins.dtr
            rts.checked=!!pins.rts
            error.text=pins.error || ""
        } else if (!timerMode) {
            split.currentIndex=page.splitMode
            param.text=page.splitArg
        }
        open()
    }
    function apply() {
        if (!page) {close(); return}
        if (timerMode) {
            if (!period.valid || (!continuous.checked && !times.valid) ||
                !page.startTimed(payload,hex,ending,Number(period.text),continuous.checked?0:Number(times.text))) {
                error.text=page.sendError || "检查连接、间隔、次数和数据格式，最多 65536 B"
                return
            }
        } else if (modemMode) {
            for (let key of ["DTR","RTS"]) {
                const want=key==="DTR" ? dtr.checked : rts.checked
                if ((key==="RTS" && pins.managed) || pins[key.toLowerCase()]===want) continue
                pins=page.modem(key,want)
                if (pins.error) {error.text=pins.error; return}
            }
        } else if (!page.setSplit(split.currentIndex,param.text)) {
            error.text="请输入 1–65536 的整数或 1–64 字节的 HEX 分隔符"
            return
        }
        close()
    }
    component Caption: Text {color: DesignSystem.textSecondary; font.pixelSize: 13}
    component Field: TextField {
        Layout.fillWidth: true
        Layout.preferredHeight: 32
        color: DesignSystem.textPrimary
        placeholderTextColor: DesignSystem.textSecondary
        background: Rectangle {radius: 5; color: DesignSystem.bgPrimary; border.color: DesignSystem.border}
        property int lower: 1
        property int upper: 99999
        readonly property bool valid: /^[0-9]+$/.test(text) && Number(text)>=lower && Number(text)<=upper
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 12; spacing: 8
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.timerMode
            Caption {text: (root.hex ? "HEX" : "文本 · "+Endings.label(root.ending))+"   /   "+root.payloadBytes+" B"}
            Text {
                Layout.fillWidth: true; maximumLineCount: 2; wrapMode: Text.WrapAnywhere; elide: Text.ElideRight
                text: root.payload || "请先在发送栏填写内容"; textFormat: Text.PlainText
                font.family: DesignSystem.fontMono; color: DesignSystem.textPrimary
            }
            RowLayout {
                Caption {text:"发送间隔"; Layout.preferredWidth: 76}
                Field {id: period; text: "1000"; lower:20; upper:3600000}
                Caption {text:"ms"}
            }
            RowLayout {
                Caption {text:"发送次数"; Layout.preferredWidth: 76}
                Field {id: times; objectName: "timedCount"; text: "5"; enabled: !continuous.checked}
                SerialCheckBox {id: continuous; objectName: "timedContinuous"; text:"连续"}
            }
            Caption {text:"立即发送首条，最小间隔 20 ms。断开时自动停止。"}
        }
        ColumnLayout {
            visible: root.modemMode
            SerialCheckBox {id:dtr; text:"DTR　数据终端就绪"}
            SerialCheckBox {id:rts; text:root.pins.managed ? "RTS　硬件流控管理" : "RTS　请求发送"; enabled: !root.pins.managed}
            Caption {text:"切换信号可能触发目标板复位，仅本次连接有效。"}
        }
        ColumnLayout {
            Layout.fillWidth:true; visible: !root.timerMode && !root.modemMode
            Caption {text:"分包方式"}
            ComboBox {
                id:split; Layout.fillWidth:true
                palette.buttonText: DesignSystem.textPrimary
                palette.text: DesignSystem.textPrimary; palette.base: DesignSystem.bgTertiary
                background: Rectangle {color: DesignSystem.bgTertiary; radius:4}
                model:["默认","空闲间隔","固定长度","分隔符"]
                onActivated:i=>param.text=["","20","16","0D 0A"][i]
            }
            RowLayout {
                visible: split.currentIndex>0
                Caption {text:["","空闲阈值 (ms)","每包字节数","分隔符 (HEX)"][split.currentIndex]}
                Field {id:param}
            }
            Caption {text:"仅调整接收显示边界，分隔符保留在包尾。"}
        }
        Item {Layout.fillHeight:true}
        Text {id:error; visible:!!text; Layout.fillWidth:true; color:DesignSystem.error; wrapMode: Text.WrapAnywhere}
        RowLayout {
            Item {Layout.fillWidth:true}
            CommandButton {text:"取消"; onClicked:root.close()}
            CommandButton {
                enabled:!!root.page && ((!root.timerMode && !root.modemMode) ||
                    (root.page.connected && (!root.timerMode || !!root.payload)))
                primary:true; text:root.timerMode ? "开始发送" : "应用"
                onClicked:root.apply()
            }
        }
    }
}
