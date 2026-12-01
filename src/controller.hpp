#pragma once
#include "core.hpp"
#include "ipc.hpp"
#include "theme_store.hpp"
#include "updater.hpp"
#include <QObject>
#include <QVariantMap>
#include <QJsonDocument>
#include <QDesktopServices>
#include <QUrl>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

/// <summary>把既有连接和方案存储交给 Qt 界面，所有界面状态仅在主线程更新。</summary>
class Controller : public QObject {
    Q_OBJECT
    Q_PROPERTY(double viewportAspect READ viewportAspect NOTIFY stateChanged)
    Q_PROPERTY(QString uiSettingsPath READ uiSettingsPath CONSTANT)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList presetList READ presetList NOTIFY settingsChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY settingsChanged)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY settingsChanged)
    Q_PROPERTY(bool builtIn READ builtIn NOTIFY settingsChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY settingsChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool restoring READ restoring NOTIFY stateChanged)
    Q_PROPERTY(int phase READ phase NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY stateChanged)
    Q_PROPERTY(bool noticeError READ noticeError NOTIFY stateChanged)
    Q_PROPERTY(bool closing READ closing NOTIFY stateChanged)
    Q_PROPERTY(bool hostOnline READ hostOnline NOTIFY stateChanged)
    Q_PROPERTY(QString connectionStatus READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString themeStatus READ themeStatus NOTIFY stateChanged)
    Q_PROPERTY(QString petStatus READ petStatus NOTIFY stateChanged)
    Q_PROPERTY(QString petPreviewUrl READ petPreviewUrl NOTIFY stateChanged)
    // 连接状态、操作反馈与关闭状态分别保存，防止轮询覆盖表单错误。
    QString status_ = QStringLiteral("准备连接 Codex");
    QString notice_;
    bool noticeError_ = false;
    bool running_ = false;
    bool closing_ = false;
    bool testing_ = false;
    bool hostOnline_ = false;
    ThemeStore* themes_ = nullptr;
    Updater updater_;
    QTimer hostTimer_;
    Json hostState_ = Json::object();
    ConnectionPhase phase_ = ConnectionPhase::Ready;

    /// <summary>把异常显示在操作区域，不吞掉配置读取或保存失败。</summary>
    bool fail(const std::exception& error) {
        notice_ = QString::fromUtf8(error.what()); noticeError_ = true;
        emit stateChanged(); return false;
    }
    /// <summary>只把后台快照映射为界面状态，设置窗口不持有 Codex 连接。</summary>
    void readState(const Json& state) {
        hostState_ = state; hostOnline_ = true;
        running_ = state.value("connected", false);
        status_ = QString::fromStdString(state.value("connectionMessage", "尚未连接 Codex"));
        phase_ = running_ ? ConnectionPhase::Applied : ConnectionPhase::Ready;
        emit stateChanged();
    }
    /// <summary>发送操作后读取结果；网络应用由后台异步完成，界面只显示实际状态。</summary>
    bool command(const char* operation) {
        if (testing_) return true;
        try {
            Json result = HostRequest({{"command", operation}});
            if (result.contains("state")) readState(result["state"]);
            if (!result.value("ok", false)) throw std::runtime_error(result.value("message", "后台操作未完成"));
            notice_.clear(); noticeError_ = false; emit stateChanged(); return true;
        } catch (const std::exception& error) { return fail(error); }
    }
    /// <summary>草稿保存后启动等待进程，再正常退出后台与窗口；任一步失败都恢复启动器。</summary>
    void finishUpdate() {
        if (testing_) { updater_.reportError(QStringLiteral("检查模式不替换真实程序")); return; }
        if (!saveDraft() || (themes_ && !themes_->saveDraft())) {
            updater_.reportError(QStringLiteral("草稿保存失败，请修复后重试更新")); return;
        }
        DWORD hostPid = 0;
        try { HostRequest({{"command", "getState"}}, 2000, &hostPid); }
        catch (const std::exception& error) { updater_.reportError(QString::fromUtf8(error.what())); return; }
        if (!updater_.install()) return;
        const std::wstring target = updater_.launcherPath().toStdWString();
        std::wstring commandLine = L"\"" + target + L"\" --wait-for-exit " + std::to_wstring(GetCurrentProcessId())
            + L" " + std::to_wstring(hostPid) + L" --data-root \"" + updater_.dataRoot().toStdWString() + L"\"";
        STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
        if (!CreateProcessW(target.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
            updater_.rollback(QStringLiteral("无法启动新版，已保留当前窗口")); return;
        }
        NativeHandle handle(process.hProcess), thread(process.hThread);
        try {
            const auto response = HostRequest({{"command", "exit"}});
            if (!response.value("ok", false)) throw std::runtime_error("后台拒绝退出，更新未完成");
        } catch (const std::exception& error) {
            TerminateProcess(handle, 1); WaitForSingleObject(handle, 5000);
            updater_.rollback(QString::fromUtf8(error.what())); return;
        }
        hostTimer_.stop(); closing_ = true; emit stateChanged(); emit readyToClose();
    }
public:
    /// <summary>加载气泡方案，界面打开期间才低频读取后台状态。</summary>
    explicit Controller(bool testing, ThemeStore* themes = nullptr, QObject* parent = nullptr)
        : QObject(parent), testing_(testing), themes_(themes), updater_(QString::fromStdWString(toolDirectory.wstring()), this) {
        connect(&updater_, &Updater::readyToInstall, this, &Controller::finishUpdate);
        LoadPresets();
        hostTimer_.setInterval(1000);
        connect(&hostTimer_, &QTimer::timeout, this, &Controller::refreshHost);
        if (!testing_) { hostTimer_.start(); QTimer::singleShot(100, this, &Controller::refreshHost); }
    }

    /// <summary>设置窗口中的手动更新模块，后台不持有网络更新连接。</summary>
    Updater* updater() { return &updater_; }

    /// <summary>预览按 Codex 实际窗口比例裁切，屏幕缩放使用同一比例，无需界面另建连接。</summary>
    double viewportAspect() const {
        const double width = hostState_.value("viewportWidth", 0), height = hostState_.value("viewportHeight", 0);
        return width > 0 && height > 0 ? width / height : 16.0 / 9.0;
    }
    /// <summary>界面偏好独立存储，不改写主题、气泡配置；检查进程使用自己的数据目录。</summary>
    QString uiSettingsPath() const { return QUrl::fromLocalFile(QString::fromStdWString((toolDirectory / L"界面设置.ini").wstring())).toString(); }

    QVariantMap settings() const {
        return QJsonDocument::fromJson(QByteArray::fromStdString(editingConfig.dump())).toVariant().toMap();
    }
    QVariantList presetList() const {
        QVariantList list;
        for (const auto& item : presets) list.append(QVariantMap{{"name", QString::fromStdWString(item.name)},
            {"builtIn", item.builtIn}, {"id", QString::fromStdString(item.id)}});
        return list;
    }
    int selectedIndex() const { return selectedPreset; }
    QString selectedName() const { return QString::fromStdWString(presets.at(selectedPreset).name); }
    bool builtIn() const { return presets.at(selectedPreset).builtIn; }
    bool dirty() const { return editingConfig != presets.at(selectedPreset).config; }
    bool running() const { return running_; }
    bool restoring() const { return false; }
    bool closing() const { return closing_; }
    int phase() const { return static_cast<int>(phase_); }
    QString statusText() const { return status_; }
    QString notice() const { return notice_; }
    bool noticeError() const { return noticeError_; }
    bool hostOnline() const { return hostOnline_; }
    QString themeStatus() const { return QString::fromStdString(hostState_.value("themeMessage", "尚未应用主题")); }
    /// <summary>当前宠物的小尺寸静止首帧，设置进程不另建调试连接或读取用户配置。</summary>
    QString petPreviewUrl() const { return QString::fromStdString(hostState_.value("petPreviewUrl", "")); }
    QString petStatus() const { return QString::fromStdString(hostState_.value("petMessage", "尚未应用气泡")); }

    /// <summary>后台未启动时保持界面可操作，不在界面中反复重启后台或 Codex。</summary>
    Q_INVOKABLE void refreshHost() {
        if (testing_ || closing_) return;
        try { Json result = HostRequest({{"command", "getState"}}, 200); readState(result.at("state")); }
        catch (const std::exception&) {
            if (!hostOnline_ && status_ == QStringLiteral("外观后台尚未就绪")) return;
            hostOnline_ = false; running_ = false; status_ = QStringLiteral("外观后台尚未就绪"); emit stateChanged();
        }
    }
    Q_INVOKABLE bool connectCodex() { return command("connect"); }

    /// <summary>切换功能页时清除上一次表单操作反馈，连接状态仍由共享状态栏展示。</summary>
    Q_INVOKABLE void clearNotice() {
        notice_.clear(); noticeError_ = false; emit stateChanged();
    }

    /// <summary>根据当前窗口实际像素准备主题快照，再交给后台独立应用。</summary>
    Q_INVOKABLE bool applyTheme() {
        if (!themes_) return false;
        int width = hostState_.value("viewportWidth", 0), height = hostState_.value("viewportHeight", 0);
        if (width <= 0 || height <= 0) {
            QScreen* screen = QGuiApplication::primaryScreen();
            width = screen ? qRound(screen->size().width() * screen->devicePixelRatio()) : 2560;
            height = screen ? qRound(screen->size().height() * screen->devicePixelRatio()) : 1440;
        }
        if (!themes_->preparePayload(width, height)) return false;
        return command("applyTheme");
    }
    Q_INVOKABLE bool restoreTheme() { return command("restoreTheme"); }
    Q_INVOKABLE void quitHost() {
        if (!saveDraft() || (themes_ && !themes_->saveDraft())) { emit closeSaveFailed(); return; }
        if (command("exit")) { closing_ = true; emit stateChanged(); emit readyToClose(); }
    }

    /// <summary>只接收已存在的字段，每次输入先按旧版规则验证，再更新预览。</summary>
    Q_INVOKABLE bool setField(const QString& key, const QVariant& value) {
        try {
            std::string name = key.toStdString();
            if (!editingConfig.contains(name)) throw std::runtime_error("无法识别这个外观字段");
            Json candidate = editingConfig;
            if (name == "resizeWidth") candidate[name] = value.toBool();
            else if (name.find("Color") != std::string::npos) candidate[name] = value.toString().toUpper().toStdString();
            else {
                bool ok = false; double number = value.toDouble(&ok);
                if (!ok) throw std::runtime_error("请输入有效数字");
                candidate[name] = number;
            }
            ValidateStyle(candidate);
            editingConfig = candidate;
            notice_.clear(); noticeError_ = false;
            emit settingsChanged(); emit stateChanged(); return true;
        } catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>切换前明确处理未保存修改，落盘失败时回到原来的编辑状态。</summary>
    Q_INVOKABLE bool selectPreset(int index, bool discard = false) {
        try {
            if (index < 0 || index >= static_cast<int>(presets.size())) throw std::runtime_error("选中的方案已不存在");
            if (dirty() && !discard) throw std::runtime_error("请先保存或放弃当前修改");
            int previous = selectedPreset; Json draft = editingConfig;
            selectedPreset = index; editingConfig = presets.at(index).config;
            try { SavePresets(); } catch (...) { selectedPreset = previous; editingConfig = draft; throw; }
            notice_.clear(); noticeError_ = false;
            emit settingsChanged(); emit stateChanged(); return true;
        } catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>复用原有覆盖、另存和重复名称检查，不修改正在应用的工作配置。</summary>
    Q_INVOKABLE bool savePreset(const QString& name, bool create) {
        try {
            SaveStylePreset(editingConfig, name.trimmed().toStdWString(), create);
            notice_ = QStringLiteral("方案已保存"); noticeError_ = false;
            emit settingsChanged(); emit stateChanged(); return true;
        } catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>内置方案不可删除，删除自定义方案后回到首个模板。</summary>
    Q_INVOKABLE bool removePreset() {
        try {
            DeleteStylePreset();
            notice_ = QStringLiteral("方案已删除"); noticeError_ = false;
            emit settingsChanged(); emit stateChanged(); return true;
        } catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>单独保存编辑草稿，保留“尚未应用”和“尚未覆盖方案”的区别。</summary>
    Q_INVOKABLE bool saveDraft() {
        try { ValidateStyle(editingConfig); SavePresets(); return true; }
        catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>原子写入气泡工作配置后通知独立后台应用，检查模式不连接真实 Codex。</summary>
    Q_INVOKABLE bool apply() {
        try {
            if (restoring()) throw std::runtime_error("正在恢复原样，请稍后重新连接");
            ValidateStyle(editingConfig); SavePresets();
            WriteJson(toolDirectory / L"样式配置.json", editingConfig);
            notice_.clear(); noticeError_ = false;
            return command("applyPet");
        } catch (const std::exception& error) { return fail(error); }
    }

    /// <summary>通知后台单独撤销气泡注入及对齐观察器，保留主题。</summary>
    Q_INVOKABLE void restore() {
        command("restorePet");
    }

    /// <summary>打开原有连接日志，技术细节不挤占设置区域。</summary>
    Q_INVOKABLE void openLog() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString((toolDirectory / L"连接日志.txt").wstring())));
    }

    /// <summary>保存草稿后只结束设置进程，后台和已应用的外观继续运行。</summary>
    Q_INVOKABLE void requestClose(bool discard = false) {
        if (closing_) return;
        if (!discard && (!saveDraft() || (themes_ && !themes_->saveDraft()))) { emit closeSaveFailed(); return; }
        closing_ = true; hostTimer_.stop();
        emit stateChanged(); emit readyToClose();
    }
signals:
    void settingsChanged();
    void stateChanged();
    void readyToClose();
    void closeSaveFailed();
};
