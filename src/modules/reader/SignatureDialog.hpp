#pragma once

#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QCheckBox>
#include <QColor>
#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>

namespace pdfstudio {

class SignatureDrawPad;

class SignatureDialog : public QDialog {
    Q_OBJECT
public:
    explicit SignatureDialog(AppTheme theme = AppTheme::Dark, QWidget* parent = nullptr);

    QImage signatureImage() const { return m_resultImage; }
    // 0 = Current page, 1 = All pages, 2 = Custom range
    int applyScope() const;
    QString customPageRange() const;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void updateTypedPreview();
    void updateImagePreview();
    void chooseImageFile();
    void loadImageFromPath(const QString& path);
    void acceptSignature();
    static QImage trimTransparent(const QImage& src, int padding = 10);
    static QImage removePaperBackground(const QImage& src, int sensitivityPercent);

    AppTheme m_theme = AppTheme::Dark;
    QColor m_inkColor = QColor("#1E3A8A");
    QImage m_loadedImage;
    QImage m_resultImage;

    ToolSegmentedControl* m_modeSeg = nullptr;
    ToolColorSwatches* m_colors = nullptr;
    QStackedWidget* m_stack = nullptr;

    SignatureDrawPad* m_drawPad = nullptr;
    QLineEdit* m_typeEdit = nullptr;
    QLabel* m_typePreview = nullptr;

    QWidget* m_imgDropEmpty = nullptr;
    QLabel* m_imgPreview = nullptr;
    QWidget* m_imgControls = nullptr;
    QCheckBox* m_removeBgCheck = nullptr;
    ToolValueSlider* m_bgSensitivity = nullptr;

    ToolSegmentedControl* m_scopeSeg = nullptr;
    QLineEdit* m_rangeEdit = nullptr;
    QPushButton* m_applyBtn = nullptr;
};

/**
 * Lightweight modal dialog for interactive 60-FPS drag & corner-resize signature
 * placement over a single cached page image (freed immediately on close — zero leaks).
 */
class SignaturePlacementDialog : public QDialog {
    Q_OBJECT
public:
    SignaturePlacementDialog(const QImage& pageImage,
                             const QImage& sigImage,
                             int displayPageNumber,
                             int totalTargetPages,
                             AppTheme theme = AppTheme::Dark,
                             QWidget* parent = nullptr);

    // Returns normalized rect in [0..1] page coordinates (top-left origin)
    QRectF normalizedRect() const { return m_normRect; }
    // Returns the final (possibly rotated) image to embed
    QImage placedImage() const { return m_sigImage; }

private:
    QImage m_sigImage;
    QRectF m_normRect{0.62, 0.82, 0.28, 0.08};
};

} // namespace pdfstudio
