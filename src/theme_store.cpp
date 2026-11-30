#include "theme_store.hpp"
#include "vendor/miniz/miniz.h"
#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJSEngine>
#include <QLockFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUuid>
#include <QtMath>
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace {
const QStringList ColorKeys = {"background", "panel", "panelAlt", "accent", "accentAlt", "secondary", "highlight", "text", "muted", "line"};
constexpr qint64 ImageLimit = 10 * 1024 * 1024;
void require(bool condition, const QString& message) { if (!condition) throw message; }
QByteArray readFile(const QString& path, qint64 limit) {
    const QFileInfo info(path);
    require(info.isFile() && !info.isSymLink() && info.size() > 0 && info.size() <= limit, QStringLiteral("文件不存在、不是普通文件或超过大小限制：") + info.fileName());
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取文件：") + info.fileName());
    const QByteArray bytes = file.read(limit + 1);
    require(bytes.size() == info.size() && bytes.size() <= limit, QStringLiteral("读取期间文件发生变化：") + info.fileName());
    return bytes;
}
QString decodeUtf8(const QByteArray& bytes) {
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(bytes);
    require(!decoder.hasError() && !text.contains(QChar(0)), QStringLiteral("主题文本必须为有效的 UTF-8，且不能包含空字符"));
    return text;
}
QJsonObject parseObject(const QByteArray& bytes) {
    decodeUtf8(bytes);
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    require(error.error == QJsonParseError::NoError && document.isObject(), QStringLiteral("主题 JSON 格式无效：") + error.errorString());
    return document.object();
}
void writeAtomic(const QString& path, const QByteArray& bytes) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), QStringLiteral("无法创建主题目录"));
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit(), QStringLiteral("无法保存文件：") + QFileInfo(path).fileName());
}
QByteArray jsonBytes(const QJsonObject& object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
QString hash(const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()); }
QString jsString(const QString& value) { QByteArray bytes = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact); return QString::fromUtf8(bytes.mid(1, bytes.size() - 2)); }
QString asset(const QString& relative) {
    QFile resource(":/dreamskin/" + relative);
    if (resource.open(QIODevice::ReadOnly)) return decodeUtf8(resource.readAll());
    return decodeUtf8(readFile(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath() + "/vendor/dreamskin/" + relative, 4 * 1024 * 1024));
}
QString compileCss(const QByteArray& bytes) {
    const QString source = decodeUtf8(bytes);
    require(bytes.size() <= 262144, QStringLiteral("主题 CSS 超过 256 KiB"));
    QString validator = asset("runtime/safe-css-validator.mjs");
    validator.replace(QRegularExpression("\\bexport\\s+"), "");
    // Qt 6.8 的脚本引擎缺少对象展开语法，等价改写不改变上游规则。
    validator.replace("return { bytes, ...parser.parse() };", "return Object.assign({ bytes: bytes }, parser.parse());");
    validator.replace("} catch {", "} catch (error) {");
    // 仅补齐宿主缺失的字节计数 API，解析和规则编译仍执行上游原实现。
    const QString bridge = QStringLiteral("if(!Object.hasOwn)Object.hasOwn=(o,k)=>Object.prototype.hasOwnProperty.call(o,k); class TextEncoder { encode(s){return {length:unescape(encodeURIComponent(s)).length};} }\n");
    QJSEngine engine;
    QJSValue result = engine.evaluate(bridge + validator + "\ncompileSafeCss(" + jsString(source) + ")", "safe-css-validator.mjs");
    require(!result.isError(), QStringLiteral("主题 CSS 校验失败：") + result.toString()+QStringLiteral("（第 %1 行）").arg(result.property("lineNumber").toInt()));
    return result.toString();
}
bool safeName(const QString& value) { return !value.isEmpty() && value == QFileInfo(value).fileName() && !value.contains('/') && !value.contains('\\') && !value.contains(':') && !value.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")) && value != "." && value != ".."; }
QString mediaFor(const QString& name) {
    if (name == "theme.json") return "application/json";
    if (name == "theme.css") return "text/css";
    if (name == "LICENSE.txt") return "text/plain";
    if (name == "background.jpg") return "image/jpeg";
    if (name == "background.png") return "image/png";
    if (name == "background.webp") return "image/webp";
    return {};
}
qint64 fileLimit(const QString& name) {
    if (name == "theme.css") return 262144;
    if (name == "manifest.sig") return 4096;
    if (mediaFor(name).startsWith("image/")) return ImageLimit;
    return 65536;
}
QSize checkImage(const QString& path) {
    require(QFileInfo(path).size() <= ImageLimit, QStringLiteral("背景图片不能超过 10 MiB"));
    QImageReader reader(path);
    const QByteArray format = reader.format().toLower();
    require(format == "jpeg" || format == "jpg" || format == "png" || format == "webp", QStringLiteral("仅支持 JPEG、PNG、WebP 图片"));
    const QSize size = reader.size();
    require(size.isValid() && size.width() <= 16384 && size.height() <= 16384 && qint64(size.width()) * size.height() <= 50000000, QStringLiteral("背景图片尺寸超限或无法读取"));
    return size;
}
QColor parseColor(QString value) {
    const auto match = QRegularExpression("^rgba?\\(\\s*([\\d.]+)\\s*,\\s*([\\d.]+)\\s*,\\s*([\\d.]+)(?:\\s*,\\s*([\\d.]+))?\\s*\\)$").match(value);
    if (match.hasMatch()) return QColor::fromRgbF(std::clamp(match.captured(1).toDouble() / 255., 0., 1.), std::clamp(match.captured(2).toDouble() / 255., 0., 1.), std::clamp(match.captured(3).toDouble() / 255., 0., 1.), match.captured(4).isEmpty() ? 1. : std::clamp(match.captured(4).toDouble(), 0., 1.));
    if (value.startsWith('#') && value.size() == 9) value = "#" + value.right(2) + value.mid(1, 6);
    if (value.startsWith('#') && value.size() == 5) value = "#" + QString(2, value[4]) + QString(2, value[1]) + QString(2, value[2]) + QString(2, value[3]);
    return QColor(value);
}
void exactKeys(const QJsonObject& object, const QStringList& required, const QStringList& optional, const QString& label) {
    for (const QString& key : required) require(object.contains(key), label + QStringLiteral(" 缺少字段：") + key);
    for (auto it = object.begin(); it != object.end(); ++it) require(required.contains(it.key()) || optional.contains(it.key()), label + QStringLiteral(" 包含未知字段：") + it.key());
}
void stringField(const QJsonValue& value, int minimum, int maximum, const QString& label, const QString& pattern = {}) {
    const QString text = value.toString();
    require(value.isString() && text.toUcs4().size() >= minimum && text.toUcs4().size() <= maximum && !text.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")), label + QStringLiteral(" 格式无效"));
    require(pattern.isEmpty() || QRegularExpression(pattern).match(text).hasMatch(), label + QStringLiteral(" 格式无效"));
}
void checkTheme(const QJsonObject& theme, bool official) {
    require(theme.value("schemaVersion").toInt() == 1, QStringLiteral("不支持此主题版本"));
    require(safeName(theme.value("id").toString()) && safeName(theme.value("image").toString()), QStringLiteral("主题编号或图片路径无效"));
    stringField(theme.value("name"), 1, 80, "theme.name");
    if (!official) return;
    const QStringList copy = {"brandSubtitle", "tagline", "projectPrefix", "projectLabel", "statusText", "quote", "promoTitle", "promoSub"};
    QStringList optional = copy; optional << "promoUrl" << "appearance" << "art" << "colors";
    exactKeys(theme, {"schemaVersion", "id", "name", "image"}, optional, "theme.json");
    stringField(theme.value("id"), 3, 64, "theme.id", "^[a-z0-9]+(?:[.-][a-z0-9]+)*$");
    require(mediaFor(theme.value("image").toString()).startsWith("image/"), QStringLiteral("主题图片名称不受支持"));
    for (const QString& key : copy) if (theme.contains(key)) stringField(theme.value(key), 0, 120, key);
    if (theme.contains("promoUrl")) stringField(theme.value("promoUrl"), 0, 512, "promoUrl");
    if (theme.contains("appearance")) require(QStringList{"auto", "light", "dark"}.contains(theme.value("appearance").toString()), QStringLiteral("主题明暗模式无效"));
    if (theme.contains("art")) {
        require(theme.value("art").isObject(), QStringLiteral("art 必须为对象"));
        const auto art = theme.value("art").toObject();
        exactKeys(art, {}, {"focusX", "focusY", "safeArea", "taskMode"}, "theme.art");
        for (const QString& key : {QString("focusX"), QString("focusY")}) if (art.contains(key)) require(art.value(key).isDouble() && art.value(key).toDouble() >= 0 && art.value(key).toDouble() <= 1, QStringLiteral("图片焦点必须在 0 到 1 之间"));
        if (art.contains("safeArea")) require(QStringList{"left", "right", "none"}.contains(art.value("safeArea").toString()), QStringLiteral("图片安全区无效"));
        if (art.contains("taskMode")) require(QStringList{"ambient", "full", "off"}.contains(art.value("taskMode").toString()), QStringLiteral("图片任务模式无效"));
    }
    if (theme.contains("colors")) {
        require(theme.value("colors").isObject(), QStringLiteral("colors 必须为对象"));
        const auto colors = theme.value("colors").toObject();
        exactKeys(colors, ColorKeys, {}, "theme.colors");
        const QString pattern = "^(#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?|#[0-9a-fA-F]{3,4}|rgb\\(\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*\\)|rgba\\(\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*(0|1|1\\.0|0?\\.[0-9]{1,6})\\s*\\))$";
        for (const QString& key : ColorKeys) stringField(colors.value(key), 1, 64, key, pattern);
    }
}
QList<quint64> version(const QJsonValue& value) {
    stringField(value, 1, 32, "version", "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$");
    QList<quint64> result;
    for (const auto& part : value.toString().split('.')) { bool ok; const auto number = part.toULongLong(&ok); require(ok, QStringLiteral("主题版本号超出范围")); result << number; }
    return result;
}
QSet<QString> stringSet(const QJsonValue& value, const QStringList& allowed, int minimum, int maximum) {
    require(value.isArray() && value.toArray().size() >= minimum && value.toArray().size() <= maximum, QStringLiteral("主题平台或能力列表无效"));
    QSet<QString> result;
    for (const auto& entry : value.toArray()) { const auto text = entry.toString(); require(entry.isString() && allowed.contains(text) && !result.contains(text), QStringLiteral("主题平台或能力值无效")); result.insert(text); }
    return result;
}
void checkOfficial(const QMap<QString, QByteArray>& files, QJsonObject& theme) {
    require(files.contains("manifest.json"), QStringLiteral("标准主题包必须包含 manifest.json"));
    const auto manifest = parseObject(files.value("manifest.json"));
    exactKeys(manifest, {"packageVersion", "themeId", "version", "skinApiVersion", "minClientVersion", "platforms", "capabilities", "publisher", "license", "provenance", "files", "createdAt"}, {"keyId"}, "manifest.json");
    require(manifest.value("packageVersion").toInt() == 1 && manifest.value("skinApiVersion").toInt() == 1, QStringLiteral("不支持此主题包或皮肤 API 版本"));
    stringField(manifest.value("themeId"), 3, 64, "themeId", "^[a-z0-9]+(?:[.-][a-z0-9]+)*$");
    version(manifest.value("version"));
    const auto requiredVersion = version(manifest.value("minClientVersion"));
    const QList<quint64> installedVersion{1,5,21};
    require(!std::lexicographical_compare(installedVersion.begin(), installedVersion.end(), requiredVersion.begin(), requiredVersion.end()), QStringLiteral("此主题要求更新版本的 Dream Skin"));
    require(stringSet(manifest.value("platforms"), {"macos", "windows"}, 1, 2).contains("windows"), QStringLiteral("此主题不支持 Windows"));
    const auto capabilities = stringSet(manifest.value("capabilities"), {"background", "tokens", "safe-css"}, 1, 3);
    require(manifest.value("publisher").isObject(), QStringLiteral("publisher 必须为对象"));
    const auto publisher = manifest.value("publisher").toObject(); exactKeys(publisher, {"id", "displayName"}, {}, "publisher");
    stringField(publisher.value("id"), 1, 64, "publisher.id", "^[A-Za-z0-9_-]+$"); stringField(publisher.value("displayName"), 1, 80, "publisher.displayName");
    stringField(manifest.value("license"), 1, 64, "license", "^[A-Za-z0-9][A-Za-z0-9 .+()-]*$");
    require(manifest.value("provenance").isObject(), QStringLiteral("provenance 必须为对象"));
    const auto provenance = manifest.value("provenance").toObject(); exactKeys(provenance, {"aiGenerated", "summary"}, {}, "provenance");
    require(provenance.value("aiGenerated").isBool(), QStringLiteral("aiGenerated 必须为布尔值"));
    const QString summary = provenance.value("summary").toString();
    require(provenance.value("summary").isString() && summary.toUcs4().size() >= 1 && summary.toUcs4().size() <= 500 && !summary.contains(QRegularExpression("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f\\x7f]")), QStringLiteral("主题来源说明无效"));
    if (manifest.contains("keyId")) stringField(manifest.value("keyId"), 1, 64, "keyId", "^[a-z0-9]+(?:-[a-z0-9]+)*$");
    const QString timestamp = manifest.value("createdAt").toString();
    require(QRegularExpression("^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(?:\\.[0-9]{1,9})?(?:Z|[+-][0-9]{2}:[0-9]{2})$").match(timestamp).hasMatch() && QDateTime::fromString(timestamp, Qt::ISODateWithMs).isValid(), QStringLiteral("主题创建时间无效"));
    require(manifest.value("files").isArray() && manifest.value("files").toArray().size() >= 2 && manifest.value("files").toArray().size() <= 8, QStringLiteral("manifest.files 数量无效"));
    QSet<QString> declared; QString background;
    for (const auto& value : manifest.value("files").toArray()) {
        require(value.isObject(), QStringLiteral("文件清单项必须为对象")); const auto item = value.toObject();
        exactKeys(item, {"path", "mediaType", "bytes", "sha256"}, {}, "manifest.files");
        const QString name = item.value("path").toString();
        require(!mediaFor(name).isEmpty() && !declared.contains(name) && item.value("mediaType").toString() == mediaFor(name), QStringLiteral("主题包文件名称、类型无效或重复"));
        const double length = item.value("bytes").toDouble(-1);
        require(item.value("bytes").isDouble() && length >= 1 && length <= fileLimit(name) && std::floor(length) == length && files.contains(name) && files.value(name).size() == length, QStringLiteral("主题文件长度与清单不符：") + name);
        const QString expectedHash = item.value("sha256").toString();
        require(QRegularExpression("^[0-9a-f]{64}$").match(expectedHash).hasMatch() && hash(files.value(name)) == expectedHash, QStringLiteral("主题文件哈希不符：") + name);
        declared.insert(name);
        if (mediaFor(name).startsWith("image/")) { require(background.isEmpty(), QStringLiteral("主题包只能包含一张背景图")); background = name; }
    }
    for (auto it = files.begin(); it != files.end(); ++it) require(it.key() == "manifest.json" || it.key() == "manifest.sig" || declared.contains(it.key()), QStringLiteral("主题包包含清单外文件"));
    require(declared.contains("theme.json") && declared.contains("theme.css") && !background.isEmpty() && capabilities.contains("safe-css"), QStringLiteral("标准主题包需要背景、theme.json、theme.css 及 safe-css 能力"));
    theme = parseObject(files.value("theme.json")); checkTheme(theme, true);
    require(theme.value("id") == manifest.value("themeId") && theme.value("image").toString() == background, QStringLiteral("主题编号或背景与清单不符"));
    const auto image = files.value(background); const auto media = mediaFor(background);
    require((media == "image/jpeg" && image.startsWith(QByteArray::fromHex("ffd8ff"))) || (media == "image/png" && image.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) || (media == "image/webp" && image.startsWith("RIFF") && image.mid(8,4) == "WEBP"), QStringLiteral("背景图片内容与格式不符"));
    compileCss(files.value("theme.css"));
}

// 与上游 96 像素分析使用相同亮度、色相分箱、安全区和显著性口径。
QJsonObject analyzeImage(const QString& path, const QSize& original) {
    const double ratio = double(original.width()) / original.height();
    const QSize size(std::max(16, qRound(ratio >= 1 ? 96 : 96 * ratio)), std::max(16, qRound(ratio >= 1 ? 96 / ratio : 96)));
    QImageReader reader(path); reader.setScaledSize(size); reader.setAutoTransform(true);
    QImage image = reader.read().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
    require(!image.isNull(), QStringLiteral("无法解码主题背景"));
    struct Sample { double light = -1, saturation = 0; }; struct Bin { double weight = 0, r = 0, g = 0, b = 0; };
    QVector<Sample> samples(size.width() * size.height()); Bin bins[24]; double lightTotal = 0; int count = 0;
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) {
        const QColor color = image.pixelColor(x,y); if (color.alpha() < 32) continue;
        double h = color.hslHueF() * 360, s = color.hslSaturationF(), l = color.lightnessF(); if (h < 0) h = 0;
        const double light = (0.2126 * color.red() + 0.7152 * color.green() + 0.0722 * color.blue()) / 255.;
        samples[y * size.width() + x] = {light, s}; lightTotal += light; ++count;
        if (s >= .16 && l >= .16 && l <= .86) { auto& bin = bins[std::min(23, int(std::floor(h / 15)))]; const double weight = s * (1 - std::abs(l - .52) * .85); bin.weight += weight; bin.r += color.red() * weight; bin.g += color.green() * weight; bin.b += color.blue() * weight; }
    }
    require(count > 0, QStringLiteral("背景图片没有可见像素")); const double brightness = lightTotal / count;
    auto information = [&](int start, int end) { double total = 0, squares = 0, edges = 0; int pixels = 0, edgeCount = 0;
        for (int y = 0; y < size.height(); ++y) for (int x = start; x < end; ++x) { const auto sample = samples[y * size.width() + x]; if (sample.light < 0) continue; total += sample.light; squares += sample.light * sample.light; ++pixels;
            if (x > start && samples[y * size.width() + x - 1].light >= 0) { edges += std::abs(sample.light - samples[y * size.width() + x - 1].light); ++edgeCount; }
            if (y > 0 && samples[(y - 1) * size.width() + x].light >= 0) { edges += std::abs(sample.light - samples[(y - 1) * size.width() + x].light); ++edgeCount; } }
        double mean = pixels ? total / pixels : 0; return std::sqrt(pixels ? std::max(0., squares / pixels - mean * mean) : 1) * .58 + (edgeCount ? edges / edgeCount : 1) * .42; };
    const int zone = std::max(1, int(std::floor(size.width() * .38))); const double left = information(0, zone), right = information(size.width() - zone, size.width());
    const QString safe = left < right * .86 ? "left" : right < left * .86 ? "right" : "center";
    double saliency = 0, sx = 0, sy = 0;
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) { const auto sample = samples[y * size.width() + x]; if (sample.light < 0) continue; double edge = 0;
        if (x && samples[y * size.width() + x - 1].light >= 0) edge += std::abs(sample.light - samples[y * size.width() + x - 1].light);
        if (y && samples[(y - 1) * size.width() + x].light >= 0) edge += std::abs(sample.light - samples[(y - 1) * size.width() + x].light);
        const double weight = .01 + std::abs(sample.light - brightness) * .48 + sample.saturation * .34 + edge * .28; saliency += weight; sx += (x + .5) / size.width() * weight; sy += (y + .5) / size.height() * weight; }
    double fx = saliency ? sx / saliency : .5; if (safe == "left") fx = std::max(.64,fx); if (safe == "right") fx = std::min(.36,fx);
    const Bin* accent = &bins[0]; for (const auto& bin : bins) if (bin.weight > accent->weight) accent = &bin;
    QJsonObject result{{"width",original.width()},{"height",original.height()},{"ratio",ratio},{"wide",ratio >= 1.75},{"aspect",ratio >= 2.25 ? "ultrawide" : ratio >= 1.45 ? "wide" : ratio >= 1.08 ? "landscape" : ratio >= .9 ? "square" : "portrait"},{"brightness",brightness},{"shell",brightness >= .58 ? "light" : "dark"},{"safeArea",safe},{"focusX",std::clamp(fx,.12,.88)},{"focusY",std::clamp(saliency ? sy / saliency : .5,.18,.82)},{"taskMode",ratio >= 2.25 ? "banner" : "ambient"}};
    if (accent->weight > 0) result.insert("accentRgb", QJsonObject{{"r",accent->r/accent->weight},{"g",accent->g/accent->weight},{"b",accent->b/accent->weight}}); else result.insert("accentRgb", QJsonValue::Null);
    return result;
}
}

ThemeStore::ThemeStore(const QString& dataDirectory, QObject* parent) : QObject(parent), dataDirectory_(QDir(dataDirectory).absolutePath()) {
    try { QDir().mkpath(dataDirectory_ + "/themes"); loadLibrary();
        const QString draftPath=dataDirectory_+"/theme-draft.json";
        if(QFileInfo::exists(draftPath)){const auto saved=parseObject(readFile(draftPath,65536));for(const auto& entry:entries_)if(entry.id==saved.value("selectedId").toString()){selectedId_=entry.id;draft_=saved.value("draft").toObject();dirty_=draft_!=entry.overrides;break;}}
    }
    catch (const QString& error) { report(error, true); }
}
ThemeStore::Theme* ThemeStore::selected() { for (auto& entry : entries_) if (entry.id == selectedId_) return &entry; return nullptr; }
const ThemeStore::Theme* ThemeStore::selected() const { for (const auto& entry : entries_) if (entry.id == selectedId_) return &entry; return nullptr; }
bool ThemeStore::report(const QString& text, bool error) { notice_ = text; noticeError_ = error; emit changed(); return !error; }
QString ThemeStore::imagePath(const Theme& theme, const QJsonObject& overrides) const {
    const QString background = overrides.value("backgroundFile").toString();
    return background.isEmpty() ? theme.directory + "/" + theme.source.value("image").toString() : dataDirectory_ + "/theme-backgrounds/" + background;
}
QJsonObject ThemeStore::effective() const {
    const Theme* theme = selected();
    if (!theme) return {};
    QJsonObject value = theme->source;
    // 另存保留源 JSON，但注入与主机校验必须使用本地方案的独立编号。
    value.insert("id", theme->id);
    if (draft_.contains("name")) value.insert("name", draft_.value("name"));

    // 与上游 loadTheme 一致补齐文案；空白文本不能覆盖正常的回退文案。
    const auto normalizeText = [&](const QString& key, const QString& fallback, int maximum = 120) {
        QString text;
        if (value.contains(key)) {
            stringField(value.value(key), 0, maximum, "theme." + key);
            text = value.value(key).toString().trimmed();
        }
        value.insert(key, text.isEmpty() ? fallback : text);
    };
    normalizeText("name", "Codex Dream Skin", 80);
    normalizeText("brandSubtitle", "CODEX DREAM SKIN");
    normalizeText("tagline", "Make something wonderful.");
    normalizeText("projectPrefix", QStringLiteral("选择项目 · "));
    normalizeText("projectLabel", QStringLiteral("◉  选择项目"));
    normalizeText("statusText", "DREAM SKIN ONLINE");
    normalizeText("quote", "MAKE SOMETHING WONDERFUL");

    auto rawColors = value.value("colors").toObject();
    const auto overrides = draft_.value("colors").toObject();
    for (auto it = overrides.begin(); it != overrides.end(); ++it) rawColors.insert(it.key(), it.value());
    const QJsonObject fallbackColors{
        {"background", "#071116"}, {"panel", "#0b1a20"}, {"panelAlt", "#10272c"},
        {"accent", "#7cff46"}, {"accentAlt", "#b8ff3d"}, {"secondary", "#36d7e8"},
        {"highlight", "#642a8c"}, {"text", "#e9fff1"}, {"muted", "#9ebdb3"},
        {"line", "rgba(124, 255, 70, .28)"}
    };
    const QRegularExpression colorPattern("^(#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?|#[0-9a-fA-F]{3,4}|rgb\\(\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*\\)|rgba\\(\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*[0-9]{1,3}\\s*,\\s*(0|1|1\\.0|0?\\.[0-9]{1,6})\\s*\\))$");
    QJsonObject colors;
    QJsonArray explicitKeys;
    for (const QString& key : ColorKeys) {
        const QString supplied = rawColors.value(key).toString().trimmed();
        colors.insert(key, colorPattern.match(supplied).hasMatch() ? QJsonValue(supplied) : fallbackColors.value(key));
        if (rawColors.contains(key)) explicitKeys.append(key);
    }
    // 默认补色仅供回退，不能因此把自动主题变成十个颜色均显式指定的主题。
    value.insert("colorMode", value.value("colors").isObject() || !overrides.isEmpty() ? "explicit" : "auto");
    value.insert("explicitColorKeys", explicitKeys);
    value.insert("colors", colors);

    const QString appearance = value.value("appearance").toString();
    value.insert("appearance", appearance.isEmpty() ? "auto" : appearance);
    auto art = value.value("art").toObject();
    // 独立调整仅覆盖焦点，不覆盖作者设置的任务模式与留白侧。
    const auto imagePosition = draft_.value("art").toObject();
    bool userImageFocus = false;
    for (const QString& key : {QString("focusX"), QString("focusY")}) {
        const auto position = imagePosition.value(key);
        if (position.isDouble() && position.toDouble() >= 0 && position.toDouble() <= 1) {
            art.insert(key, position);
            userImageFocus = true;
        }
    }
    if (userImageFocus) value.insert("userImageFocus", true);
    if (art.value("safeArea").toString().isEmpty()) art.insert("safeArea", "auto");
    if (art.value("taskMode").toString().isEmpty()) art.insert("taskMode", "auto");
    if (!art.contains("focusX")) art.insert("focusX", QJsonValue::Null);
    if (!art.contains("focusY")) art.insert("focusY", QJsonValue::Null);
    value.insert("art", art);
    if (draft_.contains("transparency")) value.insert("userTransparency", draft_.value("transparency"));
    return value;
}
QVariantMap ThemeStore::current() const {
    const Theme* theme = selected(); if (!theme) return {{"name",QString()},{"imageUrl",QUrl()},{"colors",QVariantMap()},{"transparency",30},{"appearance","auto"}};
    auto result = effective().toVariantMap(); QVariantMap colors = result.value("colors").toMap();
    for (auto it = colors.begin(); it != colors.end(); ++it) { const QColor color = parseColor(it.value().toString()); if (color.isValid()) it.value() = color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb); }
    result.insert("colors",colors); result.insert("transparency",draft_.value("transparency").toInt(30)); result.insert("appearance",effective().value("appearance").toString("auto")); result.insert("imageUrl", QUrl::fromLocalFile(imagePath(*theme,draft_))); return result;
}
QVariantList ThemeStore::themes() const {
    QVariantList result;
    for (const auto& entry : entries_) {
        const QString image = imagePath(entry, entry.id == selectedId_ ? draft_ : entry.overrides);
        const auto info = QFileInfo(image); const QString key = hash((image + QString::number(info.size()) + QString::number(info.lastModified().toMSecsSinceEpoch())).toUtf8());
        const QString thumbnail = dataDirectory_ + "/theme-thumbnails/" + key + ".png";
        if (!QFileInfo::exists(thumbnail)) { try { const QSize size = checkImage(image); QImageReader reader(image); reader.setScaledSize(size.scaled(192,108,Qt::KeepAspectRatio)); reader.setAutoTransform(true); const auto bitmap = reader.read(); if (!bitmap.isNull()) { QDir().mkpath(QFileInfo(thumbnail).absolutePath()); bitmap.scaled(192,108,Qt::KeepAspectRatio,Qt::SmoothTransformation).save(thumbnail,"PNG"); } } catch (const QString&) {} }
        result << QVariantMap{{"id",entry.id},{"name",entry.overrides.value("name").toString(entry.source.value("name").toString())},{"thumbnail",QUrl::fromLocalFile(thumbnail)},{"imageUrl",QUrl::fromLocalFile(image)}};
    }
    return result;
}
bool ThemeStore::loadLibrary() {
    const QString statePath = dataDirectory_ + "/theme-library.json"; QJsonObject state;
    if (QFileInfo::exists(statePath)) state = parseObject(readFile(statePath,1024*1024));
    entries_.clear();
    for (const auto& info : QDir(dataDirectory_ + "/themes").entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot, QDir::Name)) {
        if (info.isSymLink()) continue;
        try { auto source = parseObject(readFile(info.absoluteFilePath()+"/theme.json",1024*1024)); checkTheme(source,false); const QString id = info.fileName();
            QJsonObject overrides; const QString overrideFile = dataDirectory_ + "/theme-overrides/" + id + ".json"; if (QFileInfo::exists(overrideFile)) overrides = parseObject(readFile(overrideFile,65536));
            entries_.append({id,info.absoluteFilePath(),source,overrides});
        } catch (const QString&) {} }
    selectedId_ = state.value("selectedId").toString(); if (!selected() && !entries_.isEmpty()) selectedId_ = entries_.first().id;
    if (const auto entry = selected()) draft_ = entry->overrides;
    if (!QFileInfo::exists(statePath) && entries_.isEmpty()) { importExisting(); persistLibrary(); }
    return true;
}
bool ThemeStore::persistLibrary() { writeAtomic(dataDirectory_ + "/theme-library.json",jsonBytes({{"schemaVersion",1},{"selectedId",selectedId_},{"existingImported",true}})); return true; }
bool ThemeStore::selectTheme(QString id, bool discard) {
    if (dirty_ && !discard) return report(QStringLiteral("请先保存修改，或确认放弃修改后切换"),true);
    for (const auto& entry : entries_) if (entry.id == id) { selectedId_=id; draft_=entry.overrides; dirty_=false; try { persistLibrary(); QFile::remove(dataDirectory_+"/theme-draft.json"); } catch(const QString& error) { return report(error,true); } return report(QStringLiteral("已选择主题")); }
    return report(QStringLiteral("主题不存在"),true);
}
/** 通过系统文件管理器打开当前主题库，目录不可用时保留原有编辑现场并提示原因。 */
bool ThemeStore::openThemesDirectory() {
    const QUrl directory = themesDirectoryUrl();
    if (!QFileInfo(directory.toLocalFile()).isDir()) return report(QStringLiteral("主题文件夹不存在"), true);
    if (!QDesktopServices::openUrl(directory)) return report(QStringLiteral("无法打开主题文件夹"), true);
    return true;
}

bool ThemeStore::copyExistingTheme(const QString& directory, QString* importedId) {
    const auto source = parseObject(readFile(directory+"/theme.json",1024*1024)); checkTheme(source,false);
    const QString id = source.value("id").toString(); require(safeName(id),QStringLiteral("主题编号无效"));
    for (const auto& entry : entries_) if (entry.id == id) { if (importedId) *importedId=id; return false; }
    checkImage(directory+"/"+source.value("image").toString());
    if (QFileInfo::exists(directory+"/theme.css")) compileCss(readFile(directory+"/theme.css",262144));
    const QString destination=dataDirectory_+"/themes/"+id;
    require(!QFileInfo::exists(destination),QStringLiteral("目标主题目录已存在")); require(QDir().mkpath(destination),QStringLiteral("无法创建主题目录"));
    try { for (const QString& name : {QString("theme.json"),source.value("image").toString(),QString("theme.css"),QString("LICENSE.txt")}) if (QFileInfo::exists(directory+"/"+name)) writeAtomic(destination+"/"+name,readFile(directory+"/"+name,name==source.value("image").toString()?ImageLimit:1024*1024)); }
    catch (...) { QDir(destination).removeRecursively(); throw; }
    entries_.append({id,destination,source,{}}); if(importedId)*importedId=id; return true;
}
bool ThemeStore::importExisting() {
    if (dirty_) return report(QStringLiteral("请先保存当前修改"), true);
    try {
        const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/CodexDreamSkin";
        int count = 0;
        QStringList errors;
        // 只从旧库读取与复制，不更新旧软件的状态或源文件。
        for (const auto& info : QDir(root + "/themes").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (info.isSymLink() || info.isJunction()) continue;
            try {
                if (copyExistingTheme(info.absoluteFilePath(), nullptr)) ++count;
            } catch (const QString& error) {
                errors << info.fileName() + "：" + error;
            }
        }
        QString active;
        try {
            active = parseObject(readFile(root + "/active-theme/theme.json", 1024 * 1024)).value("id").toString();
        } catch (const QString&) {}
        if (selectedId_.isEmpty()) {
            for (const auto& entry : entries_) if (entry.id == active) selectedId_ = active;
            if (selectedId_.isEmpty() && !entries_.isEmpty()) selectedId_ = entries_.first().id;
        }
        if (auto entry = selected()) draft_ = entry->overrides;
        persistLibrary();
        return report(QStringLiteral("已导入 %1 个现有主题").arg(count) + (errors.isEmpty() ? QString() : QStringLiteral("；部分主题未导入：") + errors.join("；")), !errors.isEmpty());
    } catch (const QString& error) {
        return report(error, true);
    }
}
bool ThemeStore::importZip(QUrl url) {
    if (dirty_) return report(QStringLiteral("请先保存当前修改"), true);
    try {
        require(url.isLocalFile(), QStringLiteral("请选择本地 ZIP 文件"));
        const QByteArray archive = readFile(url.toLocalFile(), 32 * 1024 * 1024);
        mz_zip_archive zip{};
        require(mz_zip_reader_init_mem(&zip, archive.constData(), size_t(archive.size()), 0), QStringLiteral("ZIP 文件无效"));
        QMap<QString, QByteArray> files;
        try {
            const mz_uint count = mz_zip_reader_get_num_files(&zip);
            require(count > 0 && count <= 32, QStringLiteral("ZIP 文件数量不能超过 32"));
            quint64 expanded = 0;
            QString rootPrefix;
            bool rootChosen = false;
            bool directorySeen = false;
            for (mz_uint index = 0; index < count; ++index) {
                mz_zip_archive_file_stat stat{};
                require(mz_zip_reader_file_stat(&zip, index, &stat), QStringLiteral("无法读取 ZIP 清单"));
                const mz_uint nameBytes = mz_zip_reader_get_filename(&zip, index, nullptr, 0);
                const QByteArray rawName(stat.m_filename);
                require(nameBytes == mz_uint(rawName.size() + 1), QStringLiteral("ZIP 文件名被截断或包含空字符"));
                const QString path = decodeUtf8(rawName);
                require(!path.contains('\\') && !stat.m_is_encrypted && stat.m_is_supported, QStringLiteral("ZIP 包含不安全或加密路径"));
                const quint32 unixType = (stat.m_external_attr >> 16) & 0170000;
                if (stat.m_is_directory) {
                    const QString directory = path.endsWith('/') ? path.chopped(1) : path;
                    require(!directorySeen && safeName(directory) && stat.m_uncomp_size == 0 && (unixType == 0 || unixType == 0040000), QStringLiteral("ZIP 只允许一层顶级目录，不能包含链接"));
                    const QString prefix = directory + "/";
                    require(!rootChosen || rootPrefix == prefix, QStringLiteral("ZIP 不能混合根文件与目录文件"));
                    rootPrefix = prefix;
                    rootChosen = directorySeen = true;
                    continue;
                }
                require((unixType == 0 || unixType == 0100000) && !(stat.m_external_attr & 0x10), QStringLiteral("ZIP 不能包含链接或特殊文件"));
                const QStringList components = path.split('/');
                require(components.size() == 1 || components.size() == 2, QStringLiteral("ZIP 只支持根目录或一层顶级目录"));
                for (const QString& component : components) require(safeName(component), QStringLiteral("ZIP 包含越界或无效路径"));
                const QString prefix = components.size() == 2 ? components.first() + "/" : QString();
                require(!rootChosen || rootPrefix == prefix, QStringLiteral("ZIP 不能混合多个目录或根文件"));
                rootPrefix = prefix;
                rootChosen = true;
                const QString name = components.last();
                require(!files.contains(name), QStringLiteral("ZIP 包含重复文件"));
                require(name == "manifest.json" || name == "manifest.sig" || !mediaFor(name).isEmpty(), QStringLiteral("ZIP 包含未知文件：") + name);
                expanded += stat.m_uncomp_size;
                require(expanded <= 64 * 1024 * 1024 && stat.m_uncomp_size > 0 && stat.m_uncomp_size <= quint64(fileLimit(name)), QStringLiteral("ZIP 展开大小超过限制"));
                QByteArray bytes(qsizetype(stat.m_uncomp_size), Qt::Uninitialized);
                require(mz_zip_reader_extract_to_mem(&zip, index, bytes.data(), size_t(bytes.size()), 0), QStringLiteral("ZIP 解压或 CRC 校验失败"));
                files.insert(name, bytes);
            }
        } catch (...) {
            mz_zip_reader_end(&zip);
            throw;
        }
        mz_zip_reader_end(&zip);
        // 清单、哈希和 Safe CSS 全部通过后，才将隔离目录提交为正式主题。
        QJsonObject source;
        checkOfficial(files, source);
        const QString id = source.value("id").toString();
        for (const auto& entry : entries_) require(entry.id != id, QStringLiteral("同编号主题已存在，请先另存或删除后导入"));
        const QString stage = dataDirectory_ + "/theme-staging/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QDir().mkpath(stage);
        try {
            for (auto it = files.begin(); it != files.end(); ++it) writeAtomic(stage + "/" + it.key(), it.value());
            checkImage(stage + "/" + source.value("image").toString());
            const QString destination = dataDirectory_ + "/themes/" + id;
            require(!QFileInfo::exists(destination) && QDir().rename(stage, destination), QStringLiteral("无法提交导入的主题"));
            entries_.append({id, destination, source, {}});
            selectedId_ = id;
            draft_ = {};
            persistLibrary();
        } catch (...) {
            QDir(stage).removeRecursively();
            throw;
        }
        return report(QStringLiteral("主题已导入"));
    } catch (const QString& error) {
        return report(error, true);
    }
}
bool ThemeStore::setColor(QString name, QString hex) {
    if (!selected() || !ColorKeys.contains(name)) return report(QStringLiteral("颜色字段无效"), true);
    const QColor color(hex);
    if (!color.isValid()) return report(QStringLiteral("请选择有效颜色"), true);
    // Qt 选色器的八位十六进制采用 ARGB，载荷统一转换为上游支持的 RGBA。
    const QString value = color.alpha() == 255 ? color.name(QColor::HexRgb)
        : QString("rgba(%1, %2, %3, %4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(QString::number(color.alphaF(), 'f', 6));
    auto colors = draft_.value("colors").toObject();
    colors.insert(name, value);
    draft_.insert("colors", colors);
    dirty_ = true;
    return report(QStringLiteral("颜色已修改"));
}

bool ThemeStore::setTransparency(int value) {
    if (!selected() || value < 0 || value > 100) return report(QStringLiteral("透明度必须在 0 到 100 之间"), true);
    draft_.insert("transparency", value);
    dirty_ = true;
    return report(QStringLiteral("透明度已修改"));
}

/** 把位置参数存入当前主题的独立调整，原图和作者主题配置始终保留。 */
bool ThemeStore::setImageFocus(int horizontal, int vertical) {
    try {
        require(selected(), QStringLiteral("请先选择主题"));
        require(horizontal >= 0 && horizontal <= 100 && vertical >= 0 && vertical <= 100,
            QStringLiteral("背景位置必须在 0% 到 100% 之间"));
        auto position = draft_.value("art").toObject();
        position.insert("focusX", horizontal / 100.0);
        position.insert("focusY", vertical / 100.0);
        draft_.insert("art", position);
        dirty_ = true;
        return report(QStringLiteral("背景位置已修改"));
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::changeBackground(QUrl url) {
    try {
        require(selected() && url.isLocalFile(), QStringLiteral("请选择本地背景图片"));
        checkImage(url.toLocalFile());
        const auto bytes = readFile(url.toLocalFile(), ImageLimit);
        QImageReader reader(url.toLocalFile());
        QString suffix = QString::fromLatin1(reader.format()).toLower();
        if (suffix == "jpeg") suffix = "jpg";
        // 按内容保存完整原图，后续窗口放大可重新生成清晰缓存。
        const QString name = hash(bytes) + "." + suffix;
        writeAtomic(dataDirectory_ + "/theme-backgrounds/" + name, bytes);
        draft_.insert("backgroundFile", name);
        dirty_ = true;
        return report(QStringLiteral("背景已修改"));
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::save() {
    try {
        auto entry = selected();
        require(entry, QStringLiteral("请先选择主题"));
        writeAtomic(dataDirectory_ + "/theme-overrides/" + entry->id + ".json", jsonBytes(draft_));
        entry->overrides = draft_;
        dirty_ = false;
        QFile::remove(dataDirectory_ + "/theme-draft.json");
        persistLibrary();
        return report(QStringLiteral("修改已保存"));
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::saveDraft() {
    try {
        // 关闭界面只保留编辑现场，不能把未确认的草稿变成已保存方案。
        if (dirty_ && selected()) {
            writeAtomic(dataDirectory_ + "/theme-draft.json", jsonBytes({{"schemaVersion", 1}, {"selectedId", selectedId_}, {"draft", draft_}}));
        } else {
            QFile::remove(dataDirectory_ + "/theme-draft.json");
        }
        return true;
    } catch (const QString& error) {
        return report(QStringLiteral("无法保存退出草稿：") + error, true);
    }
}

bool ThemeStore::saveAs(QString name) {
    try {
        require(selected(), QStringLiteral("请先选择主题"));
        stringField(name.trimmed(), 1, 80, "主题名称");
        const Theme old = *selected();
        const QString id = "local-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString directory = dataDirectory_ + "/themes/" + id;
        require(QDir().mkpath(directory), QStringLiteral("无法创建另存主题目录"));
        try {
            // 完整复制主题源，另存的名称、颜色和背景仍独立存放。
            for (const auto& info : QDir(old.directory).entryInfoList(QDir::Files)) {
                require(!info.isSymLink(), QStringLiteral("主题源不能包含链接"));
                writeAtomic(directory + "/" + info.fileName(), readFile(info.absoluteFilePath(), ImageLimit));
            }
            auto overrides = draft_;
            overrides.insert("name", name.trimmed());
            writeAtomic(dataDirectory_ + "/theme-overrides/" + id + ".json", jsonBytes(overrides));
            entries_.append({id, directory, old.source, overrides});
            selectedId_ = id;
            draft_ = overrides;
            dirty_ = false;
            persistLibrary();
            // 另存已确认当前编辑，旧退出草稿不能在下次启动时切回原方案。
            QFile::remove(dataDirectory_ + "/theme-draft.json");
        } catch (...) {
            QDir(directory).removeRecursively();
            throw;
        }
        return report(QStringLiteral("已另存为新主题"));
    } catch (const QString& error) {
        return report(error, true);
    }
}
bool ThemeStore::removeSelected() {
    try {
        const auto entry = selected();
        require(entry, QStringLiteral("请先选择主题"));
        const QString id = entry->id;
        const QString runtimeFile = dataDirectory_ + "/theme-runtime.json";
        if (QFileInfo::exists(runtimeFile)) {
            const auto runtime = parseObject(readFile(runtimeFile, 65536));
            require(runtime.value("themeId").toString() != id, QStringLiteral("此主题正在使用，请先应用其他主题后再删除"));
        }
        // 将源文件和独立调整一同送入回收站，保留恢复主题所需的完整内容。
        const QString overridePath = dataDirectory_ + "/theme-overrides/" + id + ".json";
        if (QFileInfo::exists(overridePath)) writeAtomic(entry->directory + "/user-overrides.json", readFile(overridePath, 65536));
        require(QFile::moveToTrash(entry->directory), QStringLiteral("无法将主题移到回收站，主题已保留"));
        QFile::remove(overridePath);
        for (qsizetype i = 0; i < entries_.size(); ++i) if (entries_[i].id == id) { entries_.removeAt(i); break; }
        selectedId_ = entries_.isEmpty() ? QString() : entries_.first().id;
        draft_ = selected() ? selected()->overrides : QJsonObject();
        dirty_ = false;
        QFile::remove(dataDirectory_ + "/theme-draft.json");
        persistLibrary();
        return report(QStringLiteral("主题已移到回收站"));
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::preparePayload(int physicalWidth, int physicalHeight) {
    try {
        const auto entry = selected();
        require(entry, QStringLiteral("请先选择主题"));
        QString css = asset("windows/assets/dream-skin.css");
        QFile localCss(":/compatibility/windows-local.css");
        if (localCss.open(QIODevice::ReadOnly)) css += "\n" + decodeUtf8(localCss.readAll());
        const QString cssPath = entry->directory + "/theme.css";
        if (QFileInfo::exists(cssPath)) css += "\n" + compileCss(readFile(cssPath, 262144));
        return buildPayload(effective(), imagePath(*entry, draft_), css, selectedId_, physicalWidth, physicalHeight);
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::prepareActivePayload(int physicalWidth, int physicalHeight) {
    try {
        const auto runtime = parseObject(readFile(dataDirectory_ + "/theme-runtime.json", 1024 * 1024));
        require(runtime.value("themeConfig").isObject(), QStringLiteral("已应用主题没有可重建的快照，请重新应用一次主题"));
        const QString imageRelative = runtime.value("sourceImageFile").toString();
        const QString cssRelative = runtime.value("compiledCssFile").toString();
        for (const QString& relative : {imageRelative, cssRelative}) {
            require(!relative.isEmpty() && !QDir::isAbsolutePath(relative) && !relative.contains(':') && !relative.contains('\\') && !relative.split('/').contains(".."), QStringLiteral("已应用主题快照路径无效"));
            const QFileInfo file(dataDirectory_ + "/" + relative);
            require(!file.isSymLink() && file.canonicalFilePath().startsWith(QFileInfo(dataDirectory_).canonicalFilePath() + "/", Qt::CaseInsensitive), QStringLiteral("已应用主题快照超出数据目录"));
        }
        const QString cachedCss = decodeUtf8(readFile(dataDirectory_ + "/" + cssRelative, 4 * 1024 * 1024));
        // 换肤工具升级或窗口放大时更新基础兼容样式，社区样式继续使用已应用快照，避免带入未保存草稿。
        QString css = asset("windows/assets/dream-skin.css");
        QFile localCss(":/compatibility/windows-local.css");
        if (localCss.open(QIODevice::ReadOnly)) css += "\n" + decodeUtf8(localCss.readAll());
        const int communityStart = cachedCss.indexOf("@layer dreamskin-community {");
        if (communityStart >= 0) css += "\n" + cachedCss.mid(communityStart);
        const QString expectedRevision = runtime.value("revision").toString();
        require(!expectedRevision.isEmpty(), QStringLiteral("已应用主题缺少快照修订"));
        return buildPayload(runtime.value("themeConfig").toObject(), dataDirectory_ + "/" + imageRelative, css, runtime.value("themeId").toString(), physicalWidth, physicalHeight, expectedRevision);
    } catch (const QString& error) {
        return report(error, true);
    }
}

bool ThemeStore::buildPayload(QJsonObject theme, const QString& image, const QString& css, const QString& themeId, int physicalWidth, int physicalHeight, const QString& expectedRevision) {
    try {
        require(physicalWidth >= 320 && physicalHeight >= 240 && physicalWidth <= 16384 && physicalHeight <= 16384 && qint64(physicalWidth) * physicalHeight <= 50000000, QStringLiteral("显示缓存尺寸无效"));
        const QSize original = checkImage(image);
        const auto metadata = analyzeImage(image, original);
        theme.insert("artMetadata", metadata);
        const auto imageInfo = QFileInfo(image);
        const QByteArray imageIdentity = (image + QString::number(imageInfo.size()) + QString::number(imageInfo.lastModified().toMSecsSinceEpoch())).toUtf8();
        theme.insert("artKey", hash(imageIdentity));

        const auto art = theme.value("art").toObject();
        const QByteArray displayIdentity = imageIdentity + "full-aspect-v3:" + QByteArray::number(physicalWidth) + "x" + QByteArray::number(physicalHeight) + jsonBytes(art);
        const QString displayPath = dataDirectory_ + "/theme-display/" + hash(displayIdentity) + ".image";
        if (!QFileInfo::exists(displayPath)) {
            // 保留完整画面比例，让各个主题表面自行 cover 和定位，避免预裁剪后二次裁剪。
            const double factor = std::min(1., std::max(double(physicalWidth) / original.width(), double(physicalHeight) / original.height()));
            const QSize scaled(std::max(1, qCeil(original.width() * factor)), std::max(1, qCeil(original.height() * factor)));
            QImageReader reader(image);
            reader.setAutoTransform(true);
            reader.setScaledSize(scaled.boundedTo(original));
            const QImage bitmap = reader.read();
            require(!bitmap.isNull(), QStringLiteral("无法解码背景图片"));
            QByteArray encoded;
            QBuffer buffer(&encoded);
            buffer.open(QIODevice::WriteOnly);
            require(bitmap.save(&buffer, bitmap.hasAlphaChannel() ? "PNG" : "JPEG", 95), QStringLiteral("无法编码显示背景"));
            writeAtomic(displayPath, encoded);
        }
        const QByteArray displayBytes = readFile(displayPath, 20 * 1024 * 1024);
        const QString displayMime = displayBytes.startsWith("\x89PNG") ? "image/png" : "image/jpeg";
        const QString artData = "data:" + displayMime + ";base64," + QString::fromLatin1(displayBytes.toBase64());
        QString script = asset("windows/assets/renderer-inject.js");
        const QString revision = hash(script.toUtf8() + css.toUtf8() + jsonBytes(theme) + displayIdentity).left(24);
        const QString relative = "theme-cache/" + revision + "/theme.js";
        script.replace("__DREAM_SKIN_CSS_JSON__", jsString(css));
        script.replace("__DREAM_SKIN_ART_JSON__", jsString(artData));
        script.replace("__DREAM_SKIN_THEME_JSON__", QString::fromUtf8(jsonBytes(theme)));
        script.replace("__DREAM_SKIN_VERSION_JSON__", jsString("1.5.21"));
        script.replace("__DREAM_SKIN_STYLE_REVISION_JSON__", jsString(hash(css.toUtf8()).left(24)));
        script.replace("__DREAM_SKIN_PAYLOAD_REVISION_JSON__", jsString(revision));
        const QByteArray payload = script.toUtf8();
        require(payload.size() <= 24 * 1024 * 1024, QStringLiteral("主题注入载荷超过 24 MiB"));
        require(!script.contains("__DREAM_SKIN_"), QStringLiteral("主题模板仍有未替换字段"));
        writeAtomic(dataDirectory_ + "/" + relative, payload);
        const QString cssRelative = "theme-cache/" + revision + "/theme.css";
        writeAtomic(dataDirectory_ + "/" + cssRelative, css.toUtf8());
        const QString imageRelative = QDir(dataDirectory_).relativeFilePath(image);
        require(!imageRelative.split('/').contains("..") && !QDir::isAbsolutePath(imageRelative), QStringLiteral("背景原图超出主题数据目录"));
        // 重图处理始终在锁外，只有最后的小索引发布与界面进程互斥。
        QLockFile publisher(dataDirectory_ + "/theme-runtime.lock");
        require(publisher.tryLock(10000), QStringLiteral("主题运行配置正在由其他进程保存，请稍后重试"));
        const QString runtimeFile = dataDirectory_ + "/theme-runtime.json";
        if (!expectedRevision.isEmpty()) {
            // 窗口放大时的旧快照可能晚于用户新选择完成；不能让迟到的缓存切回旧主题。
            if (!QFileInfo::exists(runtimeFile) || parseObject(readFile(runtimeFile, 1024 * 1024)).value("revision").toString() != expectedRevision) {
                return report(QStringLiteral("主题已变化，已放弃过期显示缓存"));
            }
        }
        // 最后原子切换小索引，主机不会读到尚未完成的脚本或图片。
        writeAtomic(runtimeFile, jsonBytes({{"revision", revision}, {"themeId", themeId}, {"themeName", theme.value("name")}, {"payloadFile", relative}, {"imageWidth", physicalWidth}, {"imageHeight", physicalHeight}, {"sourceImageFile", imageRelative}, {"compiledCssFile", cssRelative}, {"themeConfig", theme}}));
        return report(QStringLiteral("主题已准备好"));
    } catch (const QString& error) {
        return report(error, true);
    }
}
