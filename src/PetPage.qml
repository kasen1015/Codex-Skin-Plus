import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import PetStyle.Native

Item {
    id: page
    property var shell
    property var s: bridge.settings
    property string colorKey: ""
    property int pendingPreset: -1
    property bool saveThenSwitch: false
    property bool narrow: width < 920
    readonly property var colors: shell.colors
    property int previewState: 0

    function commitInput() { shell.commitInput() }
    function openColor(key) {
        commitInput()
        colorKey = key
        picker.selectedColor = s[key]
        picker.open()
    }
    function saveCurrent() {
        commitInput()
        if (bridge.builtIn) {
            nameInput.text = ""
            nameDialog.open()
        } else if (bridge.savePreset("", false) && saveThenSwitch) {
            bridge.selectPreset(pendingPreset, true)
            saveThenSwitch = false
        }
    }

    ColumnLayout {
        anchors.fill: parent; spacing: 0
        Text {
            Layout.leftMargin: 28; Layout.topMargin: 24; Layout.bottomMargin: 24
            text: "桌宠气泡"; color: colors.text; font.pixelSize: 26; font.weight: Font.DemiBold
        }
        Flickable {
            id: flick
            objectName: "settingsFlick"
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; contentWidth: width; contentHeight: body.implicitHeight + 24
            boundsBehavior: Flickable.StopAtBounds; boundsMovement: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 7 }
            GridLayout {
                id: body
                x: 28; width: Math.max(1, flick.width - 56)
                columns: page.narrow ? 1 : 2; columnSpacing: 24; rowSpacing: 24
                ColumnLayout {
                    id: form
                    Layout.fillWidth: true; Layout.preferredWidth: page.narrow ? body.width : (body.width - 24) * 0.60
                    Layout.alignment: Qt.AlignTop; spacing: 16
                    StepHeading { number: "1"; title: "选择方案" }
                    Rectangle {
                        Layout.fillWidth: true; implicitHeight: 65; radius: 12
                        color: colors.surface; border.color: colors.border
                        RowLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 12
                            ComboBox {
                                id: presetCombo
                                Layout.fillWidth: true; Layout.minimumWidth: 100; implicitHeight: 40
                                model: bridge.presetList; textRole: "name"; currentIndex: bridge.selectedIndex
                                Accessible.name: "气泡方案"
                                onActivated: function(index) {
                                    page.commitInput()
                                    if (index === bridge.selectedIndex) return
                                    page.pendingPreset = index
                                    if (bridge.dirty) switchDialog.open()
                                    else bridge.selectPreset(index)
                                }
                                background: Rectangle { radius: 8; color: colors.field; border.width: presetCombo.activeFocus ? 2 : 1; border.color: presetCombo.activeFocus ? colors.accent : colors.border }
                                contentItem: RowLayout {
                                    Text { Layout.fillWidth: true; Layout.leftMargin: 12; text: bridge.selectedName; color: colors.text; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                    Text { visible: bridge.builtIn; text: "内置"; color: colors.muted; font.pixelSize: 11; Layout.rightMargin: 32 }
                                }
                                indicator: UiIcon { x: presetCombo.width - 26; y: (presetCombo.height - height) / 2; name: "down"; width: 14; height: 14; ink: colors.muted }
                            }
                            ActionButton { text: "另存为"; onClicked: { page.commitInput(); page.saveThenSwitch = false; nameInput.text = ""; nameDialog.open() } }
                            ActionButton {
                                id: presetMore
                                glyph: "more"; quiet: true; hint: "方案操作"
                                onClicked: presetMenu.popup()
                                Menu {
                                    id: presetMenu
                                    y: presetMore.height
                                    MenuItem { text: "删除方案…"; enabled: !bridge.builtIn; onTriggered: deleteDialog.open() }
                                    MenuSeparator { }
                                    MenuItem { text: "连接设置…"; onTriggered: connectionDialog.open() }
                                }
                            }
                        }
                    }
                    StepHeading { Layout.topMargin: 8; number: "2"; title: "调整外观" }
                    Rectangle {
                        Layout.fillWidth: true; implicitHeight: 440; radius: 14
                        color: colors.surface; border.color: colors.border
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 18; spacing: 12
                            RowLayout {
                                Layout.fillWidth: true
                                Text { Layout.fillWidth: true; text: "调整宽度并与宠物右侧对齐"; color: colors.text; font.pixelSize: 13; wrapMode: Text.Wrap }
                                Switch {
                                    id: widthSwitch
                                    checked: s.resizeWidth; padding: 0
                                    Accessible.name: "调整宽度并与宠物右侧对齐"
                                    onToggled: bridge.setField("resizeWidth", checked)
                                    indicator: Rectangle {
                                        implicitWidth: 38; implicitHeight: 22; radius: 11
                                        color: widthSwitch.checked ? colors.accent : colors.track
                                        border.width: widthSwitch.activeFocus ? 2 : 0; border.color: colors.text
                                        Rectangle { x: widthSwitch.checked ? 19 : 3; y: 3; width: 16; height: 16; radius: 8; color: colors.surface }
                                    }
                                }
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: colors.border }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 24; rowSpacing: 12
                                NumberField { Layout.fillWidth: true; sliderVisible: true; label: "卡片宽度"; inputName: "widthInput"; minimum: 180; maximum: 400; currentValue: s.width; enabled: s.resizeWidth; onEdited: number => bridge.setField("width", number) }
                                NumberField { Layout.fillWidth: true; sliderVisible: true; label: "圆角"; minimum: 4; maximum: 36; currentValue: s.radius; onEdited: number => bridge.setField("radius", number) }
                                NumberField { Layout.fillWidth: true; sliderVisible: true; label: "不透明度"; unit: "%"; minimum: 10; maximum: 100; currentValue: Math.round(s.opacity * 100); onEdited: number => bridge.setField("opacity", number / 100) }
                                NumberField { Layout.fillWidth: true; sliderVisible: true; label: "背景模糊"; minimum: 0; maximum: 24; currentValue: s.blur; onEdited: number => bridge.setField("blur", number) }
                                NumberField { Layout.fillWidth: true; label: "标题字号"; minimum: 12; maximum: 20; currentValue: s.titleFontSize; onEdited: number => bridge.setField("titleFontSize", number) }
                                NumberField { Layout.fillWidth: true; label: "摘要字号"; minimum: 12; maximum: 18; currentValue: s.subtitleFontSize; onEdited: number => bridge.setField("subtitleFontSize", number) }
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: colors.border }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 24; rowSpacing: 12
                                ColorField { Layout.fillWidth: true; label: "玻璃底色"; selectedColor: s.backgroundColor; onChoose: page.openColor("backgroundColor") }
                                ColorField { Layout.fillWidth: true; label: "摘要文字"; selectedColor: s.subtitleColor; onChoose: page.openColor("subtitleColor") }
                                ColorField { Layout.fillWidth: true; label: "标题渐变起点"; selectedColor: s.titleStartColor; onChoose: page.openColor("titleStartColor") }
                                ColorField { Layout.fillWidth: true; label: "标题渐变终点"; selectedColor: s.titleEndColor; onChoose: page.openColor("titleEndColor") }
                            }
                            Item { Layout.fillHeight: true }
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: !page.narrow
                    Layout.preferredWidth: page.narrow ? body.width : (body.width - 24) * 0.40
                    Layout.preferredHeight: page.narrow ? 500 : form.implicitHeight
                    radius: 14; color: colors.surface; border.color: colors.border
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 20; spacing: 16
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "外观预览"; color: colors.text; font.pixelSize: 15; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Text { text: (s.resizeWidth ? s.width : 330) + " px"; color: colors.muted; font.pixelSize: 12 }
                        }
                        Rectangle {
                            id: previewStage
                            Layout.fillWidth: true; Layout.fillHeight: true
                            radius: 12; clip: true
                            gradient: Gradient { GradientStop { position: 0; color: "#71888D" } GradientStop { position: 1; color: "#324B3B" } }
                            Image {
                                anchors.fill: parent
                                source: themeBridge.current.imageUrl || ""
                                sourceSize.width: 800; sourceSize.height: 900
                                fillMode: Image.PreserveAspectCrop; asynchronous: true; opacity: 0.48
                            }
                            Rectangle { anchors.fill: parent; color: "#3023332D" }
                            CardPreview {
                                id: card
                                objectName: "bubblePreview"
                                anchors.right: parent.right; anchors.rightMargin: 24
                                y: Math.max(24, (previewStage.height - 180) / 2)
                                width: s.resizeWidth ? s.width : 330; height: 82
                                scale: Math.min(1, (previewStage.width - 48) / width)
                                transformOrigin: Item.TopRight
                                settings: s; previewState: page.previewState
                            }
                            Image {
                                id: currentPetPreview
                                objectName: "currentPetPreview"
                                anchors.right: parent.right; anchors.rightMargin: 24
                                y: card.y + card.height + 30
                                width: 96; height: 104
                                source: bridge.petPreviewUrl
                                fillMode: Image.PreserveAspectFit
                                horizontalAlignment: Image.AlignRight
                                verticalAlignment: Image.AlignBottom
                                visible: status === Image.Ready
                            }
                            // 尚未连接或素材不可读时保留示意角色，预览失败不影响外观设置。
                            Item {
                                visible: currentPetPreview.status !== Image.Ready
                                anchors.right: parent.right; anchors.rightMargin: 24
                                y: card.y + card.height + 30
                                width: 86; height: 104
                                Rectangle { x: 59; y: 60; width: 26; height: 33; radius: 14; color: "transparent"; border.width: 7; border.color: "#25272B" }
                                Rectangle { x: 25; y: 53; width: 43; height: 45; radius: 20; color: "#25272B"; border.color: "#64584E" }
                                Rectangle { x: 12; y: 8; width: 24; height: 33; radius: 6; rotation: -30; color: "#25272B"; border.color: "#64584E" }
                                Rectangle { x: 52; y: 8; width: 24; height: 33; radius: 6; rotation: 30; color: "#25272B"; border.color: "#64584E" }
                                Rectangle {
                                    x: 6; y: 17; width: 73; height: 61; radius: 29; color: "#25272B"; border.color: "#64584E"
                                    Row {
                                        anchors.centerIn: parent; spacing: 8
                                        Repeater {
                                            model: 2
                                            Rectangle { width: 23; height: 35; radius: 12; color: "#F2E9B1"; Rectangle { anchors.centerIn: parent; width: 12; height: 25; radius: 6; color: "#25272B" } }
                                        }
                                    }
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true; spacing: 4
                            Repeater {
                                objectName: "previewStates"
                                model: ["进行中", "已完成", "悬浮"]
                                delegate: Button {
                                    id: stateButton
                                    objectName: "previewState" + index
                                    required property string modelData
                                    required property int index
                                    Layout.fillWidth: true; implicitHeight: 32
                                    Accessible.name: "预览" + modelData
                                    Accessible.checkable: true; Accessible.checked: page.previewState === index
                                    onClicked: page.previewState = index
                                    contentItem: Text { text: stateButton.modelData; color: page.previewState === stateButton.index ? colors.accent : colors.muted; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                                    background: Rectangle { radius: 7; color: page.previewState === stateButton.index ? colors.selected : stateButton.hovered ? colors.field : "transparent"; border.width: stateButton.activeFocus ? 2 : 0; border.color: colors.accent }
                                }
                            }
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
                    text: bridge.notice !== "" ? bridge.notice : bridge.petStatus
                    color: bridge.noticeError ? colors.danger : colors.muted
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; font.pixelSize: 12
                }
                ActionButton { text: "恢复原样"; quiet: true; enabled: bridge.hostOnline && !bridge.closing && !bridge.restoring; onClicked: { page.commitInput(); bridge.restore() } }
                // 重新读取当前方案的已保存快照，只丢弃编辑草稿，不改写已应用的工作配置。
                ActionButton {
                    objectName: "discardPetEdits"
                    text: "撤销编辑"
                    visible: bridge.dirty
                    enabled: bridge.dirty && !bridge.closing && !bridge.restoring
                    onClicked: {
                        page.commitInput()
                        page.saveThenSwitch = false
                        bridge.selectPreset(bridge.selectedIndex, true)
                    }
                }
                ActionButton {
                    id: saveButton
                    text: bridge.dirty ? "保存方案 *" : "保存方案"; dropdown: true
                    onClicked: saveMenu.popup()
                    Menu {
                        id: saveMenu
                        y: saveButton.height
                        MenuItem { text: "保存当前方案"; onTriggered: { page.saveThenSwitch = false; page.saveCurrent() } }
                        MenuItem { text: "另存为…"; onTriggered: { page.commitInput(); page.saveThenSwitch = false; nameInput.text = ""; nameDialog.open() } }
                    }
                }
                ActionButton { text: bridge.closing ? "正在退出…" : "应用气泡"; primary: true; implicitWidth: 112; enabled: !bridge.closing && !bridge.restoring; onClicked: { page.commitInput(); bridge.apply() } }
            }
        }
    }
    Dialog {
        id: connectionDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; modal: true; title: "连接设置"; width: 380; padding: 24
        contentItem: ColumnLayout {
            spacing: 20
            NumberField { Layout.fillWidth: true; label: "优先调试端口"; unit: ""; minimum: 1024; maximum: 65535; currentValue: s.port; onEdited: number => bridge.setField("port", number) }
            ActionButton { Layout.alignment: Qt.AlignRight; text: "完成"; onClicked: { page.commitInput(); connectionDialog.close() } }
        }
    }

    ColorDialog {
        id: picker
        objectName: "colorDialog"
        title: "选择颜色"
        options: ColorDialog.DontUseNativeDialog
        onAccepted: bridge.setField(page.colorKey, selectedColor.toString())
    }
    Dialog {
        id: nameDialog
        parent: Overlay.overlay
        title: "保存新方案"
        anchors.centerIn: parent; modal: true; width: 360
        padding: 24
        contentItem: ColumnLayout {
            spacing: 16
            TextField {
                id: nameInput
                Layout.fillWidth: true; implicitHeight: 42
                placeholderText: "方案名称"; maximumLength: 32
                selectByMouse: true
                onAccepted: saveName.clicked()
                Accessible.name: "方案名称"
            }
            Text { text: bridge.noticeError ? bridge.notice : ""; visible: text !== ""; color: colors.danger; wrapMode: Text.Wrap; Layout.fillWidth: true }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text: "取消"; onClicked: { page.saveThenSwitch = false; nameDialog.close() } }
                ActionButton {
                    id: saveName
                    text: "保存"; primary: true; enabled: nameInput.text.trim().length > 0
                    onClicked: {
                        if (bridge.savePreset(nameInput.text, true)) {
                            nameDialog.close()
                            if (page.saveThenSwitch) bridge.selectPreset(page.pendingPreset, true)
                            page.saveThenSwitch = false
                        }
                    }
                }
            }
        }
        onOpened: nameInput.forceActiveFocus()
    }
    Dialog {
        id: switchDialog
        onClosed: presetCombo.currentIndex = Qt.binding(function() { return bridge.selectedIndex })
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "保存当前修改？"; modal: true; width: 392; padding: 24
        contentItem: RowLayout {
            spacing: 10
            ActionButton { text: "取消"; onClicked: switchDialog.close() }
            ActionButton { text: "放弃修改"; onClicked: { bridge.selectPreset(page.pendingPreset, true); switchDialog.close() } }
            ActionButton { text: "保存"; primary: true; onClicked: { switchDialog.close(); page.saveThenSwitch = true; page.saveCurrent() } }
        }
    }
    Dialog {
        id: deleteDialog
        parent: Overlay.overlay
        anchors.centerIn: parent; title: "删除“" + bridge.selectedName + "”？"; modal: true; width: 380; padding: 24
        contentItem: RowLayout {
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; onClicked: deleteDialog.close() }
            ActionButton { text: "删除"; danger: true; onClicked: { if (bridge.removePreset()) deleteDialog.close() } }
        }
    }
}
