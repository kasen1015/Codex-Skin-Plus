import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: heading
    property string number
    property string title
    UiPalette { id: colors; dark: heading.ApplicationWindow.window ? heading.ApplicationWindow.window.darkMode : false }
    spacing: 12
    Rectangle {
        implicitWidth: 26; implicitHeight: 26; radius: 8; color: colors.selected
        Text { anchors.centerIn: parent; text: heading.number; color: colors.accent; font.pixelSize: 14; font.weight: Font.DemiBold }
    }
    Text { text: heading.title; color: colors.text; font.pixelSize: 17; font.weight: Font.DemiBold }
}
