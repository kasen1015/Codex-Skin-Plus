#define CODEX_APPEARANCE_HOST_LOCK_TESTS
#include "../host_engine.hpp"
#include <QCoreApplication>
#include <QLockFile>
#include <iostream>

/// <summary>直接验证原生回滚与真实 Qt 发布锁的互操作，全程不创建后台、不连接 Codex。</summary>
struct HostRuntimeLockChecks {
    /// <summary>读取落盘的小索引，检查实际数据而非仅检查返回值。</summary>
    static Json Read(const fs::path& directory) {
        std::ifstream input(directory / L"theme-runtime.json", std::ios::binary);
        return Json::parse(input);
    }

    /// <summary>失败立即中止，保留当前夹具供定位，不删除任何测试目录。</summary>
    static void Check(bool success, const char* message) {
        if (!success) throw std::runtime_error(message);
    }

    /// <summary>覆盖条件回写、Qt 先持锁、原生先持锁和超时后资源释放。</summary>
    static void Run(const fs::path& directory) {
        fs::create_directories(directory);
        const fs::path runtime = directory / L"theme-runtime.json";
        const fs::path lockFile = directory / L"theme-runtime.lock";
        const Json previous{{"revision", "verified-forest-evening"}, {"themeName", "森林晚光"}, {"payloadFile", "theme-cache/verified-forest-evening/theme.js"}};
        const Json rejected{{"revision", "rejected-mountain-dusk"}, {"themeName", "山间暮色"}, {"payloadFile", "theme-cache/rejected-mountain-dusk/theme.js"}};
        const Json newer{{"revision", "confirmed-lakeside-morning"}, {"themeName", "湖畔晨光"}, {"payloadFile", "theme-cache/confirmed-lakeside-morning/theme.js"}};
        const std::string rejectedRevision = rejected.at("revision").get<std::string>();
        fs::file_time_type modified{};

        WriteJson(runtime, rejected);
        Check(AppearanceEngine::PublishRollbackIndex(directory, previous, rejectedRevision, modified), "失败修订相同时没有回写上次主题");
        Check(Read(directory) == previous && modified == fs::last_write_time(runtime), "条件回写后的实际索引或时间戳不符");
        Check(!fs::exists(lockFile), "原生发布完成后遗留锁文件");

        WriteJson(runtime, newer);
        auto newerTime = fs::last_write_time(runtime);
        Check(!AppearanceEngine::PublishRollbackIndex(directory, previous, rejectedRevision, modified), "后来确认的新修订没有阻止旧回滚");
        Check(Read(directory) == newer && fs::last_write_time(runtime) == newerTime, "旧回滚改动了后来确认的小索引");

        // Qt 正在发布时原生回滚必须等待，并在取得锁后重新核对修订。
        WriteJson(runtime, rejected);
        QLockFile publisher(QString::fromStdWString(lockFile.wstring()));
        Check(publisher.tryLock(1000), "无法建立 Qt 发布竞争夹具");
        std::atomic<bool> started{false}, finished{false};
        bool published = true;
        std::exception_ptr failure;
        std::thread native([&] {
            started = true;
            try { published = AppearanceEngine::PublishRollbackIndex(directory, previous, rejectedRevision, modified); }
            catch (...) { failure = std::current_exception(); }
            finished = true;
        });
        try {
            auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            while (!started && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            Check(started, "原生竞争线程没有按时开始");
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            Check(!finished, "原生回滚越过了 Qt 正持有的发布锁");
            WriteJson(runtime, newer);
            publisher.unlock();
            native.join();
        } catch (...) {
            publisher.unlock();
            native.join();
            throw;
        }
        if (failure) std::rethrow_exception(failure);
        Check(!published && Read(directory) == newer, "等待 Qt 发布后仍覆盖了用户新修订");

        // 反向争锁使用真实 QLockFile，确认文件名、独占方式及自动删除均兼容。
        QLockFile qtAfterNative(QString::fromStdWString(lockFile.wstring()));
        {
            AppearanceEngine::ThemePublicationLock nativeLock(directory);
            Check(!qtAfterNative.tryLock(150), "Qt 发布器越过了原生发布锁");
        }
        Check(!fs::exists(lockFile), "原生独占锁关闭后未自动删除");
        Check(qtAfterNative.tryLock(1000), "原生释放后 Qt 仍无法获得发布锁");
        qtAfterNative.unlock();

        // 原生最长只等待两秒，超时不能删除 Qt 锁或覆盖小索引。
        QLockFile held(QString::fromStdWString(lockFile.wstring()));
        Check(held.tryLock(1000), "无法建立发布锁超时夹具");
        auto startedAt = std::chrono::steady_clock::now();
        bool timedOut = false;
        try { AppearanceEngine::PublishRollbackIndex(directory, previous, rejectedRevision, modified); }
        catch (const std::exception& error) { timedOut = std::string(error.what()).find("发布锁超时") != std::string::npos; }
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startedAt).count();
        Check(timedOut && elapsed >= 1800 && elapsed < 3500, "原生发布锁没有按两秒期限退出");
        Check(Read(directory) == newer && fs::exists(lockFile), "超时后改动了新索引或删除了 Qt 锁");
        held.unlock();
        Check(!fs::exists(lockFile), "Qt 释放后遗留测试锁文件");
    }
};

/// <summary>只接受 .codex-tmp 内的隔离输出位置，不读取或修改真实用户设置。</summary>
int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    try {
        const auto arguments = app.arguments();
        int index = arguments.indexOf("--data-dir");
        if (index < 0 || index + 1 >= arguments.size()) throw std::runtime_error("必须提供隔离 --data-dir");
        fs::path root = fs::absolute(fs::path(arguments.at(index + 1).toStdWString())).lexically_normal();
        bool temporary = false;
        for (const fs::path& part : root) if (_wcsicmp(part.c_str(), L".codex-tmp") == 0) temporary = true;
        if (!temporary) throw std::runtime_error("回归输出必须位于项目 .codex-tmp 内");
        fs::path directory = root / (L"native-qt-lock-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        HostRuntimeLockChecks::Run(directory);
        std::cout << Json{{"passed", true}, {"qtInterop", true}, {"newerRevisionPreserved", true}, {"timeoutBounded", true}, {"dataDirectory", Utf8(directory.wstring())}}.dump() << std::endl;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << std::endl;
        return 1;
    }
}
