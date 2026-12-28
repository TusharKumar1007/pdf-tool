#include "core/SingleInstance.hpp"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>

namespace pdfstudio {

SingleInstance::SingleInstance(const QString& serverName, QObject* parent)
    : QObject(parent), m_serverName(serverName) {}

SingleInstance::~SingleInstance() {
    if (m_server) {
        m_server->close();
        delete m_server;
        m_server = nullptr;
    }
}

QString SingleInstance::defaultServerName() {
    const QByteArray user = qgetenv("USERNAME");
    const QByteArray fallbackUser = user.isEmpty() ? qgetenv("USER") : user;
    const QByteArray hash =
        QCryptographicHash::hash(fallbackUser, QCryptographicHash::Sha256).toHex().left(16);
    return QStringLiteral("PdfStudio_SingleInstance_%1").arg(QString::fromLatin1(hash));
}

bool SingleInstance::notifyExistingInstance(const QStringList& pdfPaths, int timeoutMs) const {
    QLocalSocket socket;
    socket.connectToServer(m_serverName);
    if (!socket.waitForConnected(timeoutMs)) {
        return false;
    }

    QJsonArray pathsArray;
    for (const QString& p : pdfPaths) {
        if (!p.isEmpty()) {
            pathsArray.append(p);
        }
    }
    QJsonObject payload;
    payload.insert(QStringLiteral("paths"), pathsArray);

    const QByteArray data = QJsonDocument(payload).toJson(QJsonDocument::Compact) + '\n';
    socket.write(data);
    socket.flush();
    socket.waitForBytesWritten(timeoutMs);
    socket.disconnectFromServer();
    if (socket.state() != QLocalSocket::UnconnectedState) {
        socket.waitForDisconnected(timeoutMs);
    }
    return true;
}

bool SingleInstance::startServer() {
    if (m_server && m_server->isListening()) {
        return true;
    }
    if (!m_server) {
        m_server = new QLocalServer(this);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);
        connect(m_server, &QLocalServer::newConnection,
                this, &SingleInstance::handleNewConnection);
    }

    if (m_server->listen(m_serverName)) {
        m_lastError.clear();
        return true;
    }

    // Attempt stale-socket recovery only if no live instance responds
    if (m_server->serverError() == QAbstractSocket::AddressInUseError) {
        QLocalServer::removeServer(m_serverName);
        if (m_server->listen(m_serverName)) {
            m_lastError.clear();
            return true;
        }
    }

    m_lastError = m_server->errorString();
    return false;
}

void SingleInstance::handleNewConnection() {
    while (m_server && m_server->hasPendingConnections()) {
        QLocalSocket* client = m_server->nextPendingConnection();
        if (!client) {
            continue;
        }

        auto buffer = std::make_shared<QByteArray>();
        auto processed = std::make_shared<bool>(false);

        auto tryFlush = [this, client, buffer, processed]() {
            if (*processed) {
                return;
            }
            const qsizetype newlineIdx = buffer->indexOf('\n');
            if (newlineIdx >= 0) {
                *processed = true;
                processPayload(buffer->left(newlineIdx));
                client->disconnectFromServer();
            }
        };

        connect(client, &QLocalSocket::readyRead, this, [client, buffer, tryFlush]() {
            buffer->append(client->readAll());
            tryFlush();
        });

        connect(client, &QLocalSocket::disconnected, this, [this, client, buffer, processed]() {
            if (!*processed) {
                buffer->append(client->readAll());
                const QByteArray trimmed = buffer->trimmed();
                if (!trimmed.isEmpty()) {
                    *processed = true;
                    processPayload(trimmed);
                }
            }
            client->deleteLater();
        });

        // In case bytes arrived before readyRead was connected
        if (client->bytesAvailable() > 0) {
            buffer->append(client->readAll());
            tryFlush();
        }
    }
}

void SingleInstance::processPayload(const QByteArray& raw) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        emit activateRequested();
        return;
    }

    const QJsonArray arr = doc.object().value(QStringLiteral("paths")).toArray();
    QStringList paths;
    paths.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        if (v.isString()) {
            const QString path = v.toString();
            if (!path.isEmpty()) {
                paths.append(path);
            }
        }
    }

    if (paths.isEmpty()) {
        emit activateRequested();
    } else {
        emit filesReceived(paths);
    }
}

} // namespace pdfstudio
