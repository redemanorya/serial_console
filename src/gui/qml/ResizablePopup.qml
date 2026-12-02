import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

Popup {
    id: root

    default property alias dialogData: body.data
    property string title
    property int defaultWidth: 480
    property int defaultHeight: 440
    property int minimumWidth: 420
    property int minimumHeight: 320

    readonly property real viewportWidth: parent ? parent.width : defaultWidth
    readonly property real viewportHeight: parent ? parent.height : defaultHeight
    property rect requestedGeometry: Qt.rect(-1, -1, defaultWidth, defaultHeight)
    property rect pressGeometry
    property point pressPosition

    width: Math.min(requestedGeometry.width, viewportWidth)
    height: Math.min(requestedGeometry.height, viewportHeight)
    x: requestedGeometry.x < 0 ? Math.round((viewportWidth - width) / 2)
                               : Math.min(requestedGeometry.x, viewportWidth - width)
    y: requestedGeometry.y < 0 ? Math.round((viewportHeight - height) / 2)
                               : Math.min(requestedGeometry.y, viewportHeight - height)
    padding: 6
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape

    function recordPress(area, mouse) {
        pressGeometry = Qt.rect(x, y, width, height)
        pressPosition = area.mapToItem(root.parent, mouse.x, mouse.y)
    }

    function adjustGeometry(area, mouse, horizontal, vertical) {
        const point = area.mapToItem(root.parent, mouse.x, mouse.y)
        const dx = point.x - pressPosition.x
        const dy = point.y - pressPosition.y
        let left = pressGeometry.x
        let top = pressGeometry.y
        let right = left + pressGeometry.width
        let bottom = top + pressGeometry.height

        if (horizontal === 0 && vertical === 0) {
            left = Math.max(0, Math.min(left + dx, viewportWidth - pressGeometry.width))
            top = Math.max(0, Math.min(top + dy, viewportHeight - pressGeometry.height))
            requestedGeometry = Qt.rect(left, top, pressGeometry.width, pressGeometry.height)
            return
        }

        const minWidth = Math.min(minimumWidth, viewportWidth)
        const minHeight = Math.min(minimumHeight, viewportHeight)
        if (horizontal < 0)
            left = Math.max(0, Math.min(left + dx, right - minWidth))
        else if (horizontal > 0)
            right = Math.max(left + minWidth, Math.min(right + dx, viewportWidth))

        if (vertical < 0)
            top = Math.max(0, Math.min(top + dy, bottom - minHeight))
        else if (vertical > 0)
            bottom = Math.max(top + minHeight, Math.min(bottom + dy, viewportHeight))

        requestedGeometry = Qt.rect(left, top, right - left, bottom - top)
    }

    background: Rectangle {
        color: DesignSystem.bgSecondary
        radius: DesignSystem.radiusLg
        border.width: 1
        border.color: DesignSystem.border
    }

    contentItem: Item {
        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: 42
                Layout.leftMargin: DesignSystem.spaceSm
                Layout.rightMargin: DesignSystem.spaceSm
                spacing: DesignSystem.spaceSm

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Text {
                        anchors.fill: parent
                        text: root.title
                        color: DesignSystem.textPrimary
                        font.family: DesignSystem.fontHead
                        font.pixelSize: DesignSystem.fontSize2xl
                        font.weight: DesignSystem.fontWeightMedium
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: titleGrip
                        objectName: root.objectName + "TitleGrip"
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        onPressed: (mouse) => root.recordPress(titleGrip, mouse)
                        onPositionChanged: (mouse) => {
                            if (pressed)
                                root.adjustGeometry(titleGrip, mouse, 0, 0)
                        }
                    }
                }

                Button {
                    id: closeButton
                    objectName: root.objectName + "Close"
                    Accessible.name: "关闭"
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    padding: 0
                    hoverEnabled: true
                    onClicked: root.close()

                    contentItem: Text {
                        text: DesignSystem.iconClose
                        color: closeButton.hovered ? DesignSystem.textPrimary : DesignSystem.textSecondary
                        font.pixelSize: DesignSystem.fontSizeLg
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    background: Rectangle {
                        color: closeButton.hovered || closeButton.visualFocus ? DesignSystem.bgTertiary : "transparent"
                        radius: DesignSystem.radiusSm
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: DesignSystem.border
            }

            Item {
                id: body
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }

        Item {
            id: frame
            anchors.fill: parent
            anchors.margins: -root.padding
            readonly property int edgeSize: root.padding
            readonly property int cornerSize: root.padding * 2

            Repeater {
                model: [
                    { h: -1, v: -1, cursor: Qt.SizeFDiagCursor },
                    { h: 0, v: -1, cursor: Qt.SizeVerCursor },
                    { h: 1, v: -1, cursor: Qt.SizeBDiagCursor },
                    { h: -1, v: 0, cursor: Qt.SizeHorCursor },
                    { h: 1, v: 0, cursor: Qt.SizeHorCursor },
                    { h: -1, v: 1, cursor: Qt.SizeBDiagCursor },
                    { h: 0, v: 1, cursor: Qt.SizeVerCursor },
                    { h: 1, v: 1, cursor: Qt.SizeFDiagCursor }
                ]

                delegate: MouseArea {
                    id: resizeGrip
                    required property var modelData
                    readonly property int horizontal: modelData.h
                    readonly property int vertical: modelData.v
                    x: horizontal < 0 ? 0 : (horizontal > 0 ? frame.width - width : frame.cornerSize)
                    y: vertical < 0 ? 0 : (vertical > 0 ? frame.height - height : frame.cornerSize)
                    width: horizontal === 0 ? Math.max(0, frame.width - 2 * frame.cornerSize)
                                           : (vertical === 0 ? frame.edgeSize : frame.cornerSize)
                    height: vertical === 0 ? Math.max(0, frame.height - 2 * frame.cornerSize)
                                           : (horizontal === 0 ? frame.edgeSize : frame.cornerSize)
                    hoverEnabled: true
                    cursorShape: modelData.cursor
                    onPressed: (mouse) => root.recordPress(resizeGrip, mouse)
                    onPositionChanged: (mouse) => {
                        if (pressed)
                            root.adjustGeometry(resizeGrip, mouse, horizontal, vertical)
                    }
                }
            }
        }
    }
}
