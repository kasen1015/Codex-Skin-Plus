#pragma once

#include <QObject>
#include <QJsonObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

/** 管理保留原样的主题源、独立用户调整、退出草稿和显示缓存。 */
class ThemeStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList themes READ themes NOTIFY changed)
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY changed)
    Q_PROPERTY(QUrl themesDirectoryUrl READ themesDirectoryUrl CONSTANT)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(bool noticeError READ noticeError NOTIFY changed)
public:
    /** 从独立数据目录读取主题与未完成草稿。 */
    explicit ThemeStore(const QString& dataDirectory, QObject* parent = nullptr);
    /** 返回用于方案列表的名称、编号和小尺寸缩略图。 */
    QVariantList themes() const;
    /** 返回包含当前草稿的界面预览参数。 */
    QVariantMap current() const;
    QString selectedId() const { return selectedId_; }
    /** 返回当前数据目录中的主题库地址，不依赖程序安装路径。 */
    QUrl themesDirectoryUrl() const { return QUrl::fromLocalFile(dataDirectory_ + "/themes"); }
    bool dirty() const { return dirty_; }
    QString notice() const { return notice_; }
    bool noticeError() const { return noticeError_; }
    /** 切换主题；存在草稿时需要显式允许放弃。 */
    Q_INVOKABLE bool selectTheme(QString id, bool discard = false);
    /** 打开本工具实际使用的主题库，不修改主题、方案或编辑草稿。 */
    Q_INVOKABLE bool openThemesDirectory();
    /** 按完整主题包合同校验 ZIP，原子提交复制后的主题。 */
    Q_INVOKABLE bool importZip(QUrl file);
    /** 只读旧主题库并复制到当前数据目录。 */
    Q_INVOKABLE bool importExisting();
    /** 修改指定业务颜色，写入当前独立草稿。 */
    Q_INVOKABLE bool setColor(QString name, QString hex);
    /** 设置壁纸可见比例，取值范围为零到一百。 */
    Q_INVOKABLE bool setTransparency(int value);
    /** 设置背景横向与纵向裁切位置，百分比取值零到一百，独立保存到当前方案。 */
    Q_INVOKABLE bool setImageFocus(int horizontal, int vertical);
    /** 保留上传原图，通过草稿关联新的背景。 */
    Q_INVOKABLE bool changeBackground(QUrl file);
    /** 保存当前独立调整，不改写原始主题文件。 */
    Q_INVOKABLE bool save();
    /** 保存退出草稿，不覆盖已经保存的方案。 */
    Q_INVOKABLE bool saveDraft();
    /** 将主题源与当前独立调整另存为新的本地方案。 */
    Q_INVOKABLE bool saveAs(QString name);
    /** 将未应用的选中主题移到系统回收站。 */
    Q_INVOKABLE bool removeSelected();
    /** 从当前选中主题准备完整载荷，最后原子发布索引。 */
    Q_INVOKABLE bool preparePayload(int physicalWidth = 2560, int physicalHeight = 1440);
    /** 仅按已应用快照重建显示缓存，不读取选中主题或未应用草稿。 */
    Q_INVOKABLE bool prepareActivePayload(int physicalWidth, int physicalHeight);
signals:
    void changed();
private:
    /** 单个本地方案的源文件和已经确认保存的独立调整。 */
    struct Theme {
        QString id;             // 本地方案编号，另存时与原始主题编号独立。
        QString directory;      // 当前数据目录下的只读主题源副本。
        QJsonObject source;     // 原始主题配置，不写入界面草稿。
        QJsonObject overrides;  // 用户明确保存的方案调整。
    };
    QString dataDirectory_;      // 当前工具的独立设置目录。
    QList<Theme> entries_;        // 已加载的本地方案索引，不常驻背景位图。
    QString selectedId_;         // 界面选中的方案编号，允许与已应用主题不同。
    QJsonObject draft_;          // 当前方案尚未确认保存的编辑现场。
    bool dirty_ = false;         // 草稿是否包含未保存调整。
    QString notice_;            // 最近一次主题操作的反馈。
    bool noticeError_ = false;  // 最近一次主题操作是否失败。
    Theme* selected();
    const Theme* selected() const;
    QJsonObject effective() const;
    QString imagePath(const Theme& theme, const QJsonObject& overrides) const;
    bool loadLibrary();
    bool persistLibrary();
    bool copyExistingTheme(const QString& directory, QString* importedId);
    /** 从明确快照生成完整载荷，最后原子发布索引，避免暴露半成品。 */
    bool buildPayload(QJsonObject theme, const QString& image, const QString& css, const QString& themeId, int physicalWidth, int physicalHeight, const QString& expectedRevision = {});
    bool report(const QString& text, bool error = false);
};
