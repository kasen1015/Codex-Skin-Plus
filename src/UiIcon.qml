import QtQuick

// 图标仅在名称、颜色或尺寸变化时重绘，不产生持续刷新。
Canvas {
    id: icon
    property string name: "theme"
    property color ink: "#66758A"
    implicitWidth: 20; implicitHeight: 20
    Accessible.ignored: true
    onNameChanged: requestPaint()
    onInkChanged: requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.reset(); c.scale(width / 20, height / 20)
        c.strokeStyle = ink; c.fillStyle = ink; c.lineWidth = 1.5
        c.lineCap = "round"; c.lineJoin = "round"
        c.beginPath()
        if (name === "theme") {
            c.roundedRect(2, 6, 13, 12, 2, 2)
            c.moveTo(6, 2); c.lineTo(18, 2); c.lineTo(18, 14)
        } else if (name === "pet") {
            c.moveTo(3, 9); c.lineTo(3, 3); c.lineTo(8, 6); c.lineTo(12, 6)
            c.lineTo(17, 3); c.lineTo(17, 12); c.lineTo(14, 17); c.lineTo(6, 17); c.closePath()
            c.moveTo(7, 10); c.lineTo(7, 12); c.moveTo(13, 10); c.lineTo(13, 12)
        } else if (name === "collapse" || name === "expand") {
            c.roundedRect(2, 3, 16, 14, 2, 2)
            c.moveTo(7, 3); c.lineTo(7, 17)
            const a = name === "collapse" ? 14 : 11
            const b = name === "collapse" ? 11 : 14
            c.moveTo(a, 7); c.lineTo(b, 10); c.lineTo(a, 13)
        } else if (name === "refresh") {
            c.arc(10, 10, 7, 0.5, 5.5)
            c.moveTo(17, 2); c.lineTo(17, 8); c.lineTo(11, 8)
        } else if (name === "more") {
            for (let x = 4; x <= 16; x += 6) { c.moveTo(x + 1, 10); c.arc(x, 10, 1, 0, Math.PI * 2) }
        } else if (name === "check") {
            c.moveTo(4, 10); c.lineTo(8, 14); c.lineTo(16, 6)
        } else if (name === "close") {
            c.moveTo(5, 5); c.lineTo(15, 15); c.moveTo(15, 5); c.lineTo(5, 15)
        } else if (name === "minimize") {
            c.moveTo(4, 10); c.lineTo(16, 10)
        } else if (name === "maximize") {
            c.rect(4, 4, 12, 12)
        } else if (name === "down") {
            c.moveTo(5, 8); c.lineTo(10, 13); c.lineTo(15, 8)
        }
        c.stroke()
    }
}
