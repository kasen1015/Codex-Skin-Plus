// 更新回归只写入显式指定的隔离目录，不关闭真实后台或启动真实 Codex。
#include "../updater.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QThread>
#include <windows.h>
#include <iostream>

/// <summary>检查版本筛选、完整性校验、原子替换及可选的真实 GitHub 下载与解包流程。</summary>
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv); app.setApplicationVersion("0.0.0");
    try {
        const auto arguments = app.arguments();
        const int directoryIndex = arguments.indexOf("--data-dir");
        if (directoryIndex < 0 || directoryIndex + 1 >= arguments.size()) return 2;
        const QString directory = QFileInfo(arguments[directoryIndex + 1]).absoluteFilePath();
        QDir().mkpath(directory + "/settings");
        const auto require = [](bool value, const char* message) { if (!value) throw std::runtime_error(message); };
        const auto write = [&](const QString& path, const QByteArray& data) {
            QSaveFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit(), "测试文件写入失败");
        };
        QJsonObject asset{{"name", "Codex-Skin-Plus.exe"}, {"size", 5},
            {"digest", "sha256:2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
            {"browser_download_url", "https://github.com/kasen1015/Codex-Skin-Plus/releases/download/v4.2.1/Codex-Skin-Plus.exe"}};
        QJsonObject release{{"tag_name", "v4.2.1"}, {"draft", false}, {"prerelease", false}, {"assets", QJsonArray{asset}}};
        auto parsed = Updater::parseRelease(release);
        require(parsed.version == "4.2.1" && parsed.size == 5, "正式版本解析错误");
        for (const QString& invalid : {QString("draft"), QString("prerelease"), QString("tag"), QString("url"), QString("digest"), QString("size"), QString("missing")}) {
            auto bad = release; auto item = asset;
            if (invalid == "draft" || invalid == "prerelease") bad[invalid] = true;
            if (invalid == "tag") bad["tag_name"] = "v4.2.1-beta";
            if (invalid == "url") item["browser_download_url"] = "https://github.com/other/project/releases/download/v4.2.1/Codex-Skin-Plus.exe";
            if (invalid == "digest") item["digest"] = "";
            if (invalid == "size") item["size"] = -5;
            bad["assets"] = invalid == "missing" ? QJsonArray{} : QJsonArray{item};
            bool rejected = false; try { Updater::parseRelease(bad); } catch (...) { rejected = true; }
            require(rejected, "错误发布信息没有被拒绝");
        }
        const QString input = directory + "/download.exe", target = directory + "/旧版启动器.exe";
        write(input, "hello"); require(Updater::verifyFile(input, parsed), "正确摘要被拒绝");
        write(input, "hellx"); require(!Updater::verifyFile(input, parsed), "同长度损坏文件未被识别");
        write(input, "hell"); require(!Updater::verifyFile(input, parsed), "截断文件未被识别");
        write(input, "hello"); write(target, "previous");
        HANDLE lock = CreateFileW(reinterpret_cast<LPCWSTR>(target.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        require(lock != INVALID_HANDLE_VALUE, "无法建立文件占用场景");
        const bool replacedLocked = Updater::copyAtomically(input, target); CloseHandle(lock);
        require(!replacedLocked, "被占用的旧启动器不应被替换");
        QFile before(target); require(before.open(QIODevice::ReadOnly) && before.readAll() == "previous", "替换失败损坏了旧启动器"); before.close();
        require(Updater::copyAtomically(input, target) && Updater::verifyFile(target, parsed), "解除占用后无法更新");
        Updater updater(directory + "/settings"); updater.check(); updater.cancel();
        require(!updater.busy() && !updater.canCancel() && !updater.canUpdate(), "取消检查后仍占用更新状态");
        std::cout << "版本、地址、摘要、损坏包、占用回退、中文路径及取消回归通过" << std::endl;
        if (!arguments.contains("--live")) return 0;
        const int launcherIndex = arguments.indexOf("--launcher");
        require(launcherIndex >= 0 && launcherIndex + 1 < arguments.size(), "缺少隔离启动器");
        const QString launcher = QFileInfo(arguments[launcherIndex + 1]).absoluteFilePath();
        const QString location = QCoreApplication::applicationDirPath() + "/launcher-location.txt";
        require(!QFileInfo::exists(location), "隔离测试目录中已有启动记录，请换一个测试程序目录");
        QFile oldLauncher(launcher); require(oldLauncher.open(QIODevice::Append), "无法准备旧版回退场景");
        oldLauncher.write("old-release-fixture"); oldLauncher.close();
        const auto fileHash = [&](const QString& path) {
            QFile file(path); require(file.open(QIODevice::ReadOnly), "无法读取检查文件");
            QCryptographicHash hash(QCryptographicHash::Sha256); require(hash.addData(&file), "检查摘要失败"); return hash.result();
        };
        const QByteArray oldHash = fileHash(launcher);
        write(location, launcher.toUtf8());
        struct RemoveLocation { QString path; ~RemoveLocation() { QFile::remove(path); } } cleanup{location};
        QEventLoop loop; bool ready = false, started = false;
        QObject::connect(&updater, &Updater::readyToInstall, &loop, [&] { ready = true; loop.quit(); });
        QObject::connect(&updater, &Updater::changed, &loop, [&] {
            if (updater.error()) { loop.quit(); return; }
            if (updater.canUpdate() && !started) { started = true; QTimer::singleShot(0, &updater, &Updater::download); }
        });
        QTimer::singleShot(300000, &loop, &QEventLoop::quit);
        updater.check(); loop.exec(); require(ready, updater.status().toUtf8().constData());
        require(updater.install(), updater.status().toUtf8().constData());
        const QString backup = directory + "/updates/" + updater.latestVersion() + "/previous.exe";
        require(QFileInfo::exists(backup) && fileHash(backup) == oldHash, "更新未保留旧启动器备份");
        HANDLE rollbackLock = CreateFileW(reinterpret_cast<LPCWSTR>(launcher.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        require(rollbackLock != INVALID_HANDLE_VALUE, "无法建立回退占用场景");
        updater.rollback(QStringLiteral("回退检查")); CloseHandle(rollbackLock);
        require(updater.error() && fileHash(launcher) != oldHash, "占用场景没有触发回退失败");
        require(updater.install() && fileHash(backup) == oldHash, "回退失败后的重试覆盖了旧版备份");
        const QString stub = QCoreApplication::applicationDirPath() + "/CodexUpdateWaitStub.exe";
        const QString ui = directory + "/CodexPetStyle.exe", host = directory + "/CodexAppearanceHost.exe";
        QFile::remove(ui); QFile::remove(host); require(QFile::copy(stub, ui) && QFile::copy(stub, host), "等待进程测试程序准备失败");
        QProcess oldUi, oldHost; oldUi.start(ui); oldHost.start(host);
        require(oldUi.waitForStarted() && oldHost.waitForStarted(), "等待进程无法启动");
        QElapsedTimer elapsed; elapsed.start(); QProcess bootstrap;
        const int handoffIndex = arguments.indexOf("--handoff-package");
        const QString handoff = handoffIndex >= 0 && handoffIndex + 1 < arguments.size() ? arguments[handoffIndex + 1] : launcher;
        bootstrap.start(handoff, {"--wait-for-exit", QString::number(oldUi.processId()), QString::number(oldHost.processId()), "--prepare-only", directory});
        require(bootstrap.waitForFinished(90000) && bootstrap.exitCode() == 0 && elapsed.elapsed() >= 400, "新版没有等待旧进程退出或解包检查失败");
        require(QDir(directory + "/runtime").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() > 0, "新版运行目录未生成");
        std::cout << "真实 GitHub 检查、下载、校验、解包、原地替换与等待旧进程退出回归通过" << std::endl;
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << std::endl; return 1; }
}
