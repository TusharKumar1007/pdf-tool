#pragma once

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

    void showMessage(const QString& text, Level level = Level::Info, int timeoutMs = 4500);

private:
    QLabel* m_label = nullptr;
    QPushButton* m_closeBtn = nullptr;
    QTimer m_timer;
};

} // namespace pdfstudio
