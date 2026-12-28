#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "settings/SettingsService.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

namespace pdfstudio {

class SearchBar : public QWidget {
    Q_OBJECT
public:
    explicit SearchBar(QWidget* parent = nullptr);

    void activate();
    void setResultSummary(int currentIndex, int totalCount);
    void setSearching(bool searching);
    void applyTheme(AppTheme theme);

signals:
    void searchRequested(const QString& query, pdfstudio::SearchOptions options);
    void nextRequested();
    void prevRequested();
    void closed();

private:
    QLabel* m_searchIcon = nullptr;
    QLineEdit* m_input = nullptr;
    QCheckBox* m_caseCheck = nullptr;
    QCheckBox* m_wholeWordCheck = nullptr;
    QLabel* m_countLabel = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QPushButton* m_closeBtn = nullptr;
};

} // namespace pdfstudio
