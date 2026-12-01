#include "controller.hpp"
#include "preview.hpp"
#include "tests/core_checks.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTranslator>
#include <QLibraryInfo>
#include <QProcess>
#include <QWinEventNotifier>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <shobjidl.h>
#include <dwmapi.h>
#ifdef PETSTYLE_TESTS
#include "tests/controller_checks.hpp"
#include "tests/theme_store_checks.hpp"
#endif

/// <summary>界面诊断只写固定日志文件，关闭界面后不再保留日志线程。</summary>
static void QtLog(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (toolDirectory.empty()) return;
    std::ofstream output(toolDirectory / L"界面日志.txt", std::ios::app | std::ios::binary);
    output << int(type) << " " << message.toUtf8().constData() << "\n";
}

/// <summary>首次运行才展开内置默认配置，后续启动和升级始终保留用户设置。</summary>
static void PrepareDefaultSettings() {
    QDir directory(QString::fromStdWString(toolDirectory.wstring()));
    if (!directory.mkpath(".")) throw std::runtime_error("无法创建外观设置目录");
    for (const QString& name : {QStringLiteral("样式配置.json"), QStringLiteral("外观方案.json")}) {
        const QString destination = directory.filePath(name);
        if (QFileInfo::exists(destination)) continue;
        if (!QFile::copy(":/defaults/" + name, destination)) throw std::runtime_error("无法创建首次使用的默认配置");
        QFile::setPermissions(destination, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

/// <summary>设置进程按需启动；所有持续连接与托盘操作由纯 C++ 后台持有。</summary>
int main(int argc, char* argv[]) {
    QQuickStyle::setStyle("Basic");
    SetCurrentProcessExplicitAppUserModelID(L"CodexSkinPlus.Settings");
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Codex-Skin-Plus"));
    app.setApplicationDisplayName(QStringLiteral("Codex-Skin-Plus"));
    app.setWindowIcon(QIcon(QStringLiteral(":/branding/app-icon.ico")));
    app.setOrganizationName(QStringLiteral("CodexAppearance"));
    app.setApplicationVersion(QStringLiteral("3.0.10"));
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
    const auto arguments = app.arguments();
    toolDirectory = fs::path((QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/CodexPetStyle/settings").toStdWString());
    int data = arguments.indexOf("--data-dir");
    if (data >= 0 && data + 1 < arguments.size()) toolDirectory = fs::absolute(fs::path(arguments.at(data + 1).toStdWString()));
    int test = arguments.indexOf("--test-id");
    if (test >= 0 && test + 1 < arguments.size()) HostIpcTestId = arguments.at(test + 1).toStdWString();
    bool checking = false;
#ifdef PETSTYLE_TESTS
    checking = true;
    if (data < 0 || data + 1 >= arguments.size()) return 9;
#endif
    qInstallMessageHandler(QtLog);
    if (arguments.contains("--self-test") || arguments.contains("--protocol-test")) {
        try { return SelfTest(arguments.contains("--protocol-test")); } catch (...) { return 5; }
    }
    // 仅重建已应用快照，不抢占设置窗口单例，也不启动后台或创建窗口。
    const int prepare = arguments.indexOf("--prepare-theme-cache");
    if (prepare >= 0) {
        if (prepare + 2 >= arguments.size()) return 10;
        bool widthValid = false, heightValid = false;
        const int width = arguments.at(prepare + 1).toInt(&widthValid);
        const int height = arguments.at(prepare + 2).toInt(&heightValid);
        if (!widthValid || !heightValid) return 10;
        ThemeStore themes(QString::fromStdWString(toolDirectory.wstring()));
        return themes.prepareActivePayload(width, height) ? 0 : 11;
    }
    NativeHandle mutex(CreateMutexW(nullptr, TRUE, HostUiMutexName().c_str()));
    const bool exists = GetLastError() == ERROR_ALREADY_EXISTS;
    NativeHandle show(CreateEventW(nullptr, FALSE, FALSE, HostUiShowEventName().c_str()));
    if (exists) { if (show.valid()) SetEvent(show); return 0; }
    QTranslator translation;
    if (translation.load("qt_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath))) app.installTranslator(&translation);
    try {
        if (!checking) {
            try {
                const Json response = HostRequest({{"command", "getState"}}, 200);
                // 设置与后台必须读取同一份配置，避免第二个便携目录显示甲方案却应用乙方案。
                const std::string directory = response.at("state").value("dataDirectory", "");
                if (!directory.empty()) toolDirectory = fs::path(Wide(directory));
            }
            catch (...) {
                QStringList hostArguments{"--data-dir", QString::fromStdWString(toolDirectory.wstring()), "--no-ui"};
                if (!HostIpcTestId.empty()) hostArguments << "--test-id" << QString::fromStdWString(HostIpcTestId);
                if (!QProcess::startDetached(app.applicationDirPath() + "/CodexAppearanceHost.exe", hostArguments))
                    throw std::runtime_error("无法启动外观后台，请确认运行文件完整");
            }
        }
        PrepareDefaultSettings();
        ThemeStore themes(QString::fromStdWString(toolDirectory.wstring()));
        Controller controller(checking, &themes);
#ifdef PETSTYLE_TESTS
        if (arguments.contains("--theme-tests")) {
            const QString checks = QString::fromStdWString(toolDirectory.wstring()) + "/theme-checks";
            const int wi = arguments.indexOf("--viewport-width"), hi = arguments.indexOf("--viewport-height");
            const int width = wi >= 0 && wi + 1 < arguments.size() ? arguments.at(wi + 1).toInt() : 1280;
            const int height = hi >= 0 && hi + 1 < arguments.size() ? arguments.at(hi + 1).toInt() : 720;
            return RunThemeStoreChecks(checks) && RunThemeStoreExistingChecks(checks, width, height) ? 0 : 6;
        }
        CheckController(controller);
#endif
        qmlRegisterType<CardPreview>("PetStyle.Native", 1, 0, "CardPreview");
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("bridge", &controller);
        engine.rootContext()->setContextProperty("updateBridge", controller.updater());
        engine.rootContext()->setContextProperty("themeBridge", &themes);
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(2); }, Qt::QueuedConnection);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/PetStyle/Main.qml")));
        if (engine.rootObjects().isEmpty()) return 2;
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
        // 使用系统标准小圆角，保留原生窗口缩放与最大化行为，不增加透明遮罩或额外绘制层。
        // 属性 33 为 DWMWA_WINDOW_CORNER_PREFERENCE，值 2 为 DWMWCP_ROUND，兼容当前 MinGW 头文件。
        const DWORD cornerPreference = 2;
        const HRESULT cornerResult = DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()), 33, &cornerPreference, sizeof(cornerPreference));
        if (FAILED(cornerResult)) QtLog(QtWarningMsg, {}, QStringLiteral("当前系统未启用窗口圆角，保留默认边角"));
        QWinEventNotifier notifier(show);
        QObject::connect(&notifier, &QWinEventNotifier::activated, window, [window] { window->showNormal(); window->raise(); window->requestActivate(); });
#ifdef PETSTYLE_TESTS
        QTimer::singleShot(100, &app, [&] {
            try {
                CheckQuickWindow(window, controller);
                WriteJson(toolDirectory / L"qt-test-result.json", {{"controller", true}, {"qml", true}, {"scrollBounds", true}, {"independentUi", true}});
                app.exit(0);
            } catch (const std::exception& error) {
                WriteJson(toolDirectory / L"qt-test-result.json", {{"error", error.what()}}); app.exit(4);
            }
        });
#endif
        return app.exec();
    } catch (const std::exception& error) {
        QtLog(QtCriticalMsg, {}, QString::fromUtf8(error.what()));
        if (!checking) MessageBoxW(nullptr, Wide(error.what()).c_str(), L"Codex-Skin-Plus无法启动", MB_OK | MB_ICONERROR);
        return 3;
    }
}
