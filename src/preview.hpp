#pragma once
#include <QQuickPaintedItem>
#include <QPainter>
#include <QPainterPath>
#include <QFontMetrics>

/// <summary>在设置窗口中预览原卡片的颜色与字号，不创建桌面覆盖窗口。</summary>
class CardPreview : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QVariantMap settings READ settings WRITE setSettings NOTIFY settingsChanged)
    Q_PROPERTY(int previewState READ previewState WRITE setPreviewState NOTIFY previewStateChanged)
    // 进行中、完成和悬浮只改变预览内容，不修改实际应用参数。
    int previewState_ = 0;
    // 与编辑表单共用的已校验外观参数。
    QVariantMap settings_;
public:
    explicit CardPreview(QQuickItem* parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); }
    int previewState() const { return previewState_; }
    /// <summary>状态切换仅触发一次重绘，预览不依赖真实会话内容。</summary>
    void setPreviewState(int value) {
        if (previewState_ == value) return;
        previewState_ = value; update(); emit previewStateChanged();
    }
    QVariantMap settings() const { return settings_; }
    /// <summary>仅在参数发生变化时重绘，空闲时没有动画或持续刷新。</summary>
    void setSettings(const QVariantMap& value) {
        if (settings_ == value) return;
        settings_ = value; update(); emit settingsChanged();
    }
    /// <summary>按实际宽度绘制预览，长标题使用省略号，避免缩窄后文字溢出。</summary>
    void paint(QPainter* painter) override {
        painter->setRenderHint(QPainter::Antialiasing);
        QColor background(settings_.value("backgroundColor", "#52635B").toString());
        background.setAlphaF(settings_.value("opacity", .34).toDouble());
        QLinearGradient surface(0, 0, width(), height()); surface.setColorAt(0, background);
        background.setAlphaF(background.alphaF() * .78); surface.setColorAt(1, background);
        const QRectF card(1, 1, width() - 2, height() - 2);
        painter->setBrush(surface); painter->setPen(QColor("#85E9F6E1"));
        const auto radius = settings_.value("radius", 18).toDouble();
        painter->drawRoundedRect(card, radius, radius);
        QFont title(QStringLiteral("Microsoft YaHei UI"));
        title.setPixelSize(settings_.value("titleFontSize", 13).toInt()); title.setWeight(QFont::DemiBold);
        QFontMetrics metrics(title);
        QPainterPath text;
        text.addText(14, 14 + metrics.ascent(), title,
            metrics.elidedText(previewState_ == 1 ? QStringLiteral("外观设置已完成") : previewState_ == 2 ? QStringLiteral("继续查看任务详情") : QStringLiteral("正在完善外观设置"), Qt::ElideRight, qMax(0, int(width()) - 28)));
        QLinearGradient gradient(14, 0, width() - 14, 0);
        gradient.setColorAt(0, QColor(settings_.value("titleStartColor", "#AFF8DB").toString()));
        gradient.setColorAt(1, QColor(settings_.value("titleEndColor", "#FFE19F").toString()));
        painter->fillPath(text, gradient);
        QFont subtitle = title; subtitle.setWeight(QFont::Normal);
        subtitle.setPixelSize(settings_.value("subtitleFontSize", 12).toInt());
        painter->setFont(subtitle); painter->setPen(QColor(settings_.value("subtitleColor", "#EDF1E9").toString()));
        const auto body = QFontMetrics(subtitle).elidedText(previewState_ == 1 ? QStringLiteral("当前任务已完成") : previewState_ == 2 ? QStringLiteral("点击任务可返回会话") : QStringLiteral("正在应用当前方案"), Qt::ElideRight, qMax(0, int(width()) - 28));
        painter->drawText(QPointF(14, 24 + metrics.height() + QFontMetrics(subtitle).ascent()), body);
    }
signals:
    void settingsChanged();
    void previewStateChanged();
};
