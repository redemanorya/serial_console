import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Rectangle {
    id: panel
    property var packet: ({})
    property bool expanded: true
    property bool allowCollapse:true
    property int selected: -1
    property int available: 0
    function inspect(value) {
        packet=value
        selected=-1
        rawView.contentY=0
        fieldView.contentY=0
    }
    color: DesignSystem.bgSecondary
    border.color: DesignSystem.border
    Layout.fillWidth: true
    visible: !!packet.title
    Layout.preferredHeight: expanded ? Math.min(210,Math.max(90,available*0.38)) : 32
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 5; spacing: 4
        RowLayout {
            Text {
                Layout.fillWidth:true; text:panel.packet.title || ""
                color: DesignSystem.accent; font.bold:true; elide:Text.ElideRight
            }
            CommandButton {visible:panel.allowCollapse; text:panel.expanded?"收起":"展开"; Layout.preferredHeight:22; onClicked:panel.expanded=!panel.expanded}
        }
        Flickable {
            id: rawView
            visible:panel.expanded; clip:true; Layout.fillWidth:true
            Layout.preferredHeight:Math.min(hex.implicitHeight+2,Math.max(22,panel.height/4))
            contentHeight:hex.implicitHeight
            ScrollBar.vertical:ScrollBar {}
            Text {
                id:hex
                width:parent.width-10; font.family:DesignSystem.fontMono
                color:DesignSystem.textPrimary; textFormat:Text.StyledText; wrapMode:Text.Wrap
                text: {
                    const raw=panel.packet.raw || ""
                    const f=(panel.packet.fields || [])[panel.selected]
                    if (!f) return raw
                    const start=f.offset*3, end=start+f.size*3-1
                    return raw.slice(0,start)+"<b><font color='"+DesignSystem.warning+"'>"+raw.slice(start,end)+"</font></b>"+raw.slice(end)
                }
            }
        }
        ListView {
            id:fieldView; visible:panel.expanded; clip:true
            Layout.fillHeight:true; Layout.fillWidth:true; model:panel.packet.fields || []
            ScrollBar.vertical:ScrollBar {}
            delegate:Rectangle {
                required property var modelData
                required property int index
                width:fieldView.width; height:Math.max(24,info.implicitHeight+6)
                color:index===panel.selected ? DesignSystem.accent15 : "transparent"
                RowLayout {
                    id:info
                    anchors.left:parent.left; anchors.right:parent.right; anchors.verticalCenter:parent.verticalCenter
                    anchors.margins:4
                    Text {text:modelData.label; color:DesignSystem.textSecondary; Layout.preferredWidth:75}
                    Text {
                        visible:panel.width>330; Layout.preferredWidth:Math.min(148,panel.width/4)
                        text:modelData.hex; font.family:DesignSystem.fontMono; elide:Text.ElideRight; color:DesignSystem.accent
                    }
                    Text {text:modelData.value; color:DesignSystem.textPrimary; Layout.fillWidth:true; wrapMode:Text.WrapAnywhere}
                }
                MouseArea {anchors.fill:parent; onClicked:panel.selected=index}
            }
        }
    }
}
