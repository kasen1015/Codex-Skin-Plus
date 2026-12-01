#pragma once
#include <QObject>
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QNetworkProxyFactory>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QVersionNumber>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QProcess>
#include <QTimer>
#include <QSslSocket>
#include <memory>
#include <stdexcept>

/// <summary>来自本仓库正式发布的安装包信息；校验后才允许下载执行。</summary>
struct UpdateRelease {
    QString version; ///< 正式版本号，不含标签前缀。
    QUrl url; ///< 本仓库的单文件程序下载地址。
    qint64 size = 0; ///< GitHub 公布的文件字节数。
    QByteArray sha256; ///< GitHub 公布的 SHA256，小写十六进制。
};

/// <summary>仅设置窗口打开且用户主动操作时联网；下载、解包与后台常驻相互独立。</summary>
class Updater : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool error READ error NOTIFY changed)
    Q_PROPERTY(bool canUpdate READ canUpdate NOTIFY changed)
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    QNetworkAccessManager network_;
    QNetworkReply* reply_ = nullptr;
    QProcess preparation_;
    QTimer preparationTimeout_;
    std::unique_ptr<QSaveFile> download_;
    UpdateRelease release_;
    QString root_, launcher_, downloaded_, backup_;
    QString status_ = QStringLiteral("点击检查更新");
    QByteArray metadata_;
    qint64 received_ = 0;
    double progress_ = -1;
    bool error_ = false;
    bool busy_ = false, available_ = false, preparing_ = false, prepared_ = false;

    /// <summary>统一结束失败操作，旧启动文件和当前后台继续保留。</summary>
    void fail(const QString& message) {
        download_.reset(); error_ = true; busy_ = false; preparing_ = false; progress_ = -1;
        status_ = message; emit changed();
    }

    /// <summary>下载前限定 HTTPS 和重定向方向，保持 Windows 原生 TLS 校验。</summary>
    QNetworkRequest request(const QUrl& url) const {
        QNetworkRequest result(url);
        result.setHeader(QNetworkRequest::UserAgentHeader, "Codex-Skin-Plus/" + currentVersion());
        result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        result.setTransferTimeout(30000);
        return result;
    }

    /// <summary>分段写文件并限制长度，取消、磁盘不足或超长响应均不会留下可执行的半包。</summary>
    void receiveDownload() {
        if (!reply_ || !download_) return;
        const QByteArray bytes = reply_->readAll();
        received_ += bytes.size();
        if (received_ > release_.size || download_->write(bytes) != bytes.size()) {
            const QString error = received_ > release_.size ? QStringLiteral("安装包长度异常，已停止下载") : QStringLiteral("无法保存安装包，请检查磁盘空间");
            auto reply = reply_; reply_ = nullptr; reply->abort(); reply->deleteLater(); fail(error);
        }
    }

public:
    /// <summary>更新缓存与配置分开存储，只有解包检查通过后才通知界面保存并重启。</summary>
    explicit Updater(const QString& settingsDirectory, QObject* parent = nullptr)
        : QObject(parent), root_(QFileInfo(settingsDirectory).absolutePath()) {
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        preparationTimeout_.setSingleShot(true); preparationTimeout_.setInterval(70000);
        connect(&preparationTimeout_, &QTimer::timeout, this, [this] {
            preparation_.kill(); fail(QStringLiteral("准备更新超时，请重试"));
        });
        connect(&preparation_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) { preparationTimeout_.stop(); fail(QStringLiteral("无法启动安装包，请检查文件访问权限")); }
        });
        connect(&preparation_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exit) {
                preparationTimeout_.stop();
                if (!preparing_) return;
                preparing_ = false;
                if (exit != QProcess::NormalExit || code != 0) { fail(QStringLiteral("安装包解压检查失败，当前版本已保留")); return; }
                prepared_ = true; busy_ = false; status_ = QStringLiteral("正在保存设置并更新"); emit changed(); emit readyToInstall();
            });
    }

    /// <summary>窗口销毁时只停止自己的下载和解包检查，不结束 Codex 或已运行的后台。</summary>
    ~Updater() override {
        if (reply_) { reply_->disconnect(this); reply_->abort(); }
        if (preparation_.state() != QProcess::NotRunning) { preparation_.kill(); preparation_.waitForFinished(3000); }
    }

    QString currentVersion() const { return QCoreApplication::applicationVersion(); }
    QString latestVersion() const { return release_.version; }
    QString status() const { return status_; }
    bool busy() const { return busy_; }
    bool error() const { return error_; }
    bool canUpdate() const { return available_ && !busy_; }
    bool canCancel() const { return reply_ != nullptr; }
    double progress() const { return progress_; }
    QString launcherPath() const { return launcher_; }
    QString dataRoot() const { return root_; }

    /// <summary>只接受本仓库的正式 exe 及可信摘要，拒绝预发布、错误资产和无摘要安装包。</summary>
    static UpdateRelease parseRelease(const QJsonObject& value) {
        const QString tag = value.value("tag_name").toString();
        if (value.value("draft").toBool() || value.value("prerelease").toBool()
            || !QRegularExpression("^v[0-9]+\\.[0-9]+\\.[0-9]+$").match(tag).hasMatch())
            throw std::runtime_error("GitHub 返回的正式版本信息无效");
        for (const auto asset : value.value("assets").toArray()) {
            const auto item = asset.toObject();
            if (item.value("name").toString() != "Codex-Skin-Plus.exe") continue;
            const QString url = item.value("browser_download_url").toString();
            const QString expected = "https://github.com/kasen1015/Codex-Skin-Plus/releases/download/" + tag + "/Codex-Skin-Plus.exe";
            const QString digest = item.value("digest").toString();
            const qint64 size = item.value("size").toInteger();
            if (url != expected || size <= 0 || size > 512LL * 1024 * 1024
                || !QRegularExpression("^sha256:[0-9a-f]{64}$").match(digest).hasMatch())
                throw std::runtime_error("安装包地址、大小或 SHA256 信息无效");
            return {tag.mid(1), QUrl(url), size, digest.mid(7).toLatin1()};
        }
        throw std::runtime_error("最新版本没有提供单文件安装包");
    }

    /// <summary>对实际落盘字节核对长度和摘要，截断或被改动的文件不能进入安装流程。</summary>
    static bool verifyFile(const QString& path, const UpdateRelease& release) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() != release.size) return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        return hash.addData(&file) && hash.result().toHex() == release.sha256;
    }

    /// <summary>先完整写入临时文件，再原子替换启动器；失败时保留原文件。</summary>
    static bool copyAtomically(const QString& source, const QString& destination) {
        QFile input(source); QSaveFile output(destination);
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) return false;
        while (!input.atEnd()) {
            const QByteArray block = input.read(1024 * 1024);
            if (input.error() != QFile::NoError || output.write(block) != block.size()) return false;
        }
        return output.commit();
    }

    /// <summary>主动检查 GitHub 最新正式版，不在启动或后台空闲期间自动轮询。</summary>
    Q_INVOKABLE void check() {
        if (busy_) return;
        error_ = false; available_ = false; prepared_ = false; release_ = {}; metadata_.clear(); progress_ = -1;
        QFile location(QCoreApplication::applicationDirPath() + "/launcher-location.txt");
        launcher_.clear();
        if (location.open(QIODevice::ReadOnly)) launcher_ = QString::fromUtf8(location.read(32768)).trimmed();
        busy_ = true; status_ = QStringLiteral("正在检查 GitHub 最新版本…"); emit changed();
        QSslSocket::setActiveBackend("schannel");
        auto r = network_.get(request(QUrl("https://api.github.com/repos/kasen1015/Codex-Skin-Plus/releases/latest"))); reply_ = r; emit changed();
        connect(r, &QNetworkReply::readyRead, this, [this, r] {
            if (reply_ != r) return;
            metadata_ += r->readAll();
            if (metadata_.size() > 2 * 1024 * 1024) r->abort();
        });
        connect(r, &QNetworkReply::finished, this, [this, r] {
            r->deleteLater(); if (reply_ != r) return;
            reply_ = nullptr; metadata_ += r->readAll();
            if (r->error() != QNetworkReply::NoError) { fail(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 403
                ? QStringLiteral("GitHub 暂时限制请求，请稍后重试") : QStringLiteral("无法连接 GitHub，请检查网络后重试")); return; }
            try {
                QJsonParseError error; const auto json = QJsonDocument::fromJson(metadata_, &error);
                if (error.error != QJsonParseError::NoError || !json.isObject()) throw std::runtime_error("GitHub 返回的版本信息无法读取");
                release_ = parseRelease(json.object());
                available_ = QVersionNumber::fromString(release_.version) > QVersionNumber::fromString(currentVersion());
                busy_ = false; status_ = available_ ? QStringLiteral("有新版本可用") : QStringLiteral("当前已是最新版本"); emit changed();
            } catch (const std::exception& e) { fail(QString::fromUtf8(e.what())); }
        });
    }

    /// <summary>下载并验证安装包，再用独立解包模式预备新版；此时不关闭任何旧进程。</summary>
    Q_INVOKABLE void download() {
        if (!canUpdate()) return;
        if (prepared_) { emit readyToInstall(); return; }
        if (launcher_.isEmpty() || !QFileInfo(launcher_).isFile() || !launcher_.endsWith(".exe", Qt::CaseInsensitive)) {
            fail(QStringLiteral("未找到单文件启动器，请从 Codex-Skin-Plus.exe 打开软件后重试")); return;
        }
        const QString directory = root_ + "/updates/" + release_.version;
        if (!QDir().mkpath(directory)) { fail(QStringLiteral("无法创建更新缓存目录")); return; }
        downloaded_ = directory + "/Codex-Skin-Plus.exe";
        download_ = std::make_unique<QSaveFile>(downloaded_);
        if (!download_->open(QIODevice::WriteOnly)) { fail(QStringLiteral("无法创建安装包文件")); return; }
        error_ = false; received_ = 0; progress_ = 0; busy_ = true; status_ = QStringLiteral("正在下载安装包…"); emit changed();
        auto r = network_.get(request(release_.url)); reply_ = r; emit changed();
        connect(r, &QNetworkReply::readyRead, this, &Updater::receiveDownload);
        connect(r, &QNetworkReply::downloadProgress, this, [this, r](qint64 done, qint64) {
            if (reply_ == r) { progress_ = qMin(1.0, double(done) / release_.size); emit changed(); }
        });
        connect(r, &QNetworkReply::finished, this, [this, r] {
            r->deleteLater(); if (reply_ != r) return;
            receiveDownload(); if (reply_ != r) return; reply_ = nullptr;
            if (r->error() != QNetworkReply::NoError) { fail(QStringLiteral("下载未完成，当前版本已保留，请重试")); return; }
            if (!download_->commit()) { fail(QStringLiteral("保存安装包失败，当前版本已保留")); return; }
            download_.reset();
            if (!verifyFile(downloaded_, release_)) { QFile::remove(downloaded_); fail(QStringLiteral("安装包校验失败，当前版本已保留，请重新下载")); return; }
            preparing_ = true; progress_ = -1; status_ = QStringLiteral("正在准备新版程序…"); emit changed();
            preparation_.start(downloaded_, {"--prepare-only", root_}); preparationTimeout_.start();
        });
    }

    /// <summary>取消当前网络操作，暂存文件由 QSaveFile 丢弃。</summary>
    Q_INVOKABLE void cancel() {
        if (!reply_) return;
        auto r = reply_; reply_ = nullptr; r->abort(); r->deleteLater(); fail(QStringLiteral("已取消更新"));
    }

    /// <summary>配置保存成功后才替换源 exe，保留一份上版备份供启动交接失败时恢复。</summary>
    bool install() {
        if (!prepared_ || !verifyFile(downloaded_, release_)) { prepared_ = false; fail(QStringLiteral("安装包校验失败，请重新检查更新")); return false; }
        // 同一目标版本只备份一次，回退失败后重试也不能用新版覆盖唯一的旧版备份。
        backup_ = QFileInfo(downloaded_).absolutePath() + "/previous.exe";
        const bool hasBackup = QFileInfo(backup_).exists();
        if ((hasBackup && (!QFileInfo(backup_).isFile() || QFileInfo(backup_).size() <= 0))
            || (!hasBackup && !copyAtomically(launcher_, backup_)) || !copyAtomically(downloaded_, launcher_)) {
            fail(QStringLiteral("无法替换启动文件，请检查目录权限；当前版本已保留")); return false;
        }
        busy_ = true; status_ = QStringLiteral("正在重启换肤工具…"); emit changed(); return true;
    }

    /// <summary>启动交接失败时恢复原启动器，让当前界面仍可继续工作。</summary>
    void rollback(const QString& reason) {
        const bool restored = !backup_.isEmpty() && copyAtomically(backup_, launcher_);
        fail(restored ? reason : reason + QStringLiteral("；旧版备份位于更新缓存目录"));
    }

    /// <summary>草稿保存失败时停止交接，安装包保留以便修复后重试。</summary>
    void reportError(const QString& reason) { fail(reason); }
signals:
    void changed();
    void readyToInstall();
};
