import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Item {
    id: page
    readonly property var colors: shell.colors
    readonly property bool narrow: width < 940
    property var shell
    property var currentTheme: themeBridge.current
    property bool hasTheme: themeBridge.selectedId !== ""
    property string colorKey: ""
    property string pendingAction: ""
    property string pendingId: ""
    property url pendingFile
    readonly property var colorFields: [
        { key: "background", name: "主背景" }, { key: "panel", name: "面板背景" },
        { key: "panelAlt", name: "次级面板" }, { key: "accent", name: "主强调色" },
        { key: "accentAlt", name: "次强调色" }, { key: "secondary", name: "辅助色" },
        { key: "highlight", name: "高亮色" }, { key: "text", name: "主要文字" },
        { key: "muted", name: "次要文字" }, { key: "line", name: "分隔线" }
    ]

    function themeColor(key, fallback) {
        return currentTheme.colors && currentTheme.colors[key] ? currentTheme.colors[key] : fallback
    }
    // 位置为裁切对齐百分比；缺少作者焦点时使用居中，零值不能被当作缺省值。
    function imageFocus(key) {
        const value = (currentTheme.art || {})[key]
        return typeof value === "number" ? Math.round(value * 100) : 50
    }
    function commitInput() { shell.commitInput() }
    function requestAction(action, id) {
        commitInput()
        pendingAction = action
        pendingId = id || ""
        if (themeBridge.dirty) switchDialog.open()
        else performAction()
    }
    function performAction() {
        if (pendingAction !== "select" && themeBridge.dirty
                && !themeBridge.selectTheme(themeBridge.selectedId, true)) return
        if (pendingAction === "select") themeBridge.selectTheme(pendingId, true)
        else if (pendingAction === "zip") themeBridge.importZip(pendingFile)
        else if (pendingAction === "existing") themeBridge.importExisting()
        pendingAction = ""
    }
    function openColor(key) {
        commitInput()
        colorKey = key
        picker.selectedColor = themeColor(key, "#FFFFFF")
        picker.open()
    }

    ColumnLayout {
        anchors.fill: parent; spacing: 0
        RowLayout {
            Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28
            Layout.topMargin: 24; Layout.bottomMargin: 24
            Text { text: "Codex 主题"; color: colors.text; font.pixelSize: 26; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            ActionButton {
                objectName: "openThemeFolder"
                text: "主题文件夹"; quiet: true; hint: "打开主题文件夹"
                onClicked: { page.commitInput(); themeBridge.openThemesDirectory() }
            }
            ActionButton {
                objectName: "importThemeButton"
                id: importButton
                text: "导入主题"; dropdown: true
                onClicked: importMenu.popup()
                Menu {
                    id: importMenu
                    y: importButton.height
                    MenuItem { text: "导入 ZIP"; onTriggered: { page.commitInput(); zipDialog.open() } }
                    MenuItem { text: "导入已有主题"; onTriggered: page.requestAction("existing", "") }
                }
            }
        }
        Flickable {
            id: flick
            objectName: "themeFlick"
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; contentWidth: width; contentHeight: form.implicitHeight + 24
            boundsBehavior: Flickable.StopAtBounds; boundsMovement: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 7 }
            ColumnLayout {
                id: form
                x: 28; width: Math.max(1, flick.width - 56); spacing: 16
                RowLayout {
                    Layout.fillWidth: true
                    StepHeading { number: "1"; title: "选择方案" }
                    Item { Layout.fillWidth: true }
                    ActionButton { visible: themeList.contentWidth > themeList.width; text: "‹"; implicitWidth: 32; implicitHeight: 28; hint: "上一组主题"; onClicked: themeList.contentX = Math.max(0, themeList.contentX - themeList.width) }
                    ActionButton { visible: themeList.contentWidth > themeList.width; text: "›"; implicitWidth: 32; implicitHeight: 28; hint: "下一组主题"; onClicked: themeList.contentX = Math.min(Math.max(0, themeList.contentWidth - themeList.width), themeList.contentX + themeList.width) }
                }
                ListView {
                    id: themeList
                    Layout.fillWidth: true; Layout.preferredHeight: 117
                    orientation: ListView.Horizontal; spacing: 12; clip: true
                    boundsBehavior: Flickable.StopAtBounds; boundsMovement: Flickable.StopAtBounds
                    model: themeBridge.themes
                    delegate: Button {
                        id: tile
                        required property var modelData
                        width: Math.max(118, Math.min(176, (themeList.width - 12 * (Math.min(7, themeBridge.themes.length) - 1)) / Math.max(1, Math.min(7, themeBridge.themes.length))))
                        height: 117; padding: 6
                        Accessible.name: modelData.name
                        Accessible.checkable: true; Accessible.checked: modelData.id === themeBridge.selectedId
                        ToolTip.visible: hovered; ToolTip.text: modelData.name; ToolTip.delay: 600
                        onClicked: { if (modelData.id !== themeBridge.selectedId) page.requestAction("select", modelData.id) }
                        background: Rectangle {
                            radius: 12; color: tile.hovered ? colors.field : colors.surface
                            border.width: tile.modelData.id === themeBridge.selectedId || tile.activeFocus ? 2 : 1
                            border.color: tile.modelData.id === themeBridge.selectedId || tile.activeFocus ? colors.accent : colors.border
                        }
                        contentItem: ColumnLayout {
                            spacing: 8
                            Rectangle {
                                Layout.fillWidth: true; Layout.fillHeight: true
                                radius: 8; clip: true; color: colors.track
                                Image { anchors.fill: parent; source: tile.modelData.thumbnail || tile.modelData.imageUrl || ""; sourceSize.width: 352; sourceSize.height: 180; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                                Rectangle {
                                    visible: tile.modelData.id === themeBridge.selectedId
                                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
                                    width: 18; height: 18; radius: 9; color: colors.accent
                                    UiIcon { anchors.centerIn: parent; width: 13; height: 13; name: "check"; ink: colors.accentText }
                                }
                            }
                            Text {
                                Layout.fillWidth: true; Layout.leftMargin: 3; Layout.rightMargin: 3
                                text: tile.modelData.name; elide: Text.ElideRight; font.pixelSize: 12
                                color: tile.modelData.id === themeBridge.selectedId ? colors.accent : colors.text
                                font.weight: tile.modelData.id === themeBridge.selectedId ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                    Text { anchors.centerIn: parent; visible: themeBridge.themes.length === 0; text: "导入主题开始设置"; color: colors.muted }
                }
                StepHeading { visible: page.hasTheme; Layout.topMargin: 12; number: "2"; title: "调整外观" }
                GridLayout {
                    visible: page.hasTheme
                    Layout.fillWidth: true; columns: page.narrow ? 1 : 2; columnSpacing: 20; rowSpacing: 20
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredWidth: page.narrow ? form.width : Math.floor((form.width - 20) * 0.63)
                        implicitHeight: 366; radius: 14; color: colors.surface; border.color: colors.border
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 16; spacing: 14
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "外观预览"; color: colors.text; font.pixelSize: 15; font.weight: Font.DemiBold }
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    id: backgroundButton
                                    text: "背景设置"; dropdown: true; implicitHeight: 34
                                    onClicked: backgroundMenu.popup()
                                    Menu {
                                        id: backgroundMenu
                                        y: backgroundButton.height
                                        MenuItem { text: "更换图片…"; onTriggered: { page.commitInput(); backgroundDialog.open() } }
                                        MenuItem { text: "调整位置…"; onTriggered: { page.commitInput(); imagePositionDialog.open() } }
                                    }
                                }
                            }
                    Rectangle {
                        id: previewStage
                        visible: page.hasTheme
                        Layout.fillWidth: true; Layout.preferredHeight: page.narrow ? 280 : 294; Layout.fillHeight: true
                        radius: 10; clip: true
                        color: page.themeColor("background", "#ECF2ED")
                        Accessible.name: "Codex 主题预览"
                        Image {
                            id: previewImage
                            readonly property real imageRatio: implicitHeight > 0 ? implicitWidth / implicitHeight : 1
                            width: Math.max(parent.width, parent.height * imageRatio)
                            height: width / imageRatio
                            x: (parent.width - width) * page.imageFocus("focusX") / 100
                            y: (parent.height - height) * page.imageFocus("focusY") / 100
                            source: page.currentTheme.imageUrl || ""
                            sourceSize.width: 1280
                            fillMode: Image.Stretch; asynchronous: true
                        }
                        Row {
                            anchors.fill: parent
                            Rectangle {
                                width: previewStage.width * 0.25; height: parent.height
                                color: page.themeColor("panel", "#F0F5F0")
                                opacity: 1 - Number(page.currentTheme.transparency || 0) / 100
                            }
                            Rectangle {
                                width: previewStage.width * 0.75; height: parent.height
                                color: page.themeColor("background", "#ECF2ED")
                                opacity: 1 - Number(page.currentTheme.transparency || 0) / 100
                            }
                        }
                        RowLayout {
                            anchors.fill: parent; anchors.margins: 18; spacing: 20
                            ColumnLayout {
                                Layout.preferredWidth: Math.max(90, previewStage.width * 0.20)
                                Layout.maximumWidth: Math.max(90, previewStage.width * 0.20)
                                Layout.fillHeight: true; spacing: 12
                                Text { text: "Codex"; color: page.themeColor("text", "#183F2D"); font.pixelSize: 18; font.weight: Font.DemiBold }
                                Text { text: "新建对话"; color: page.themeColor("accent", "#21664F"); font.pixelSize: 13 }
                                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.themeColor("line", "#D8E5DC") }
                                Text { text: "最近对话"; color: page.themeColor("muted", "#63796C"); font.pixelSize: 12 }
                                Text { Layout.fillWidth: true; text: "完善外观设置"; elide: Text.ElideRight; color: page.themeColor("text", "#183F2D"); font.pixelSize: 13 }
                                Item { Layout.fillHeight: true }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 14
                                Item { Layout.fillHeight: true }
                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter; text: "今天想做点什么？"; font.pixelSize: previewStage.width < 580 ? 19 : 23; font.weight: Font.DemiBold
                                    color: page.themeColor("text", "#183F2D")
                                }
                                Rectangle {
                                    Layout.fillWidth: true; Layout.preferredHeight: 96
                                    radius: 10; color: page.themeColor("panelAlt", "#FFFFFF")
                                    border.color: page.themeColor("line", "#D8E5DC")
                                    Text { anchors.left: parent.left; anchors.leftMargin: 14; anchors.top: parent.top; anchors.topMargin: 13; text: "一起完成新的想法"; color: page.themeColor("muted", "#63796C"); font.pixelSize: 13 }
                                    Rectangle {
                                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                                        width: 24; height: 24; radius: 7; color: page.themeColor("accent", "#21664F")
                                        Text { anchors.centerIn: parent; text: "↑"; color: page.themeColor("background", "#FFFFFF"); font.pixelSize: 18 }
                                    }
                                }
                                Item { Layout.fillHeight: true }
                            }
                        }
                    }

                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredWidth: page.narrow ? form.width : Math.floor((form.width - 20) * 0.37)
                        implicitHeight: 366; radius: 14; color: colors.surface; border.color: colors.border
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 18; spacing: 8
                            NumberField {
                                Layout.fillWidth: true; sliderVisible: true
                                label: "透明度"; unit: "%"; minimum: 0; maximum: 100
                                currentValue: Number(page.currentTheme.transparency || 0)
                                onEdited: number => themeBridge.setTransparency(number)
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: colors.border }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 12; rowSpacing: 4
                                Repeater {
                                    model: page.colorFields
                                    delegate: ColorField {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        label: modelData.name; selectedColor: page.themeColor(modelData.key, "#FFFFFF")
                                        onChoose: page.openColor(modelData.key)
                                    }
                                }
                            }
                            Item { Layout.fillHeight: true }
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true; implicitHeight: 70; color: colors.surface
            Rectangle { width: parent.width; height: 1; color: colors.border }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 28; anchors.rightMargin: 28; spacing: 12
                StepHeading { visible: page.width > 850; number: "3"; title: "应用" }
                Text {
                    Layout.fillWidth: true
                    text: bridge.noticeError ? bridge.notice : themeBridge.notice !== "" ? themeBridge.notice : bridge.themeStatus
                    color: bridge.noticeError || themeBridge.noticeError ? colors.danger : colors.muted
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; font.pixelSize: 12
                }
                ActionButton { text: "恢复原样"; quiet: true; enabled: bridge.hostOnline && !bridge.closing && !bridge.restoring; onClicked: { page.commitInput(); bridge.restoreTheme() } }
                // 重新载入当前主题的已保存调整，只撤销草稿，不发布新的应用快照。
                ActionButton {
                    objectName: "discardThemeEdits"
                    text: "撤销编辑"
                    quiet: true
                    visible: themeBridge.dirty
                    enabled: page.hasTheme && themeBridge.dirty && !bridge.closing && !bridge.restoring
                    onClicked: {
                        page.commitInput()
                        themeBridge.selectTheme(themeBridge.selectedId, true)
                    }
                }
                ActionButton {
                    id: saveButton
                    text: themeBridge.dirty ? "保存方案 *" : "保存方案"; dropdown: true; enabled: page.hasTheme
                    onClicked: saveMenu.popup()
                    Menu {
                        id: saveMenu
                        y: saveButton.height
                        MenuItem { text: "保存当前方案"; enabled: themeBridge.dirty; onTriggered: { page.commitInput(); themeBridge.save() } }
                        MenuItem { text: "另存为…"; onTriggered: { page.commitInput(); nameInput.text = ""; nameDialog.open() } }
                        MenuSeparator { }
                        MenuItem { text: "删除方案…"; onTriggered: deleteDialog.open() }
                    }
                }
                ActionButton { text: "应用主题"; primary: true; implicitWidth: 112; enabled: page.hasTheme && !bridge.closing && !bridge.restoring; onClicked: { page.commitInput(); bridge.applyTheme() } }
            }
        }
    }

    Dialog {
        id: imagePositionDialog
        objectName: "imagePositionDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent; modal: true; title: "背景位置"; width: 480; padding: 24
        background: Rectangle { radius: 14; color: colors.surface; border.color: colors.border }
        contentItem: ColumnLayout {
            spacing: 18
            Item {
                Layout.fillWidth: true; Layout.preferredHeight: Math.max(90, Math.min(220, shell.height - 500))
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height * bridge.viewportAspect)
                    height: width / bridge.viewportAspect
                    radius: 8; clip: true; color: colors.track
                    Image {
                        id: positionImage
                        readonly property real imageRatio: implicitHeight > 0 ? implicitWidth / implicitHeight : 1
                        width: Math.max(parent.width, parent.height * imageRatio)
                        height: width / imageRatio
                        x: (parent.width - width) * page.imageFocus("focusX") / 100
                        y: (parent.height - height) * page.imageFocus("focusY") / 100
                        source: page.currentTheme.imageUrl || ""
                        sourceSize.width: 960; fillMode: Image.Stretch; asynchronous: true
                    }
                }
            }
            NumberField {
                Layout.fillWidth: true; label: "水平位置"; unit: "%"; sliderVisible: true
                minimum: 0; maximum: 100; currentValue: page.imageFocus("focusX")
                onEdited: number => themeBridge.setImageFocus(number, page.imageFocus("focusY"))
            }
            NumberField {
                Layout.fillWidth: true; label: "垂直位置"; unit: "%"; sliderVisible: true
                minimum: 0; maximum: 100; currentValue: page.imageFocus("focusY")
                onEdited: number => themeBridge.setImageFocus(page.imageFocus("focusX"), number)
            }
            RowLayout {
                Layout.fillWidth: true
                ActionButton { text: "居中"; onClicked: { page.commitInput(); themeBridge.setImageFocus(50, 50) } }
                Item { Layout.fillWidth: true }
                ActionButton { text: "完成"; primary: true; onClicked: { page.commitInput(); imagePositionDialog.close() } }
            }
        }
    }

    FileDialog {
        id: zipDialog
        title: "导入主题 ZIP"; nameFilters: ["主题压缩包 (*.zip)"]
        onAccepted: { page.pendingFile = selectedFile; page.requestAction("zip", "") }
    }
    FileDialog {
        id: backgroundDialog
        title: "更换背景"; nameFilters: ["背景图片 (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: themeBridge.changeBackground(selectedFile)
    }
    ColorDialog {
        id: picker
        title: "选择颜色"
        options: ColorDialog.DontUseNativeDialog | ColorDialog.ShowAlphaChannel
        onAccepted: themeBridge.setColor(page.colorKey, selectedColor.toString())
    }
    Dialog {
        id: nameDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; modal: true; title: "保存新方案"; width: 360; padding: 24
        contentItem: ColumnLayout {
            spacing: 16
            TextField {
                id: nameInput
                Layout.fillWidth: true; implicitHeight: 42
                placeholderText: "方案名称"; maximumLength: 48; selectByMouse: true
                Accessible.name: "方案名称"
                onAccepted: saveName.clicked()
            }
            Text { Layout.fillWidth: true; visible: themeBridge.noticeError; text: themeBridge.noticeError ? themeBridge.notice : ""; color: colors.danger; wrapMode: Text.Wrap }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text: "取消"; onClicked: nameDialog.close() }
                ActionButton { id: saveName; text: "保存"; primary: true; enabled: nameInput.text.trim().length > 0; onClicked: { if (themeBridge.saveAs(nameInput.text)) nameDialog.close() } }
            }
        }
        onOpened: nameInput.forceActiveFocus()
    }
    Dialog {
        id: switchDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "保存当前修改？"; modal: true; width: 392; padding: 24
        contentItem: RowLayout {
            spacing: 10
            ActionButton { text: "取消"; onClicked: { page.pendingAction = ""; switchDialog.close() } }
            ActionButton { text: "放弃修改"; onClicked: { switchDialog.close(); page.performAction() } }
            ActionButton { text: "保存"; primary: true; onClicked: { switchDialog.close(); if (themeBridge.save()) page.performAction() } }
        }
    }
    Dialog {
        id: deleteDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "删除“" + (page.currentTheme.name || "") + "”？"; modal: true; width: 380; padding: 24
        contentItem: RowLayout {
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; onClicked: deleteDialog.close() }
            ActionButton { text: "删除"; danger: true; onClicked: { if (themeBridge.removeSelected()) deleteDialog.close() } }
        }
    }
}
