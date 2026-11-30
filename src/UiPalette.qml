import QtQuick

// 设置界面统一使用同一组浅色、深色语义颜色。
QtObject {
    property bool dark: false
    readonly property color background: dark ? "#151D2B" : "#F5F7FA"
    readonly property color sidebar: dark ? "#111925" : "#EEF2F5"
    readonly property color surface: dark ? "#202B3B" : "#FFFFFF"
    readonly property color field: dark ? "#192332" : "#F8FAFC"
    readonly property color border: dark ? "#354256" : "#DEE5EC"
    readonly property color text: dark ? "#EBF1F8" : "#233246"
    readonly property color muted: dark ? "#A0AEC2" : "#66758A"
    readonly property color accent: dark ? "#A4E3D1" : "#167C67"
    readonly property color accentText: dark ? "#18362F" : "#FFFFFF"
    readonly property color selected: dark ? "#293F42" : "#E0F0EA"
    readonly property color track: dark ? "#3C495D" : "#E9EEF4"
    readonly property color danger: dark ? "#FFA69E" : "#A13C39"
    readonly property color warning: dark ? "#E4C58E" : "#856029"
}
