#pragma once

#include "engines/pdf/PdfAnnotationEngine.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QListWidget>
#include <QStackedWidget>
#include <QWidget>

namespace pdfstudio {

/**
 * Displays all annotations in the open PDF inside the Reader's left panel.
 * Clicking an entry jumps straight to its page; the delete action removes it (undoable).
 */
class AnnotationsPanel : public QWidget {
    Q_OBJECT
public:
    explicit AnnotationsPanel(QWidget* parent = nullptr);

    void setAnnotations(const QVector<PdfAnnotation>& annotations);
    void applyTheme(AppTheme theme);

signals:
    void annotationSelected(int pageIndex);
    void deleteAnnotationRequested(const QString& annotationId);
    void annotationUpdated(pdfstudio::PdfAnnotation updated);

private:
    QStackedWidget* m_stack = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QListWidget* m_list = nullptr;
    AppTheme m_theme = AppTheme::Light;
    QVector<PdfAnnotation> m_annotations;
};

} // namespace pdfstudio
