#pragma once

#include "settings/SettingsService.hpp"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

namespace pdfstudio {

class ToastBanner : public QFrame {
    Q_OBJECT
public:
    enum class Level { Info, Success, Warning, Error };
    explicit ToastBanner(QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void showMessage(const QString& text, Level level = Level::Info, int timeoutMs = 4500);

private:
    void restyle();

    QFrame* m_card = nullptr;
    QLabel* m_badge = nullptr;
    QLabel* m_label = nullptr;
    QPushButton* m_closeBtn = nullptr;
    QTimer m_timer;
    AppTheme m_theme = AppTheme::Light;
    Level m_level = Level::Info;
};

} // namespace pdfstudio
