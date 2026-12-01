import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

ApplicationWindow {
    id: root
    width: 1280; height: 860
    minimumWidth: 740; minimumHeight: 590
    visible: true
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Codex-Skin-Plus"
    color: colors.background
    font.family: "Microsoft YaHei UI"; font.pixelSize: 13
    property bool allowClose: false
    readonly property url repositoryUrl: "https://github.com/kasen1015/Codex-Skin-Plus"
    property int currentPage: 0
    property alias sidebarCollapsed: preferences.sidebarCollapsed
    property alias darkMode: preferences.darkMode
    property alias colors: colors
    UiPalette { id: colors; dark: root.darkMode }
    Settings {
        id: preferences
        location: bridge.uiSettingsPath
        property bool sidebarCollapsed: false
        property bool darkMode: false
    }
    palette.window: colors.surface
    palette.windowText: colors.text
    palette.base: colors.field
    palette.text: colors.text
    palette.button: colors.surface
    palette.buttonText: colors.text
    palette.highlight: colors.accent
    palette.highlightedText: colors.accentText
    palette.mid: colors.border
    palette.light: colors.border
    palette.dark: colors.border

    // 在关闭或主动检查时落盘，展开状态不属于任何主题或气泡方案。
    function saveUiPreferences() {
        // Settings 的属性自动保存有延迟，显式写入保证立即关闭也不会丢失偏好。
        preferences.setValue("sidebarCollapsed", root.sidebarCollapsed)
        preferences.setValue("darkMode", root.darkMode)
        preferences.sync()
    }
    function commitInput() { root.contentItem.forceActiveFocus() }
    function toggleMaximized() { if (visibility === Window.Maximized) showNormal(); else showMaximized() }
    onClosing: function(close) {
        saveUiPreferences()
        if (!allowClose) {
            close.accepted = false
            commitInput()
            bridge.requestClose()
        }
    }
    Connections {
        target: bridge
        function onReadyToClose() { root.allowClose = true; Qt.callLater(function() { root.close() }) }
        function onCloseSaveFailed() { closeDialog.open() }
    }
    header: Rectangle {
        height: 62; color: colors.surface
        MouseArea {
            anchors.fill: parent
            onPressed: root.startSystemMove()
            onDoubleClicked: root.toggleMaximized()
        }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 20; anchors.rightMargin: 8
            spacing: 10
            Image { source: "qrc:/branding/app-icon.png"; sourceSize.width: 72; sourceSize.height: 72; Layout.preferredWidth: 36; Layout.preferredHeight: 36 }
            Text { text: "Codex-Skin-Plus"; font.pixelSize: root.width < 920 ? 16 : 19; font.weight: Font.DemiBold; color: colors.text }
            Item { Layout.fillWidth: true }
            Button {
                id: githubLink
                objectName: "githubLink"
                implicitWidth: 88; implicitHeight: 32
                Accessible.name: "打开 GitHub 源码仓库"
                onClicked: Qt.openUrlExternally(root.repositoryUrl)
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                ToolTip.visible: hovered
                ToolTip.text: root.repositoryUrl
                contentItem: Item {
                    opacity: githubLink.down ? 0.75 : 1
                    Row {
                        anchors.centerIn: parent; spacing: 6
                        Image {
                            objectName: "githubLogo"
                            source: root.darkMode ? "qrc:/branding/github-mark-white.svg" : "qrc:/branding/github-mark.svg"
                            sourceSize.width: 32; sourceSize.height: 32
                            width: 16; height: 16
                            anchors.verticalCenter: parent.verticalCenter
                            Accessible.ignored: true
                        }
                        Text {
                            text: "GitHub"; font.pixelSize: 12; font.weight: Font.Medium
                            color: colors.text
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                background: Rectangle {
                    radius: 8; color: githubLink.hovered || githubLink.down ? colors.selected : colors.field
                    border.width: githubLink.visualFocus ? 1 : 0; border.color: colors.accent
                }
            }
            Rectangle {
                objectName: "connectionBadge"
                // 状态点、间距和两侧留白共需 38 像素，取整后留 40 像素避免短状态被误省略。
                Layout.preferredWidth: Math.min(root.width < 920 ? 220 : 480, Math.ceil(connection.implicitWidth) + 40)
                implicitHeight: 30; radius: 15; color: colors.selected
                RowLayout {
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 8
                    Rectangle { implicitWidth: 6; implicitHeight: 6; radius: 3; color: bridge.phase === 4 ? colors.danger : bridge.running ? colors.accent : colors.muted }
                    Text {
                        id: connection
                        Layout.fillWidth: true
                        text: bridge.connectionStatus; elide: Text.ElideRight
                        color: bridge.phase === 4 ? colors.danger : colors.accent; font.pixelSize: 12
                        ToolTip.visible: connectionMouse.containsMouse
                        ToolTip.text: text
                        MouseArea { id: connectionMouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                    }
                }
            }
            ActionButton {
                glyph: "refresh"; quiet: true
                hint: bridge.phase === 1 ? "正在连接" : bridge.running ? "重新连接 Codex" : "连接 Codex"
                enabled: !bridge.closing && !bridge.restoring && bridge.phase !== 1
                onClicked: { root.commitInput(); bridge.connectCodex() }
            }
            Rectangle { implicitWidth: 1; implicitHeight: 22; color: colors.border }
            ActionButton { glyph: "minimize"; quiet: true; hint: "最小化"; onClicked: root.showMinimized() }
            ActionButton { glyph: "maximize"; quiet: true; hint: root.visibility === Window.Maximized ? "还原窗口" : "最大化"; onClicked: root.toggleMaximized() }
            ActionButton { glyph: "close"; quiet: true; hint: "关闭设置窗口"; onClicked: root.close() }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: colors.border }
    }
    RowLayout {
        anchors.fill: parent; spacing: 0
        Rectangle {
            id: sidebar
            objectName: "sidebar"
            Layout.preferredWidth: root.sidebarCollapsed ? 64 : 192
            Layout.minimumWidth: Layout.preferredWidth; Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true; color: colors.sidebar
            ColumnLayout {
                anchors.fill: parent; anchors.margins: root.sidebarCollapsed ? 10 : 16
                anchors.topMargin: 24; anchors.bottomMargin: 16; spacing: 10
                Repeater {
                    model: ["Codex 主题", "桌宠气泡"]
                    delegate: Button {
                        id: nav
                        required property string modelData
                        required property int index
                        Layout.fillWidth: true; implicitHeight: 44
                        focusPolicy: Qt.StrongFocus
                        Accessible.name: modelData
                        Accessible.checkable: true
                        Accessible.checked: root.currentPage === index
                        ToolTip.visible: hovered && root.sidebarCollapsed
                        ToolTip.text: modelData; ToolTip.delay: 400
                        onClicked: { root.commitInput(); bridge.clearNotice(); root.currentPage = index }
                        contentItem: RowLayout {
                            spacing: 12
                            UiIcon { Layout.alignment: Qt.AlignVCenter; name: nav.index === 0 ? "theme" : "pet"; ink: root.currentPage === nav.index ? colors.accent : colors.muted }
                            Text {
                                visible: !root.sidebarCollapsed
                                Layout.fillWidth: true; text: nav.modelData; elide: Text.ElideRight
                                color: root.currentPage === nav.index ? colors.accent : colors.muted
                                font.pixelSize: 14; font.weight: root.currentPage === nav.index ? Font.DemiBold : Font.Normal
                            }
                        }
                        leftPadding: root.sidebarCollapsed ? 12 : 16; rightPadding: leftPadding
                        background: Rectangle {
                            radius: 10
                            color: root.currentPage === nav.index ? colors.selected : nav.hovered ? colors.field : "transparent"
                            border.width: nav.activeFocus ? 2 : 0; border.color: colors.accent
                        }
                    }
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: root.sidebarCollapsed ? -10 : 0
                    Layout.rightMargin: root.sidebarCollapsed ? -10 : 0
                    spacing: root.sidebarCollapsed ? 0 : 8
                    ActionButton {
                        id: moreButton
                        Layout.fillWidth: true
                        Layout.minimumWidth: root.sidebarCollapsed ? 32 : 82
                        implicitWidth: root.sidebarCollapsed ? 32 : 82
                        text: root.sidebarCollapsed ? "" : "更多"
                        glyph: root.sidebarCollapsed ? "more" : ""
                        hint: "更多操作"; quiet: true
                        onClicked: moreMenu.popup()
                        Menu {
                            id: moreMenu
                            MenuItem { text: root.darkMode ? "切换浅色外观" : "切换深色外观"; onTriggered: { root.darkMode = !root.darkMode; root.saveUiPreferences() } }
                            MenuItem { objectName: "checkForUpdates"; text: "检查更新…"; onTriggered: { updateDialog.open(); updateBridge.check() } }
                            MenuItem { text: "连接日志"; onTriggered: bridge.openLog() }
                            MenuSeparator { }
                            MenuItem { text: "退出后台…"; enabled: bridge.hostOnline; onTriggered: quitDialog.open() }
                        }
                    }
                    ActionButton {
                        objectName: "sidebarToggle"
                        Layout.preferredWidth: 32; Layout.minimumWidth: 32; Layout.maximumWidth: 32
                        implicitWidth: 32; implicitHeight: 40
                        glyph: root.sidebarCollapsed ? "expand" : "collapse"
                        hint: root.sidebarCollapsed ? "展开菜单" : "收起菜单"
                        quiet: true
                        onClicked: { root.commitInput(); root.sidebarCollapsed = !root.sidebarCollapsed; root.saveUiPreferences() }
                    }
                }
            }
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: colors.border }
        }
        StackLayout {
            objectName: "pageStack"
            Layout.fillWidth: true; Layout.fillHeight: true
            currentIndex: root.currentPage
            ThemePage { shell: root }
            PetPage { shell: root }
        }
    }
    // 保留无边框窗口的八方向缩放，避免改外观后失去原有窗口操作。
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
        delegate: MouseArea {
            required property int modelData
            visible: root.visibility !== Window.Maximized
            z: 100
            x: modelData & Qt.LeftEdge ? 0 : modelData & Qt.RightEdge ? root.width - 6 : 6
            y: modelData & Qt.TopEdge ? -62 : modelData & Qt.BottomEdge ? root.height - 68 : -56
            width: modelData & (Qt.LeftEdge | Qt.RightEdge) ? 6 : root.width - 12
            height: modelData & (Qt.TopEdge | Qt.BottomEdge) ? 6 : root.height - 12
            cursorShape: modelData === Qt.LeftEdge || modelData === Qt.RightEdge ? Qt.SizeHorCursor
                : modelData === Qt.TopEdge || modelData === Qt.BottomEdge ? Qt.SizeVerCursor
                : modelData === (Qt.LeftEdge | Qt.TopEdge) || modelData === (Qt.RightEdge | Qt.BottomEdge) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: root.startSystemResize(modelData)
        }
    }
    Dialog {
        id: updateDialog
        objectName: "updateDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "软件更新"; modal: true
        width: Math.min(440, root.width - 40); padding: 24
        closePolicy: updateBridge.busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        contentItem: ColumnLayout {
            spacing: 18
            GridLayout {
                columns: 2; columnSpacing: 24; rowSpacing: 12
                Text { text: "当前版本"; color: colors.muted }
                Text { text: updateBridge.currentVersion; color: colors.text }
                Text { text: "最新版本"; color: colors.muted }
                Text { text: updateBridge.latestVersion || "—"; color: colors.text }
            }
            Text {
                Layout.fillWidth: true; text: updateBridge.status
                color: updateBridge.error ? colors.danger : colors.text
                wrapMode: Text.Wrap
            }
            ProgressBar {
                Layout.fillWidth: true; visible: updateBridge.busy
                indeterminate: updateBridge.progress < 0; value: updateBridge.progress
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; spacing: 10
                ActionButton {
                    text: updateBridge.busy ? "取消" : "关闭"
                    enabled: !updateBridge.busy || updateBridge.canCancel
                    onClicked: { if (updateBridge.busy) updateBridge.cancel(); else updateDialog.close() }
                }
                ActionButton {
                    text: "重新检查"; visible: !updateBridge.busy && !updateBridge.canUpdate
                    onClicked: updateBridge.check()
                }
                ActionButton {
                    text: "下载并更新"; primary: true
                    visible: updateBridge.canUpdate; enabled: !bridge.closing
                    onClicked: { root.commitInput(); root.saveUiPreferences(); updateBridge.download() }
                }
            }
        }
    }
    Dialog {
        id: closeDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "草稿保存失败"; modal: true; width: 400; padding: 24
        contentItem: ColumnLayout {
            spacing: 18
            Text { Layout.fillWidth: true; text: bridge.notice; wrapMode: Text.Wrap; color: colors.danger }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text: "继续编辑"; onClicked: closeDialog.close() }
                ActionButton { text: "放弃草稿并退出"; danger: true; onClicked: { closeDialog.close(); bridge.requestClose(true) } }
            }
        }
    }
    Dialog {
        id: quitDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "退出后台？"; modal: true; width: 380; padding: 24
        contentItem: RowLayout {
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; onClicked: quitDialog.close() }
            ActionButton { text: "退出后台"; danger: true; onClicked: { quitDialog.close(); root.commitInput(); bridge.quitHost() } }
        }
    }
}
