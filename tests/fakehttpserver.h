#ifndef FAKEHTTPSERVER_H
#define FAKEHTTPSERVER_H

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QPair>
#include <QPointer>
#include <QQueue>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

// Минимальный HTTP/1.1 сервер для тестов: отвечает заранее заданными ответами по очереди.
class FakeHttpServer : public QObject {
public:
    struct Response {
        int status = 200;
        QByteArray reason = "OK";
        QList<QPair<QByteArray, QByteArray>> headers;
        QList<QByteArray> chunks;
        int chunkDelayMs = 0;
        bool hang = false;
        bool keepOpen = false; // не завершать ответ после последнего фрагмента
    };

    struct Request {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    FakeHttpServer() {
        QObject::connect(&server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = server.nextPendingConnection())
                handleConnection(socket);
        });
    }

    bool listen() { return server.listen(QHostAddress::LocalHost); }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1/v1").arg(server.serverPort()); }
    void enqueue(const Response &response) { responses.enqueue(response); }

    static Response json(int status, const QByteArray &body, const QByteArray &reason = "OK") {
        Response response;
        response.status = status;
        response.reason = reason;
        response.headers.append(qMakePair(QByteArray("Content-Type"), QByteArray("application/json")));
        response.chunks.append(body);
        return response;
    }

    static Response sse(const QList<QByteArray> &chunks, int chunkDelayMs = 0) {
        Response response;
        response.headers.append(qMakePair(QByteArray("Content-Type"), QByteArray("text/event-stream")));
        response.chunks = chunks;
        response.chunkDelayMs = chunkDelayMs;
        return response;
    }

    QList<Request> requests;

private:
    void handleConnection(QTcpSocket *socket) {
        auto *buffer = new QByteArray;
        QObject::connect(socket, &QTcpSocket::disconnected, socket, [socket, buffer]() {
            delete buffer;
            socket->deleteLater();
        });
        QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer]() {
            buffer->append(socket->readAll());
            const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;

            Request request;
            const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
            const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
            request.method = requestLine.value(0);
            request.path = requestLine.value(1);
            for (int i = 1; i < lines.size(); ++i) {
                const qsizetype colon = lines.at(i).indexOf(':');
                if (colon > 0) {
                    request.headers.insert(lines.at(i).left(colon).trimmed().toLower(),
                                           lines.at(i).mid(colon + 1).trimmed());
                }
            }
            const qsizetype contentLength = request.headers.value("content-length").toLongLong();
            if (buffer->size() < headerEnd + 4 + contentLength)
                return;
            request.body = buffer->mid(headerEnd + 4, contentLength);
            buffer->clear();
            requests.append(request);

            const Response response = responses.isEmpty() ? json(500, "{\"error\":\"no response queued\"}",
                                                                 "Internal Server Error")
                                                          : responses.dequeue();
            if (response.hang)
                return;
            QByteArray head = "HTTP/1.1 " + QByteArray::number(response.status) + ' ' + response.reason + "\r\n";
            for (const auto &header : response.headers)
                head += header.first + ": " + header.second + "\r\n";
            head += "Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
            socket->write(head);
            writeChunks(socket, response.chunks, 0, response.chunkDelayMs, response.keepOpen);
        });
    }

    void writeChunks(QTcpSocket *socket, const QList<QByteArray> &chunks, int index, int delayMs,
                     bool keepOpen) {
        if (socket->state() != QAbstractSocket::ConnectedState)
            return;
        if (index >= chunks.size()) {
            if (keepOpen)
                return;
            socket->write("0\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        const QByteArray &chunk = chunks.at(index);
        socket->write(QByteArray::number(chunk.size(), 16) + "\r\n" + chunk + "\r\n");
        socket->flush();
        QPointer<QTcpSocket> guard(socket);
        QTimer::singleShot(delayMs, this, [this, guard, chunks, index, delayMs, keepOpen]() {
            if (guard)
                writeChunks(guard, chunks, index + 1, delayMs, keepOpen);
        });
    }

    QTcpServer server;
    QQueue<Response> responses;
};

#endif // FAKEHTTPSERVER_H
