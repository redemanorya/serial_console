import QtQuick
import QtQuick.Controls
import EmberDesign 1.0

Item {
    id: root

    property int paneCount: 0
    readonly property bool twoRows: paneCount > 4 && paneCount % 2 === 0
    readonly property int upperCount: twoRows ? paneCount / 2 : paneCount
    readonly property int handleSize: 8
    signal slotsChanged()

    function paneAt(index) {
        return index < upperCount ? upperRow.paneAt(index) : lowerRow.paneAt(index - upperCount)
    }

    function reveal(index) {
        if (index < 0 || index >= paneCount) return
        if (index < upperCount)
            upperRow.reveal(index)
        else
            lowerRow.reveal(index - upperCount)
    }

    onTwoRowsChanged: {
        if (twoRows)
            upperRow.SplitView.preferredHeight = Math.floor((height - handleSize) / 2)
    }

    SplitView {
        anchors.fill: parent
        orientation: Qt.Vertical

        handle: Divider { horizontal: true; implicitHeight: root.handleSize }

        SerialRow {
            id: upperRow
            objectName: "serialUpperRow"
            count: root.upperCount
            SplitView.minimumHeight: root.twoRows ? Math.min(215, Math.max(0, (root.height - root.handleSize) / 2)) : 0
            onSlotsChanged: root.slotsChanged()
        }

        SerialRow {
            id: lowerRow
            objectName: "serialLowerRow"
            visible: root.twoRows
            count: root.paneCount - root.upperCount
            SplitView.fillHeight: true
            SplitView.minimumHeight: upperRow.SplitView.minimumHeight
            onSlotsChanged: root.slotsChanged()
        }
    }

    component SerialRow: Item {
        id: row
        property int count: 0
        readonly property int minimumPaneWidth: 232
        readonly property int requiredWidth: count * minimumPaneWidth + Math.max(0, count - 1) * root.handleSize
        readonly property bool overflowing: requiredWidth > width || (count > 1 && requiredWidth === width)
        // 横向滚动时需保留可分配的宽度，否则每栏都卡在最小宽度，分隔线无法拖动。
        readonly property real scrollWidth: overflowing ? requiredWidth + 32 * count : Math.max(requiredWidth, width)
        readonly property int balancedWidth: Math.floor((panes.width - Math.max(0, count - 1) * root.handleSize) / Math.max(1, count))
        signal slotsChanged()

        function paneAt(index) { return slots.itemAt(index) }

        function reveal(index) {
            const pane = paneAt(index)
            if (!pane || !overflowing) return
            if (pane.x < viewport.contentX)
                viewport.contentX = pane.x
            else if (pane.x + pane.width > viewport.contentX + viewport.width)
                viewport.contentX = Math.min(pane.x, pane.x + pane.width - viewport.width)
        }

        function balancePanes() {
            for (let index = 0; index < slots.count; ++index) {
                const pane = paneAt(index)
                if (pane)
                    pane.SplitView.preferredWidth = Qt.binding(() => row.balancedWidth)
            }
            viewport.contentX = Math.max(0, Math.min(viewport.contentX, viewport.contentWidth - viewport.width))
        }

        onCountChanged: Qt.callLater(balancePanes)
        onOverflowingChanged: {
            if (!overflowing) viewport.contentX = 0
        }

        Flickable {
            id: viewport
            objectName: row.objectName + "Viewport"
            anchors.fill: parent
            anchors.bottomMargin: horizontalBar.height
            contentWidth: panes.width
            contentHeight: height
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ScrollBar.horizontal: horizontalBar

            SplitView {
                id: panes
                orientation: Qt.Horizontal
                width: row.scrollWidth
                height: viewport.height

                handle: Divider { implicitWidth: root.handleSize }

                Repeater {
                    id: slots
                    model: row.count
                    onItemAdded: row.slotsChanged()
                    onItemRemoved: row.slotsChanged()

                    delegate: Item {
                        objectName: "serialPaneSlot"
                        SplitView.minimumWidth: row.minimumPaneWidth
                        SplitView.preferredWidth: row.balancedWidth
                    }
                }
            }
        }

        ScrollBar {
            id: horizontalBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: row.overflowing ? 9 : 0
            policy: row.overflowing ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            contentItem: Rectangle {
                radius: 3
                color: horizontalBar.pressed || horizontalBar.hovered ? DesignSystem.accent : DesignSystem.border
            }
            background: Rectangle { color: DesignSystem.bgSecondary }
        }
    }

    component Divider: Item {
        id: divider
        property bool horizontal: false
        readonly property bool highlighted: SplitHandle.hovered || SplitHandle.pressed
        objectName: horizontal ? "serialRowDivider" : "serialPaneDivider"

        Rectangle {
            anchors.centerIn: parent
            width: divider.horizontal ? parent.width : 1
            height: divider.horizontal ? 1 : parent.height
            color: divider.highlighted ? DesignSystem.accent : DesignSystem.border
        }
        Rectangle {
            anchors.centerIn: parent
            width: divider.horizontal ? 25 : 3
            height: divider.horizontal ? 3 : 25
            radius: 1.5
            color: divider.highlighted ? DesignSystem.accent : DesignSystem.textSecondary
        }
        HoverHandler { cursorShape: divider.horizontal ? Qt.SplitVCursor : Qt.SplitHCursor }
    }
}
