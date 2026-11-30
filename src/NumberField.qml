import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: field
    property string label
    property string fieldKey
    property int minimum: 0
    property int maximum: 100
    property int currentValue: 0
    property string unit: "px"
    property string inputName
    property bool sliderVisible: false
    signal edited(int number)
    UiPalette { id: colors; dark: field.ApplicationWindow.window ? field.ApplicationWindow.window.darkMode : false }
    spacing: 6
    RowLayout {
        Layout.fillWidth: true; spacing: 6
        Text { text: field.label; color: colors.muted; font.pixelSize: 13; Layout.fillWidth: true }
        SpinBox {
            id: spin
            objectName: field.inputName
            from: field.minimum; to: field.maximum; value: field.currentValue
            editable: true; live: true
            implicitWidth: 100; implicitHeight: 34
            font.pixelSize: 13
            Accessible.name: field.label
            onValueModified: field.edited(value)
            background: Rectangle {
                radius: 8; color: spin.enabled ? colors.field : colors.track
                border.width: spin.activeFocus ? 2 : 1
                border.color: spin.activeFocus ? colors.accent : colors.border
            }
            contentItem: TextInput {
                text: spin.displayText; font: spin.font; color: colors.text; selectionColor: colors.selected
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                readOnly: !spin.editable; validator: spin.validator
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                // 即时保存有效键入，避免切页或拖动滑条时丢掉尚未回车的数字。
                onTextEdited: { if (acceptableInput) field.edited(Number.fromLocaleString(spin.locale, text)) }
            }
            up.indicator: Rectangle {
                x: spin.mirrored ? 0 : spin.width - width
                width: 25; height: spin.height; radius: 8
                color: spin.up.pressed || spin.up.hovered ? colors.selected : "transparent"
                Text { anchors.centerIn: parent; text: "+"; font.pixelSize: 17; color: colors.muted }
            }
            down.indicator: Rectangle {
                x: spin.mirrored ? spin.width - width : 0
                width: 25; height: spin.height; radius: 8
                color: spin.down.pressed || spin.down.hovered ? colors.selected : "transparent"
                Text { anchors.centerIn: parent; text: "−"; font.pixelSize: 17; color: colors.muted }
            }
        }
        Text { text: field.unit; font.pixelSize: 12; color: colors.muted; Layout.preferredWidth: field.unit === "" ? 0 : 18 }
    }
    Slider {
        id: slider
        visible: field.sliderVisible
        Layout.fillWidth: true; implicitHeight: 20
        from: field.minimum; to: field.maximum; stepSize: 1; value: field.currentValue
        Accessible.name: field.label + "滑条"
        onMoved: field.edited(Math.round(value))
        background: Rectangle {
            x: slider.leftPadding; y: slider.topPadding + slider.availableHeight / 2 - height / 2
            width: slider.availableWidth; height: 4; radius: 2; color: colors.track
            Rectangle { width: slider.visualPosition * parent.width; height: parent.height; radius: 2; color: colors.accent }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            implicitWidth: 13; implicitHeight: 13; radius: 7; color: colors.surface
            border.width: 2; border.color: colors.accent
        }
    }
}
