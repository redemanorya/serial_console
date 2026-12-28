import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EmberDesign 1.0

// Keep the original colour in Settings until the user confirms this dialog.
ResizablePopup {
    id: picker
    objectName: "settingsColorPicker"
    parent: Overlay.overlay
    defaultWidth: 390
    defaultHeight: 448
    minimumWidth: 350
    minimumHeight: 350
    property var sampler
    property color draft: "white"
    property color sample: draft
    property real hue: 0
    property bool valid: true
    property string error: ""
    readonly property bool picking: !!sampler && sampler.active
    readonly property color displayColor: picking ? sample : draft
    signal accepted(color value)

    function choose(initial) {
        format.currentIndex = 0
        hue = 0
        setColor(initial)
        open()
    }

    function setColor(value) {
        draft = value
        if (draft.hslHue >= 0) hue = draft.hslHue
        syncInputs()
    }

    function syncInputs() {
        valid = true
        error = ""
        hex.text = draft.toString().toUpperCase()
        if (format.currentIndex === 1) {
            first.text = Math.round(draft.r * 255)
            second.text = Math.round(draft.g * 255)
            third.text = Math.round(draft.b * 255)
        } else {
            const hsv = format.currentIndex === 2
            first.text = Math.round(hue * 360)
            second.text = Math.round((hsv ? draft.hsvSaturation : draft.hslSaturation) * 100)
            third.text = Math.round((hsv ? draft.hsvValue : draft.hslLightness) * 100)
        }
    }

    function editChannels() {
        const rgb = format.currentIndex === 1
        const values = [first.text, second.text, third.text]
        valid = values.every((s, i) => /^[0-9]{1,3}$/.test(s)
                             && Number(s) <= (rgb ? 255 : i === 0 ? 360 : 100))
        if (!valid) return
        if (rgb) {
            draft = Qt.rgba(first.text / 255, second.text / 255, third.text / 255, 1)
            if (draft.hslHue >= 0) hue = draft.hslHue
        } else {
            hue = first.text / 360
            draft = format.currentIndex === 2
                    ? Qt.hsva(hue, second.text / 100, third.text / 100, 1)
                    : Qt.hsla(hue, second.text / 100, third.text / 100, 1)
        }
    }

    function dismiss() {
        if (picking) sampler.cancel()
        else close()
    }

    onAboutToHide: if (sampler) sampler.cancel()
    Connections {
        target: picker.sampler || null
        function onPreview(value) { picker.sample = value }
        function onPicked(value) { if (picker.visible) picker.setColor(value) }
        function onFailed(message) { picker.error = message }
    }
    component Input: TextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 30
        color: DesignSystem.textPrimary
        selectByMouse: true
        font.pixelSize: 13
        background: Rectangle {
            radius: 4
            color: DesignSystem.bgPrimary
            border.color: !picker.valid ? DesignSystem.error :
                          parent.activeFocus ? DesignSystem.accent : DesignSystem.border
        }
    }
    component Channel: Input {
        property string unit
        maximumLength: 3
        inputMethodHints: Qt.ImhDigitsOnly
        leftPadding: 20
        Text {
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            text: parent.unit
            color: DesignSystem.textSecondary
        }
        onTextEdited: picker.editChannels()
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: picker.error ? DesignSystem.error : DesignSystem.textSecondary
                text: picker.picking ? (picker.sampler.tracking ? "左键取色，右键或 Esc 取消" : "正在读取颜色…")
                                     : picker.error || "点击或拖动色板选择颜色"
            }
            CommandButton {
                objectName: "screenPick"
                text: "屏幕取色"
                selected: picker.picking
                enabled: !picker.picking
                onClicked: {
                    picker.error = ""
                    picker.sample = picker.draft
                    // Start after the button's own pointer grab is released.
                    Qt.callLater(function() {
                        if (picker.visible) picker.sampler.start(picker.parent.Window.window)
                    })
                }
            }
        }

        Rectangle {
            id: plane
            objectName: "colorPlane"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 72
            // HSL: lightness runs left to right and saturation top to bottom.
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.hsla(picker.hue, 1, 0.5, 1) }
                GradientStop { position: 1; color: "#808080" }
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "black" }
                    GradientStop { position: 0.5; color: "transparent" }
                    GradientStop { position: 1; color: "white" }
                }
            }
            Rectangle {
                width: 14; height: 14; radius: 7
                x: plane.width * picker.draft.hslLightness - width / 2
                y: plane.height * (1 - picker.draft.hslSaturation) - height / 2
                color: "transparent"; border.color: "black"
                Rectangle {
                    anchors.fill: parent; anchors.margins: 1
                    radius: 6; color: "transparent"; border.width: 2; border.color: "white"
                }
            }
            MouseArea {
                anchors.fill: parent
                function selectAt(mouse) {
                    const light = Math.max(0, Math.min(1, mouse.x / width))
                    const sat = Math.max(0, Math.min(1, 1 - mouse.y / height))
                    picker.draft = Qt.hsla(picker.hue, sat, light, 1)
                    picker.syncInputs()
                }
                onPressed: mouse => selectAt(mouse)
                onPositionChanged: mouse => { if (pressed) selectAt(mouse) }
            }
        }
        Slider {
            id: wheel
            Layout.fillWidth: true
            Accessible.name: "色相"
            value: picker.hue
            onMoved: {
                picker.hue = value
                picker.draft = Qt.hsla(value, picker.draft.hslSaturation, picker.draft.hslLightness, 1)
                picker.syncInputs()
            }
            background: Rectangle {
                x: wheel.leftPadding + wheel.handle.width / 2
                y: (wheel.height - height) / 2
                width: wheel.availableWidth - wheel.handle.width
                implicitHeight: 12; radius: 6
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ff0000" }
                    GradientStop { position: 1/6; color: "#ffff00" }
                    GradientStop { position: 2/6; color: "#00ff00" }
                    GradientStop { position: 3/6; color: "#00ffff" }
                    GradientStop { position: 4/6; color: "#0000ff" }
                    GradientStop { position: 5/6; color: "#ff00ff" }
                    GradientStop { position: 1; color: "#ff0000" }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            ComboBox {
                id: format
                objectName: "colorFormat"
                Layout.preferredWidth: 76
                Layout.preferredHeight: 30
                model: ["Hex", "RGB", "HSV", "HSL"]
                onActivated: picker.syncInputs()
            }
            Input {
                id: hex
                objectName: "colorHex"
                visible: format.currentIndex === 0
                maximumLength: 7
                onTextEdited: {
                    picker.error = ""
                    picker.valid = /^#?[0-9a-fA-F]{6}$/.test(text)
                    if (!picker.valid) return
                    picker.draft = text.startsWith("#") ? text : "#" + text
                    if (picker.draft.hslHue >= 0) picker.hue = picker.draft.hslHue
                }
            }
            Channel { id: first; visible: !hex.visible; unit: format.currentIndex === 1 ? "R" : "H" }
            Channel { id: second; visible: !hex.visible; unit: format.currentIndex === 1 ? "G" : "S" }
            Channel { id: third; visible: !hex.visible; unit: ["","B","V","L"][format.currentIndex] }
        }
        RowLayout {
            Layout.fillWidth: true
            Rectangle {
                implicitWidth: 36; implicitHeight: 24; radius: 4
                color: picker.displayColor; border.color: DesignSystem.border
            }
            Text {
                Layout.fillWidth: true
                color: picker.valid ? DesignSystem.textPrimary : DesignSystem.error
                text: picker.valid ? picker.displayColor.toString().toUpperCase() : "数值无效"
            }
            CommandButton { text: "取消"; onClicked: picker.dismiss() }
            CommandButton {
                objectName: "confirmColor"
                text: "确定"; primary: true
                enabled: picker.valid && !picker.picking
                onClicked: { picker.accepted(picker.draft); picker.close() }
            }
        }
    }
}
