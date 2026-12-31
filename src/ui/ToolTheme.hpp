#pragma once

#include "settings/SettingsService.hpp"
#include "ui/Icons.hpp"

#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QString>
#include <QVector>
#include <QWidget>

namespace pdfstudio {

/**
 * Shared design tokens and reusable glass-card components for all 11 PDF tool screens.
 * Matches the #080A1A deep-navy / #171B38 glass-panel / 20px-radius design system
 * with per-tool accent color support.
 */
struct ToolTokens {
    QColor bg = QColor("#080A1A");
    QColor panel = QColor("#171B38");
    QColor panelHover = QColor("#1F244A");
    QColor inputBg = QColor("#0F1329");
    QColor border = QColor(255, 255, 255, 22);
    QColor textPrimary = QColor("#F8FAFC");
    QColor textSecondary = QColor("#94A3B8");
    QColor accent = QColor("#E8467C");
    QColor accentEnd = QColor("#B91C6A");
    bool isDark = true;

    static ToolTokens forTheme(AppTheme theme, const QColor& accent, const QColor& accentEnd = {});
};

/**
 * Builds scoped QSS for a tool screen root widget (deep-navy background,
 * #171B38 20px glass panels, 40px 10px-radius inputs, gradient primary buttons).
 */
QString buildToolScreenQss(const QString& rootObjectName, const ToolTokens& t);

/**
 * Header bar shared by all tool screens:
 * [‹ Back]  [Gradient Icon Tile]  [Title]  [File Chip]  ...  [Change file]
 */
class ToolHeaderBar : public QWidget {
    Q_OBJECT
public:
    ToolHeaderBar(const QString& title,
                  IconId iconId,
                  const QString& actionText,
                  QWidget* parent = nullptr);

    void setFileChip(const QString& text);
    void setActionVisible(bool visible);
    void addRightWidget(QWidget* w);
    void applyTokens(const ToolTokens& t);

signals:
    void backClicked();
    void actionClicked();

private:
    IconId m_iconId;
    QPushButton* m_backBtn = nullptr;
    QLabel* m_iconTile = nullptr;
    QLabel* m_titleLbl = nullptr;
    QLabel* m_fileChip = nullptr;
    QPushButton* m_actionBtn = nullptr;
    QHBoxLayout* m_rightSlot = nullptr;
};

/**
 * Sleek segmented control with accent gradient fill on the active segment.
 */
class ToolSegmentedControl : public QFrame {
    Q_OBJECT
public:
    explicit ToolSegmentedControl(const QStringList& labels, QWidget* parent = nullptr);

    [[nodiscard]] int currentIndex() const { return m_currentIndex; }
    void setCurrentIndex(int index, bool emitSignal = false);
    void applyTokens(const ToolTokens& t);

signals:
    void currentIndexChanged(int index);

private:
    void refreshStyles();

    QVector<QPushButton*> m_buttons;
    int m_currentIndex = 0;
    ToolTokens m_tokens;
};

/**
 * Smooth rounded slider with accent gradient fill, white thumb, and live value badge.
 */
class ToolValueSlider : public QWidget {
    Q_OBJECT
public:
    ToolValueSlider(const QString& label,
                    int minVal,
                    int maxVal,
                    int initialVal,
                    const QString& suffix,
                    QWidget* parent = nullptr);

    [[nodiscard]] int value() const;
    void setValue(int val);
    void applyTokens(const ToolTokens& t);

signals:
    void valueChanged(int value);

private:
    QLabel* m_label = nullptr;
    QLabel* m_valLabel = nullptr;
    QSlider* m_slider = nullptr;
    QString m_suffix;
};

/**
 * Row of circular color swatches + clickable hex chip for custom color picking.
 */
class ToolColorSwatches : public QWidget {
    Q_OBJECT
public:
    ToolColorSwatches(const QVector<QColor>& presets,
                      const QColor& initial,
                      QWidget* parent = nullptr);

    [[nodiscard]] QColor color() const { return m_color; }
    void setColor(const QColor& c, bool emitSignal = false);
    void applyTokens(const ToolTokens& t);

signals:
    void colorChanged(const QColor& color);

private:
    void refresh();

    QVector<QColor> m_presets;
    QVector<QPushButton*> m_swatchBtns;
    QPushButton* m_hexBtn = nullptr;
    QColor m_color;
    ToolTokens m_tokens;
};

/**
 * Centered compact preview navigation & zoom bar:
 * [ ‹  Page 1 of 12  ›  |  −  100%  + ]
 */
class ToolPreviewBar : public QFrame {
    Q_OBJECT
public:
    explicit ToolPreviewBar(QWidget* parent = nullptr);

    void setPageState(int oneBasedPage, int totalPages);
    void setZoomPercent(int percent);
    void applyTokens(const ToolTokens& t);

signals:
    void prevPageRequested();
    void nextPageRequested();
    void zoomOutRequested();
    void zoomInRequested();

private:
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QLabel* m_pageLbl = nullptr;
    QPushButton* m_zoomOutBtn = nullptr;
    QPushButton* m_zoomInBtn = nullptr;
    QLabel* m_zoomLbl = nullptr;
};

} // namespace pdfstudio
