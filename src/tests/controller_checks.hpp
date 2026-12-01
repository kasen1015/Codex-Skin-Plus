// Qt 迁移回归检查：只使用独立检查目录，不连接或修改正在运行的 Codex。
#include <QtTest/QTest>
#include <QtTest/QSignalSpy>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QFontDatabase>
#include <QStandardPaths>
#include <QSettings>

/// <summary>验证方案、草稿和应用配置分离，以及非法输入不会落盘。</summary>
static void CheckController(Controller& controller) {
    auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    // 离屏平台不自动加载 Windows 字体，显式登记系统字体以便核对中文截图。
    if (QGuiApplication::platformName() == "offscreen") {
        const QString fonts = QStandardPaths::writableLocation(QStandardPaths::FontsLocation);
        require(QFontDatabase::addApplicationFont(fonts + "/msyh.ttc") >= 0, "离屏检查无法加载中文字体");
        require(QFontDatabase::addApplicationFont(fonts + "/msyhbd.ttc") >= 0, "离屏检查无法加载中文粗体");
    }
    Json original = ReadConfig();
    require(controller.settings()["width"].toInt() == 220, "首次读取宽度失败");
    require(!controller.removePreset(), "内置方案删除保护失效");
    require(!controller.savePreset("", true), "空名称被保存");
    require(!controller.setField("width", 170), "宽度下限未校验");
    controller.clearNotice();
    require(!controller.noticeError() && controller.notice().isEmpty(), "功能页切换后仍保留另一页的错误反馈");
    require(!controller.setField("titleStartColor", "red;}body{}"), "非法颜色被接受");
    require(controller.setField("width", 246), "宽度修改失败");
    require(controller.setField("titleStartColor", "#B8EDD5"), "颜色修改失败");
    require(controller.dirty(), "未保存状态未更新");
    require(!controller.selectPreset(0, false), "切换方案丢失未保存修改");
    require(controller.savePreset("夜间薄荷", true), "另存方案失败");
    require(!controller.dirty() && controller.presetList().size() == 2, "方案列表未刷新");
    require(ReadConfig() == original, "保存方案错误地改变了应用配置");
    require(!controller.savePreset("夜间薄荷", true), "重复名称被保存");
    require(controller.setField("radius", 23), "圆角修改失败");
    require(controller.saveDraft(), "草稿保存失败");
    LoadPresets();
    require(editingConfig.at("radius") == 23 && presets.at(selectedPreset).config.at("radius") == 18,
        "重读时草稿与方案混淆");
    require(controller.savePreset("", false), "覆盖自定义方案失败");
    require(controller.apply(), "应用失败");
    require(ReadConfig().at("width") == 246 && ReadConfig().at("radius") == 23, "应用参数未落盘");
    require(controller.selectPreset(0, true), "切换内置方案失败");
    require(controller.settings()["width"].toInt() == 220, "内置方案被修改");
    require(controller.selectPreset(1, true) && controller.removePreset(), "删除自定义方案失败");
    require(controller.presetList().size() == 1 && controller.builtIn(), "删除后选中方案错误");
    require(controller.apply(), "恢复检查配置失败");
    fs::path blocked = toolDirectory / L"外观方案.json.tmp";
    fs::create_directory(blocked);
    QSignalSpy closeFailure(&controller, &Controller::closeSaveFailed);
    controller.requestClose();
    require(!controller.closing() && closeFailure.count() == 1, "保存失败后仍然退出并丢失草稿");
    fs::remove(blocked);
}

/// <summary>验证两页设置、实时输入、滚动边界，以及关闭只结束设置界面。</summary>
static void CheckQuickWindow(QQuickWindow* window, Controller& controller) {
    auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    require(QTest::qWaitForWindowExposed(window), "Qt 窗口未显示");
    require(window->title() == QStringLiteral("Codex-Skin-Plus"), "窗口名称没有更新");
    require(!QGuiApplication::windowIcon().pixmap(16, 16).isNull() && !QGuiApplication::windowIcon().pixmap(32, 32).isNull(), "任务栏图标缺少小尺寸资源");
    auto githubLink = window->findChild<QQuickItem*>("githubLink");
    auto connectionBadge = window->findChild<QQuickItem*>("connectionBadge");
    require(githubLink && connectionBadge && githubLink->isVisible() && githubLink->isEnabled(), "顶部源码仓库入口不可用");
    require(window->property("repositoryUrl").toUrl() == QUrl("https://github.com/kasen1015/Codex-Skin-Plus"),
        "源码入口没有指向正式 GitHub 仓库");
    require(window->findChild<QObject*>("checkForUpdates") && window->findChild<QObject*>("updateDialog"), "缺少软件更新入口或更新窗口");
    // 收起菜单必须真实释放内容宽度，切页和重开时仍保留用户偏好。
    QSettings initialPreferences(QString::fromStdWString(toolDirectory.wstring()) + "/界面设置.ini", QSettings::IniFormat);
    require(window->property("sidebarCollapsed").toBool() == initialPreferences.value("sidebarCollapsed", false).toBool(),
        "重开窗口没有读取侧栏偏好");
    require(window->property("sidebarCollapsed").isValid(), "侧栏尚不支持收起");
    auto sidebar = window->findChild<QQuickItem*>("sidebar");
    auto toggle = window->findChild<QObject*>("sidebarToggle");
    require(sidebar && toggle, "侧栏收起按钮未创建");
    window->setProperty("sidebarCollapsed", false);
    QTest::qWait(50);
    const qreal expandedWidth = sidebar->width();
    require(QMetaObject::invokeMethod(toggle, "clicked"), "侧栏收起按钮不可操作");
    QTest::qWait(50);
    require(window->property("sidebarCollapsed").toBool() && expandedWidth - sidebar->width() >= 100,
        "侧栏收起后没有释放内容区域");
    require(QMetaObject::invokeMethod(window, "saveUiPreferences"), "界面偏好不能主动保存");
    QSettings preferences(QString::fromStdWString(toolDirectory.wstring()) + "/界面设置.ini", QSettings::IniFormat);
    require(preferences.value("sidebarCollapsed").toBool(), "侧栏收起状态没有持久保存");
    window->setProperty("sidebarCollapsed", false);
    // Windows 真窗口应交给系统绘制小圆角，最大化时仍由系统处理边界。
    if (QGuiApplication::platformName() == "windows") {
        HMODULE library = LoadLibraryW(L"dwmapi.dll");
        using QueryCorner = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
        const auto query = library ? reinterpret_cast<QueryCorner>(GetProcAddress(library, "DwmGetWindowAttribute")) : nullptr;
        DWORD preference = 0;
        const HRESULT result = query ? query(reinterpret_cast<HWND>(window->winId()), 33, &preference, sizeof(preference)) : E_NOTIMPL;
        if (library) FreeLibrary(library);
        require(SUCCEEDED(result) && preference == 2, "设置窗口尚未启用系统圆角");
    }
    auto themeFlick = window->findChild<QQuickItem*>("themeFlick");
    auto petFlick = window->findChild<QQuickItem*>("settingsFlick");
    require(themeFlick && petFlick, "两页设置未同时创建");
    auto selectPage = [&](int index) {
        require(window->setProperty("currentPage", index), "功能页无法切换");
        QTest::qWait(100);
        require(themeFlick->isVisible() == (index == 0) && petFlick->isVisible() == (index == 1),
            "功能页显示状态错误");
    };
    // 主题撤销恢复整个已保存方案，且不得发布运行快照或影响气泡草稿。
    auto themes = qobject_cast<ThemeStore*>(qmlContext(window)->contextProperty("themeBridge").value<QObject*>());
    require(themes && !themes->selectedId().isEmpty(), "主题撤销检查没有可用方案");
    auto openThemeFolder = window->findChild<QQuickItem*>("openThemeFolder");
    auto importThemeButton = window->findChild<QQuickItem*>("importThemeButton");
    require(openThemeFolder && importThemeButton && openThemeFolder->isEnabled(), "主题文件夹入口不可用");
    require(themes->themesDirectoryUrl() == QUrl::fromLocalFile(QString::fromStdWString(toolDirectory.wstring()) + "/themes"),
        "主题文件夹入口未使用当前实例的数据目录");
    const QString savedThemeId = themes->selectedId();
    const QVariantMap savedTheme = themes->current();
    const QVariantMap petBeforeThemeDiscard = controller.settings();
    const Json appliedPetBeforeThemeDiscard = ReadConfig();
    const QString themeData = QString::fromStdWString(toolDirectory.wstring());
    QFile runtimeBefore(themeData + "/theme-runtime.json");
    const bool hadRuntime = runtimeBefore.exists();
    QByteArray appliedThemeBefore;
    if (hadRuntime) { require(runtimeBefore.open(QIODevice::ReadOnly), "无法读取主题运行快照"); appliedThemeBefore = runtimeBefore.readAll(); runtimeBefore.close(); }
    auto themeDiscard = window->findChild<QQuickItem*>("discardThemeEdits");
    require(themeDiscard, "找不到主题撤销按钮");
    require(!themeDiscard->isVisible(), "没有主题编辑时仍显示撤销按钮");
    selectPage(0);
    require(themes->setColor("accent", "#DAB6F7")
        && themes->setTransparency((savedTheme.value("transparency").toInt() + 17) % 101)
        && themes->setImageFocus(8, 19), "主题撤销检查无法修改外观");
    QImage alternateBackground(64, 36, QImage::Format_RGB32); alternateBackground.fill(QColor("#738C9A"));
    const QString alternatePath = themeData + "/撤销检查背景.png";
    require(alternateBackground.save(alternatePath) && themes->changeBackground(QUrl::fromLocalFile(alternatePath))
        && themes->saveDraft(), "主题撤销检查无法保存背景草稿");
    require(themeDiscard->isVisible() && themeDiscard->isEnabled(), "主题有未保存修改时没有可用撤销按钮");
    window->resize(740, 590);
    QTest::qWait(80);
    const QPointF themeDiscardPosition = themeDiscard->mapToScene(QPointF());
    require(themeDiscardPosition.x() >= 0 && themeDiscardPosition.x() + themeDiscard->width() <= window->width()
        && themeDiscardPosition.y() + themeDiscard->height() <= window->height(), "窄窗口的主题撤销按钮超出可用区域");
    require(window->grabWindow().save(themeData + "/主题页-撤销编辑-窄窗口.png"), "主题撤销窄窗口截图失败");
    window->resize(1280, 860);
    require(QMetaObject::invokeMethod(themeDiscard, "clicked"), "主题撤销按钮无法操作");
    require(!themes->dirty() && themes->selectedId() == savedThemeId && themes->current() == savedTheme,
        "撤销后主题的颜色、透明度、背景或位置未完整恢复");
    require(!themeDiscard->isVisible(), "撤销主题编辑后按钮没有隐藏");
    { ThemeStore reopened(themeData); require(!reopened.dirty() && reopened.selectedId() == savedThemeId
        && reopened.current() == savedTheme, "重开后已撤销的主题草稿又被恢复"); }
    QFile runtimeAfter(themeData + "/theme-runtime.json");
    require(runtimeAfter.exists() == hadRuntime, "撤销主题编辑错误地发布了运行快照");
    if (hadRuntime) require(runtimeAfter.open(QIODevice::ReadOnly) && runtimeAfter.readAll() == appliedThemeBefore,
        "撤销主题编辑改变了已应用主题");
    require(controller.settings() == petBeforeThemeDiscard && ReadConfig() == appliedPetBeforeThemeDiscard,
        "撤销主题编辑影响了气泡配置或草稿");
    selectPage(1);
    const QString savedTitleColor = controller.settings()["titleStartColor"].toString();
    const int presetBeforeEdit = controller.selectedIndex();
    auto field = window->findChild<QObject*>("widthInput");
    require(field, "找不到宽度输入框");
    auto input = field->property("contentItem").value<QQuickItem*>();
    require(input, "宽度输入控件未创建");
    input->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_2);
    QTest::keyClick(window, Qt::Key_3);
    QTest::keyClick(window, Qt::Key_4);
    require(controller.settings()["width"].toInt() == 234, "未回车时的有效输入未同步到草稿");
    selectPage(0);
    require(controller.settings()["width"].toInt() == 234, "切换功能页丢失未保存的气泡输入");
    selectPage(1);
    auto color = window->findChild<QObject*>("colorDialog");
    require(color, "取色器未创建");
    auto petPage = color->parent();
    require(petPage && petPage->property("colorKey").isValid(), "气泡页取色字段未创建");
    color->setProperty("selectedColor", QColor("#D0EAC2"));
    petPage->setProperty("colorKey", "titleStartColor");
    require(QMetaObject::invokeMethod(color, "accepted"), "取色确认事件失效");
    require(controller.settings()["titleStartColor"].toString() == "#D0EAC2", "取色结果未保存");
    // 撤销编辑恢复当前方案快照；已应用外观与当前方案选择都不能被这次操作改变。
    auto discard = window->findChild<QObject*>("discardPetEdits");
    require(discard && discard->property("visible").toBool() && discard->property("enabled").toBool(), "未保存编辑时没有可用的撤销入口");
    const Json appliedBeforeDiscard = ReadConfig();
    require(QMetaObject::invokeMethod(discard, "clicked"), "撤销编辑按钮无法操作");
    require(!controller.dirty() && controller.selectedIndex() == presetBeforeEdit && controller.settings()["width"].toInt() == 220
        && controller.settings()["titleStartColor"].toString() == savedTitleColor, "撤销编辑没有恢复当前方案的已保存颜色及宽度");
    require(ReadConfig() == appliedBeforeDiscard, "撤销编辑误改了已应用的气泡外观");
    LoadPresets();
    require(!controller.dirty() && controller.settings()["titleStartColor"].toString() == savedTitleColor, "重开后又恢复了已撤销的草稿");
    require(!discard->property("visible").toBool(), "没有未保存编辑时仍显示撤销按钮");
    require(controller.savePreset("暮色玻璃", true), "无法创建自定义撤销检查方案");
    const int customPreset = controller.selectedIndex();
    require(controller.setField("titleStartColor", "#DAB6F7"), "自定义方案颜色编辑失败");
    require(QMetaObject::invokeMethod(discard, "clicked") && !controller.dirty() && controller.selectedIndex() == customPreset
        && controller.settings()["titleStartColor"].toString() == savedTitleColor, "自定义方案撤销后没有恢复自己的已保存颜色");
    require(ReadConfig() == appliedBeforeDiscard && controller.removePreset(), "自定义方案撤销改变了已应用外观或检查方案无法清理");
    require(controller.selectPreset(0, true), "回归检查无法恢复内置气泡方案");
    // 结束测试时保留一个非默认侧栏偏好，下一次进程启动继续验证重开恢复。


    auto checkBounds = [&](QQuickItem* flick) {
        require(flick->width() >= 450, "窄窗口参数区域被导航或预览挤占");
        require(flick->property("contentWidth").toReal() <= flick->width() + 1, "窄窗口出现横向溢出");
        const qreal bottom = qMax(0.0, flick->property("contentHeight").toReal() - flick->height());
        const auto p = flick->mapToScene(QPointF(flick->width() / 2, flick->height() / 2));
        auto wheelAt = [&](int delta) {
            for (int i = 0; i < 15; ++i) {
                QWheelEvent wheel(p, window->mapToGlobal(p.toPoint()), {}, QPoint(0, delta), Qt::NoButton,
                    Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(window, &wheel);
                QTest::qWait(16);
            }
        };
        flick->setProperty("contentY", bottom);
        wheelAt(-120);
        require(qAbs(flick->property("contentY").toReal() - bottom) < 1, "底部继续滚动发生越界");
        flick->setProperty("contentY", 0);
        wheelAt(120);
        require(qAbs(flick->property("contentY").toReal()) < 1, "顶部继续滚动发生越界");
    };
    auto capture = [&](const QString& name) {
        QTest::qWait(140);
        require(window->grabWindow().save(QString::fromStdWString(toolDirectory.wstring()) + "/" + name + ".png"),
            "Qt 窗口截图保存失败");
    };
    for (const QSize& size : {QSize(1280, 860), QSize(1040, 840), QSize(740, 590)}) {
        window->resize(size);
        QTest::qWait(120);
        const QPointF githubPosition = githubLink->mapToScene(QPointF());
        const QPointF badgePosition = connectionBadge->mapToScene(QPointF());
        require(githubPosition.x() >= 0 && githubPosition.x() + githubLink->width() + 5 <= badgePosition.x()
            && badgePosition.x() + connectionBadge->width() <= window->width(),
            "源码入口没有位于连接状态左侧，或窄窗口发生重叠");
        for (int page = 0; page < 2; ++page) {
            selectPage(page);
            auto flick = page == 0 ? themeFlick : petFlick;
            if (page == 0) {
                const QPointF folderPosition = openThemeFolder->mapToScene(QPointF());
                const QPointF importPosition = importThemeButton->mapToScene(QPointF());
                require(openThemeFolder->isVisible() && folderPosition.x() >= themeFlick->mapToScene(QPointF()).x()
                    && folderPosition.x() + openThemeFolder->width() + 5 <= importPosition.x()
                    && importPosition.x() + importThemeButton->width() <= window->width(),
                    "窄窗口主题文件夹入口超出区域或挤占导入按钮");
            }
            checkBounds(flick);
            const QString name = (page == 0 ? QStringLiteral("主题页-") : QStringLiteral("气泡页-"))
                + QString::number(size.width()) + "x" + QString::number(size.height());
            capture(name);
            flick->setProperty("contentY", qMax(0.0, flick->property("contentHeight").toReal() - flick->height()));
            capture(name + QStringLiteral("-底部"));
            flick->setProperty("contentY", 0);
        }
    }
    selectPage(0);
    auto positionDialog = window->findChild<QObject*>("imagePositionDialog");
    require(positionDialog && QMetaObject::invokeMethod(positionDialog, "open"), "背景位置窗口无法打开");
    QTest::qWait(100);
    require(positionDialog->property("visible").toBool() && positionDialog->property("height").toReal() < window->height() - 62,
        "背景位置窗口在最小尺寸下超出可用高度");
    capture(QStringLiteral("背景位置-窄窗口"));
    require(QMetaObject::invokeMethod(positionDialog, "close"), "背景位置窗口无法关闭");
    window->resize(1280, 860);
    window->setProperty("sidebarCollapsed", true);
    selectPage(0);
    capture(QStringLiteral("主题页-菜单收起"));
    selectPage(1);
    require(window->property("sidebarCollapsed").toBool(), "切换功能页意外展开侧栏");
    auto preview = window->findChild<QObject*>("bubblePreview");
    require(preview, "找不到气泡预览");
    for (int state = 0; state < 3; ++state) {
        // Repeater 的委托属于可视子树，通过 itemAt 取得按钮，避免误用 QObject 子树。
        auto states = window->findChild<QObject*>("previewStates");
        QQuickItem* button = nullptr;
        require(states && QMetaObject::invokeMethod(states, "itemAt", Q_RETURN_ARG(QQuickItem*, button), Q_ARG(int, state)) && button,
            "找不到气泡预览状态按钮");
        require(QMetaObject::invokeMethod(button, "clicked"), "气泡预览状态不可切换");
        require(preview->property("previewState").toInt() == state, "气泡预览没有显示对应状态");
    }
    window->setProperty("darkMode", true);
    selectPage(0);
    capture(QStringLiteral("主题页-深色"));
    selectPage(1);
    capture(QStringLiteral("气泡页-深色"));
    window->setProperty("darkMode", false);
    window->setProperty("sidebarCollapsed", false);
    window->resize(1040, 840);
    selectPage(1);
    require(QMetaObject::invokeMethod(color, "open"), "取色弹窗无法打开");
    QTest::qWait(100);
    require(color->property("visible").toBool(), "取色弹窗不可见");
    require(QMetaObject::invokeMethod(color, "close"), "取色弹窗无法关闭");
    QTest::qWait(80);
    QSignalSpy readyToClose(&controller, &Controller::readyToClose);
    const bool stoppedBeforeClose = stopping;
    window->setProperty("sidebarCollapsed", true);
    window->close();
    QTest::qWait(30);
    require(controller.closing() && readyToClose.count() == 1, "关闭设置窗口没有结束界面进程");
    require(!window->isVisible(), "关闭设置窗口后界面仍然可见");
    require(stopping == stoppedBeforeClose, "关闭设置窗口意外改变了后台停止状态");
}
