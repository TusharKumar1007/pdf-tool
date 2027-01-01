#pragma once

#include "engines/pdf/PdfFormEngine.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

namespace pdfstudio {

class FormsPanel : public QWidget {
    Q_OBJECT
public:
    explicit FormsPanel(QWidget* parent = nullptr);

    void setFields(const QVector<FormFieldInfo>& fields);
    QVector<FormFieldInfo> fields() const { return m_fields; }
    void applyTheme(AppTheme theme);

signals:
    void fieldJumpRequested(int pageIndex);
    void saveFilledRequested(bool flatten);
    void signPdfRequested();
    void insertImageRequested();
    void editLinksRequested();

private:
    void rebuildFieldWidgets();

    AppTheme m_theme = AppTheme::Dark;
    QVector<FormFieldInfo> m_fields;

    QLabel* m_headerLbl = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_listContainer = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QPushButton* m_signBtn = nullptr;
    QPushButton* m_insertImgBtn = nullptr;
    QPushButton* m_linksBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
    QPushButton* m_flattenBtn = nullptr;
};

} // namespace pdfstudio
