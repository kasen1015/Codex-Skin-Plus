import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool primary: false
    property bool danger: false
    property bool quiet: false
    property bool dropdown: false
    property string glyph: ""
    property string hint: ""
    UiPalette { id: colors; dark: control.ApplicationWindow.window ? control.ApplicationWindow.window.darkMode : false }
    implicitHeight: 40
    implicitWidth: glyph !== "" && text === "" ? 40 : Math.max(82, label.implicitWidth + (dropdown ? 50 : 30))
    padding: 12
    focusPolicy: Qt.StrongFocus
    Accessible.name: hint !== "" ? hint : text
    ToolTip.visible: hovered && hint !== ""
    ToolTip.text: hint
    ToolTip.delay: 500
    contentItem: Item {
        implicitWidth: label.implicitWidth
        Text {
            id: label
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: control.dropdown ? -8 : 0
            visible: control.glyph === ""
            text: control.text; font: control.font
            color: !control.enabled ? colors.muted : control.primary ? colors.accentText : control.danger ? colors.danger : colors.text
        }
        UiIcon {
            visible: control.dropdown
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14; name: "down"; ink: colors.muted
        }
        UiIcon {
            anchors.centerIn: parent
            visible: control.glyph !== ""
            name: control.glyph
            ink: control.primary ? colors.accentText : control.danger ? colors.danger : colors.muted
        }
    }
    background: Rectangle {
        radius: 10
        color: !control.enabled ? colors.track : control.primary ? (control.down ? Qt.darker(colors.accent, 1.15) : control.hovered ? Qt.lighter(colors.accent, 1.08) : colors.accent)
            : control.down || control.hovered ? colors.selected : control.quiet ? "transparent" : colors.surface
        // 轻量按钮仅为键盘导航显示中性边框，鼠标点击后不留下绿色焦点框。
        border.width: control.quiet ? (control.visualFocus ? 1 : 0) : control.activeFocus ? 2 : control.primary ? 0 : 1
        border.color: control.quiet ? colors.muted : control.activeFocus ? colors.accent : colors.border
    }
}
