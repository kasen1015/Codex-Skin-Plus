import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: field
    property string label
    property color selectedColor: "#FFFFFF"
    signal choose()
    UiPalette { id: colors; dark: field.ApplicationWindow.window ? field.ApplicationWindow.window.darkMode : false }
    spacing: 3
    Text { text: field.label; font.pixelSize: 12; color: colors.muted }
    Button {
        id: button
        Layout.fillWidth: true; implicitHeight: 28
        focusPolicy: Qt.StrongFocus
        Accessible.name: field.label + "，选择颜色"
        onClicked: field.choose()
        background: Rectangle {
            radius: 7; color: button.hovered ? colors.selected : colors.field
            border.width: button.activeFocus ? 2 : 1
            border.color: button.activeFocus ? colors.accent : colors.border
        }
        contentItem: RowLayout {
            spacing: 8
            Rectangle { implicitWidth: 17; implicitHeight: 17; radius: 4; color: field.selectedColor; border.color: "#708B99A0" }
            Text { text: field.selectedColor.toString().toUpperCase(); color: colors.text; font.family: "Consolas"; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
            UiIcon { implicitWidth: 14; implicitHeight: 14; name: "down"; ink: colors.muted }
        }
        leftPadding: 9; rightPadding: 9
    }
}
