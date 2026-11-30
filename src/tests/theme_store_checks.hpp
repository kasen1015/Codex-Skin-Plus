#pragma once
#include "../theme_store.hpp"
#include "../vendor/miniz/miniz.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDebug>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QLockFile>
#include <atomic>
#include <chrono>
#include <thread>

// 所有写入均位于调用方提供的隔离目录，不触碰旧主题库。
inline bool RunThemeStoreChecks(const QString& root) {
    auto check=[](bool ok,const QString& message){if(!ok)throw message;};
    auto write=[&](const QString& name,const QByteArray& bytes){QDir().mkpath(QFileInfo(name).absolutePath());QFile file(name);check(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size(),QStringLiteral("测试文件写入失败"));};
    auto read=[&](const QString& name){QFile file(name);check(file.open(QIODevice::ReadOnly),QStringLiteral("测试文件读取失败"));return file.readAll();};
    auto json=[](const QJsonObject& value){return QJsonDocument(value).toJson(QJsonDocument::Compact);};
    try {
        const QString data=root+"/中文路径/主题库检查"; QDir().mkpath(data+"/themes/check-base");
        QImage bitmap(640,360,QImage::Format_RGB32);bitmap.fill(QColor("#688354"));QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);check(bitmap.save(&buffer,"PNG"),QStringLiteral("测试图片编码失败"));
        QJsonObject colors;for(const QString& key:QStringList{"background","panel","panelAlt","accent","accentAlt","secondary","highlight","text","muted","line"})colors.insert(key,"#688354");
        QJsonObject source{{"schemaVersion",1},{"id","check-base"},{"name",QStringLiteral("森林晚光")},{"image","background.png"},{"appearance","dark"},{"colors",colors},{"art",QJsonObject{{"focusX",.7},{"focusY",.4},{"safeArea","left"},{"taskMode","ambient"}}}};
        const QByteArray sourceBytes=json(source),css="[data-ds-part=\"sidebar\"] { background-color: var(--ds-theme-color-panel); backdrop-filter: blur(8px); }";
        write(data+"/themes/check-base/theme.json",sourceBytes);write(data+"/themes/check-base/background.png",png);write(data+"/themes/check-base/theme.css",css);write(data+"/theme-library.json",json({{"selectedId","check-base"},{"existingImported",true}}));
        ThemeStore store(data);check(store.themes().size()==1&&store.current().value("name").toString()==QStringLiteral("森林晚光"),QStringLiteral("主题加载失败"));
        check(store.themesDirectoryUrl().isLocalFile() && store.themesDirectoryUrl() == QUrl::fromLocalFile(QDir(data).absoluteFilePath("themes")),
            QStringLiteral("中文路径主题库地址未正确还原"));
        // 背景位置必须能独立保存、重开恢复，并拒绝越界值；原主题包保持不变。
        bool focusAccepted = false;
        check(QMetaObject::invokeMethod(&store, "setImageFocus", Q_RETURN_ARG(bool, focusAccepted), Q_ARG(int, 85), Q_ARG(int, 25)) && focusAccepted,
            QStringLiteral("背景位置设置未实现"));
        check(store.current().value("art").toMap().value("focusX").toDouble() == .85 && store.current().value("art").toMap().value("focusY").toDouble() == .25,
            QStringLiteral("背景位置没有更新预览参数"));
        check(store.save(), QStringLiteral("背景位置保存失败"));
        { ThemeStore reopened(data); check(reopened.current().value("art").toMap().value("focusX").toDouble() == .85 && reopened.current().value("art").toMap().value("focusY").toDouble() == .25,
            QStringLiteral("重开后背景位置丢失")); }
        check(QMetaObject::invokeMethod(&store, "setImageFocus", Q_RETURN_ARG(bool, focusAccepted), Q_ARG(int, -1), Q_ARG(int, 25)) && !focusAccepted,
            QStringLiteral("越界背景位置被接受"));
        check(store.current().value("art").toMap().value("focusX").toDouble() == .85, QStringLiteral("非法背景位置改变了已保存参数"));
        check(QMetaObject::invokeMethod(&store, "setImageFocus", Q_RETURN_ARG(bool, focusAccepted), Q_ARG(int, 70), Q_ARG(int, 40)) && focusAccepted && store.save(),
            QStringLiteral("背景位置恢复失败"));
        check(read(data + "/themes/check-base/theme.json") == sourceBytes, QStringLiteral("位置调整修改了原始主题包"));
        check(store.setColor("accent","#aacc88")&&store.setTransparency(72)&&store.dirty(),QStringLiteral("草稿修改失败"));check(!store.selectTheme("check-base"),QStringLiteral("未保存修改保护失效"));check(store.saveDraft(),QStringLiteral("退出草稿保存失败"));
        {ThemeStore restored(data);check(restored.dirty()&&restored.current().value("transparency").toInt()==72,QStringLiteral("退出草稿恢复失败"));}
        check(store.save()&&!store.dirty(),QStringLiteral("覆盖保存失败"));check(read(data+"/themes/check-base/theme.json")==sourceBytes,QStringLiteral("原主题文件被修改"));
        const bool firstPrepared=store.preparePayload(1280,720);check(firstPrepared,QStringLiteral("载荷准备失败：")+store.notice());const auto runtime=QJsonDocument::fromJson(read(data+"/theme-runtime.json")).object();const auto script=read(data+"/"+runtime.value("payloadFile").toString());
        check(script.contains("__CODEX_DREAM_SKIN_STATE__")&&script.contains("dreamskin-community")&&script.contains("artMetadata")&&script.contains("userTransparency")&&!script.contains("__DREAM_SKIN_"),QStringLiteral("载荷缺少完整模板或主题数据"));
        // 持锁模拟界面正在提交新主题；旧缓存必须等待，再识别并放弃过期结果。
        {
            QLockFile publisher(data + "/theme-runtime.lock");
            check(publisher.tryLock(1000), QStringLiteral("无法创建主题发布竞争夹具"));
            const int before = QDir(data + "/theme-cache").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size();
            std::atomic<bool> finished{false};
            bool rebuilt = false;
            std::thread worker([&] {
                ThemeStore cache(data);
                rebuilt = cache.prepareActivePayload(1408, 792);
                finished.store(true);
            });
            bool waitedForPublisher = false;
            try {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                while (!finished.load() && QDir(data + "/theme-cache").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == before && std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
                waitedForPublisher = !finished.load();
                auto newer = runtime;
                newer.insert("revision", "newer-ui-publication");
                newer.insert("themeName", QStringLiteral("后来确认的主题"));
                write(data + "/theme-runtime.json", json(newer));
            } catch (...) {
                publisher.unlock();
                worker.join();
                throw;
            }
            publisher.unlock();
            worker.join();
            check(waitedForPublisher, QStringLiteral("缓存发布未遵守跨进程主题索引锁"));
            check(rebuilt, QStringLiteral("过期缓存未成功退出"));
            check(QJsonDocument::fromJson(read(data + "/theme-runtime.json")).object().value("revision") == "newer-ui-publication", QStringLiteral("旧缓存结果覆盖了后来确认的新主题"));
            write(data + "/theme-runtime.json", json(runtime));
        }

        // 自动主题不能把补齐的默认颜色误当成作者显式指定的颜色。
        {
            const QString normalization = data + "/字段规范化";
            auto automatic = source;
            automatic.insert("id", "auto-check");
            automatic.insert("name", QStringLiteral("自动配色"));
            automatic.insert("tagline", "   ");
            automatic.remove("colors");
            automatic.remove("appearance");
            automatic.remove("art");
            write(normalization + "/themes/auto-check/theme.json", json(automatic));
            write(normalization + "/themes/auto-check/background.png", png);
            write(normalization + "/theme-library.json", json({{"selectedId", "auto-check"}, {"existingImported", true}}));
            ThemeStore normalized(normalization);
            const auto defaults = normalized.current();
            check(defaults.value("colorMode") == "auto" && defaults.value("explicitColorKeys").toList().isEmpty(), QStringLiteral("自动配色模式未按上游规范化"));
            check(defaults.value("colors").toMap().size() == 10 && defaults.value("colors").toMap().value("accent") == "#7cff46", QStringLiteral("缺失颜色没有补齐上游默认值"));
            check(defaults.value("brandSubtitle") == "CODEX DREAM SKIN" && defaults.value("tagline") == "Make something wonderful." && defaults.value("projectPrefix") == QStringLiteral("选择项目 · "), QStringLiteral("缺失或空白主题文案没有补齐上游默认值"));
            check(normalized.setColor("accent", "#82a36e"), QStringLiteral("自动主题颜色调整失败"));
            const auto explicitTheme = normalized.current();
            check(explicitTheme.value("colorMode") == "explicit" && explicitTheme.value("explicitColorKeys").toList() == QVariantList{QString("accent")}, QStringLiteral("用户调整没有准确记录显式颜色字段"));
            check(defaults.value("appearance") == "auto" && defaults.value("art").toMap().value("safeArea") == "auto" && defaults.value("art").toMap().value("taskMode") == "auto", QStringLiteral("主题明暗或图片默认参数没有规范化"));
            automatic.insert("colors", QJsonObject{{"accent", "无效颜色"}, {"panel", "rgba(40, 50, 60, .4)"}});
            write(normalization + "/themes/auto-check/theme.json", json(automatic));
            ThemeStore sparse(normalization);
            const auto partial = sparse.current();
            check(partial.value("colorMode") == "explicit" && partial.value("explicitColorKeys").toList() == QVariantList{QString("panel"), QString("accent")} && partial.value("colors").toMap().value("accent") == "#7cff46", QStringLiteral("部分显式颜色的键列表或无效颜色回退不符"));
        }
        auto displayImage=[&](){const auto state=QJsonDocument::fromJson(read(data+"/theme-runtime.json")).object();const QString payload=QString::fromUtf8(read(data+"/"+state.value("payloadFile").toString()));const auto match=QRegularExpression("data:image/(?:png|jpeg);base64,([A-Za-z0-9+/=]+)").match(payload);check(match.hasMatch(),QStringLiteral("载荷没有显示图片"));const auto image=QImage::fromData(QByteArray::fromBase64(match.captured(1).toLatin1()));check(!image.isNull(),QStringLiteral("显示图片无法解码"));return image;};
        check(displayImage().size()==QSize(640,360),QStringLiteral("显示缓存放大了原图或破坏完整比例"));
        check(runtime.value("imageWidth").toInt()==1280&&runtime.value("imageHeight").toInt()==720,QStringLiteral("物理显示尺寸未发布"));check(store.preparePayload(2560,1440),QStringLiteral("扩大显示缓存失败"));
        check(displayImage().size()==QSize(640,360),QStringLiteral("扩大窗口重复放大了小原图"));
        check(store.preparePayload(320,240),QStringLiteral("缩小显示缓存失败"));const auto reduced=displayImage();check(reduced.width()<=640&&reduced.height()<=360&&std::abs(reduced.width()*360-reduced.height()*640)<=640,QStringLiteral("小尺寸显示缓存被按窗口比例裁剪"));
        check(store.setTransparency(72)&&store.saveDraft(),QStringLiteral("另存前草稿保存失败"));
        check(store.saveAs(QStringLiteral("森林晚光·柔和"))&&store.themes().size()==2,QStringLiteral("另存失败"));
        check(store.current().value("id").toString()==store.selectedId(),QStringLiteral("另存方案的载荷编号仍沿用原始主题编号"));
        {ThemeStore reopened(data);check(reopened.selectedId()==store.selectedId()&&!reopened.dirty(),QStringLiteral("另存完成后旧退出草稿覆盖了新方案选择"));}
        const QString unappliedId=store.selectedId();check(store.setTransparency(19),QStringLiteral("未应用草稿设置失败"));check(store.prepareActivePayload(1920,1080),QStringLiteral("已应用快照重建失败"));const auto activeRuntime=QJsonDocument::fromJson(read(data+"/theme-runtime.json")).object();check(activeRuntime.value("themeId")=="check-base"&&activeRuntime.value("themeConfig").toObject().value("userTransparency").toInt()==72&&store.selectedId()==unappliedId&&store.dirty()&&store.current().value("transparency").toInt()==19,QStringLiteral("放大窗口意外应用了其他主题或草稿"));
        check(store.removeSelected()&&store.themes().size()==1,QStringLiteral("移到回收站失败"));
        // 通过内存构造 ZIP 后由 Qt 写入中文路径，避免测试依赖 CRT 的本地代码页。
        auto makeZip = [&](QString name, QMap<QString, QByteArray> files) {
            const QString path = data + "/" + name + "-主题包.zip";
            mz_zip_archive archive{};
            check(mz_zip_writer_init_heap(&archive, 0, 0), QStringLiteral("测试 ZIP 创建失败"));
            for (auto it = files.begin(); it != files.end(); ++it) {
                const QByteArray key = it.key().toUtf8();
                check(mz_zip_writer_add_mem(&archive, key.constData(), it.value().constData(), size_t(it.value().size()), MZ_BEST_SPEED), QStringLiteral("测试 ZIP 写入失败"));
            }
            void* memory = nullptr;
            size_t length = 0;
            check(mz_zip_writer_finalize_heap_archive(&archive, &memory, &length), QStringLiteral("测试 ZIP 完成失败"));
            mz_zip_writer_end(&archive);
            const QByteArray bytes(static_cast<const char*>(memory), qsizetype(length));
            mz_free(memory);
            write(path, bytes);
            return QUrl::fromLocalFile(path);
        };
        source.insert("id","official-check");QMap<QString,QByteArray> files{{"theme.json",json(source)},{"theme.css",css},{"background.png",png}};QJsonArray list;
        for(auto it=files.begin();it!=files.end();++it)list.append(QJsonObject{{"path",it.key()},{"mediaType",it.key()=="theme.json"?"application/json":it.key()=="theme.css"?"text/css":"image/png"},{"bytes",it.value().size()},{"sha256",QString::fromLatin1(QCryptographicHash::hash(it.value(),QCryptographicHash::Sha256).toHex())}});
        QJsonObject manifest{{"packageVersion",1},{"themeId","official-check"},{"version","1.0.0"},{"skinApiVersion",1},{"minClientVersion","1.5.21"},{"platforms",QJsonArray{"windows"}},{"capabilities",QJsonArray{"background","tokens","safe-css"}},{"publisher",QJsonObject{{"id","forest-studio"},{"displayName",QStringLiteral("森林主题工作室")}}},{"license","MIT"},{"provenance",QJsonObject{{"aiGenerated",false},{"summary",QStringLiteral("原创风景主题")}}},{"files",list},{"createdAt","2026-11-30T08:00:00Z"}};
        auto simple=files;check(!store.importZip(makeZip("missing-manifest",simple)),QStringLiteral("缺少清单主题被错误接收"));files.insert("manifest.json",json(manifest));
        auto badHash=files;badHash["theme.css"]+=" ";check(!store.importZip(makeZip("bad-hash",badHash)),QStringLiteral("错误哈希被接收"));auto traversal=files;traversal.insert("../theme.json","{}");check(!store.importZip(makeZip("traversal",traversal)),QStringLiteral("越界路径被接收"));auto unknown=files;unknown.insert("payload.js","alert(1)");check(!store.importZip(makeZip("unknown",unknown)),QStringLiteral("未知文件被接收"));
        auto future=files;manifest.insert("minClientVersion","1.6.0");future["manifest.json"]=json(manifest);check(!store.importZip(makeZip("future",future)),QStringLiteral("不兼容版本被接收"));
        auto invalidCss=files;invalidCss["theme.css"]="[data-ds-part=\"sidebar\"] { background-color: url(https://example.org/image); }";
        auto invalidManifest=QJsonDocument::fromJson(files.value("manifest.json")).object();auto invalidList=invalidManifest.value("files").toArray();for(qsizetype i=0;i<invalidList.size();++i){auto item=invalidList[i].toObject();if(item.value("path")=="theme.css"){item.insert("bytes",invalidCss["theme.css"].size());item.insert("sha256",QString::fromLatin1(QCryptographicHash::hash(invalidCss["theme.css"],QCryptographicHash::Sha256).toHex()));invalidList[i]=item;}}invalidManifest.insert("files",invalidList);invalidCss["manifest.json"]=json(invalidManifest);check(!store.importZip(makeZip("unsafe-css",invalidCss)),QStringLiteral("危险 CSS 被接收"));
        const bool imported=store.importZip(makeZip("official",files));check(imported,QStringLiteral("标准 ZIP 导入失败：")+store.notice());check(store.themes().size()==2,QStringLiteral("标准主题未加入主题库"));const bool officialPrepared=store.preparePayload(1280,720);check(officialPrepared,QStringLiteral("标准 ZIP 无法生成载荷：")+store.notice());
        check(!store.removeSelected(),QStringLiteral("正在应用的主题被删除"));
        auto wrappedSource=source;wrappedSource.insert("id","wrapped-check");auto wrappedFiles=files;wrappedFiles["theme.json"]=json(wrappedSource);auto wrappedManifest=QJsonDocument::fromJson(files["manifest.json"]).object();wrappedManifest.insert("themeId","wrapped-check");auto wrappedList=wrappedManifest.value("files").toArray();for(qsizetype i=0;i<wrappedList.size();++i){auto item=wrappedList[i].toObject();if(item.value("path")=="theme.json"){item.insert("bytes",wrappedFiles["theme.json"].size());item.insert("sha256",QString::fromLatin1(QCryptographicHash::hash(wrappedFiles["theme.json"],QCryptographicHash::Sha256).toHex()));wrappedList[i]=item;}}wrappedManifest.insert("files",wrappedList);wrappedFiles["manifest.json"]=json(wrappedManifest);QMap<QString,QByteArray> wrapped{{"forest-theme/",QByteArray()}};for(auto it=wrappedFiles.begin();it!=wrappedFiles.end();++it)wrapped.insert("forest-theme/"+it.key(),it.value());
        auto mixed=wrapped;mixed.insert("theme.json",wrappedFiles["theme.json"]);check(!store.importZip(makeZip("mixed",mixed)),QStringLiteral("混合根路径被接收"));const bool wrapperImported=store.importZip(makeZip("wrapped",wrapped));check(wrapperImported,QStringLiteral("一层目录主题导入失败：")+store.notice());
        QImage transparent(320,480,QImage::Format_ARGB32);transparent.fill(QColor(72,116,95,128));const QString transparentPath=data+"/transparent-background.png";check(transparent.save(transparentPath,"PNG"),QStringLiteral("透明测试图片保存失败"));check(store.changeBackground(QUrl::fromLocalFile(transparentPath)),QStringLiteral("透明背景切换失败"));check(store.preparePayload(1280,720),QStringLiteral("透明背景载荷生成失败"));const auto alphaDisplay=displayImage();check(alphaDisplay.size()==QSize(320,480)&&alphaDisplay.hasAlphaChannel()&&alphaDisplay.pixelColor(20,20).alpha()==128,QStringLiteral("透明背景被放大、裁剪或丢失透明通道"));
        qInfo().noquote()<<QStringLiteral("主题库检查通过：草稿、覆盖/另存/删除、原文件保护、物理尺寸载荷与标准 ZIP 边界");return true;
    } catch(const QString& error) {qCritical().noquote()<<error;return false;}
}

// 按需验证机器上的旧主题，仅复制和读取原库，所有产物写入隔离目录。
inline bool RunThemeStoreExistingChecks(const QString& root, int physicalWidth = 1280, int physicalHeight = 720) {
    const QString oldRoot=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/CodexDreamSkin/themes";
    if(!QDir(oldRoot).exists())return true;
    auto fingerprints=[&](){QMap<QString,QByteArray> result;for(const auto& directory:QDir(oldRoot).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot))for(const auto& file:QDir(directory.absoluteFilePath()).entryInfoList(QDir::Files)){QFile input(file.absoluteFilePath());if(input.open(QIODevice::ReadOnly))result.insert(file.absoluteFilePath(),QCryptographicHash::hash(input.readAll(),QCryptographicHash::Sha256));}return result;};
    const auto before=fingerprints();ThemeStore store(root+"/existing-theme-checks");
    if(store.themes().size()!=7||store.current().value("name").toString()!=QStringLiteral("草地天空")){qCritical().noquote()<<QStringLiteral("旧主题导入或默认主题不符：")<<store.notice()<<store.themes().size();return false;}
    for(const auto& value:store.themes()){const auto entry=value.toMap();if(!store.selectTheme(entry.value("id").toString(),true)||!store.preparePayload(physicalWidth,physicalHeight)){qCritical().noquote()<<QStringLiteral("旧主题载荷失败：")<<entry.value("id").toString()<<store.notice();return false;}qInfo().noquote()<<QStringLiteral("旧主题载荷通过：")<<entry.value("name").toString();}
    if(before!=fingerprints()){qCritical().noquote()<<QStringLiteral("旧主题源文件发生变化");return false;}
    qInfo().noquote()<<QStringLiteral("7 个旧主题均通过，原主题库文件哈希未变化");return true;
}
