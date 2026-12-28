#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class QLocalServer;

namespace pdfstudio {

class SingleInstance : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(const QString& serverName = defaultServerName(),
                            QObject* parent = nullptr);
    ~SingleInstance() override;

    static QString defaultServerName();

    /// Returns true if an existing live instance accepted the payload.
    /// If pdfPaths is empty, asks the existing instance to bring its window to the front.
    bool notifyExistingInstance(const QStringList& pdfPaths, int timeoutMs = 800) const;

    /// Starts listening for messages from subsequent launches.
    /// Returns true on success.
    bool startServer();

    QString serverName() const { return m_serverName; }
    QString lastError() const { return m_lastError; }

signals:
    void filesReceived(const QStringList& filePaths);
    void activateRequested();

private:
    void handleNewConnection();
    void processPayload(const QByteArray& raw);

    QString m_serverName;
    QString m_lastError;
    QLocalServer* m_server = nullptr;
};

} // namespace pdfstudio
