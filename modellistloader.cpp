#include "modellistloader.h"

#include "llmapi.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace {
constexpr int kRequestTimeoutMs = 30000;
}

ModelListLoader::ModelListLoader(QObject *parent)
    : QObject(parent) {
}

void ModelListLoader::loadModels(int requestId, const QString &baseUrl, const QString &apiKey,
                                 const QString &proxyText) {
    const QUrl url = LlmApi::buildApiUrl(baseUrl, QStringLiteral("models"));
    bool proxyOk = false;
    const QNetworkProxy proxy = LlmApi::proxyFromText(proxyText, &proxyOk);
    QString error;
    if (!url.isValid() || url.isEmpty())
        error = tr("Invalid API base URL.");
    else if (!proxyOk)
        error = tr("Invalid proxy setting.");
    if (!error.isEmpty()) {
        QTimer::singleShot(0, this, [this, requestId, error]() { emit loadFailed(requestId, error); });
        return;
    }

    // Отдельный менеджер на запрос: прокси задается на уровне менеджера.
    auto *manager = new QNetworkAccessManager(this);
    manager->setProxy(proxy);

    QNetworkRequest request(url);
    const QByteArray authorization = LlmApi::authorizationHeader(apiKey);
    if (!authorization.isEmpty())
        request.setRawHeader("Authorization", authorization);
    request.setTransferTimeout(kRequestTimeoutMs);

    QNetworkReply *reply = manager->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, requestId, reply, manager]() {
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError networkError = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString errorString = reply->errorString();
        reply->deleteLater();
        manager->deleteLater();

        if (networkError != QNetworkReply::NoError) {
            QString message;
            if (networkError == QNetworkReply::OperationCanceledError
                || networkError == QNetworkReply::TimeoutError) {
                message = tr("Failed to load models: request timed out.");
            } else {
                const QString apiError = LlmApi::extractErrorMessage(payload);
                const QString details = apiError.isEmpty() ? errorString : apiError;
                message = httpStatus > 0
                    ? tr("Failed to load models (HTTP %1): %2").arg(httpStatus).arg(details)
                    : tr("Failed to load models: %1").arg(details);
            }
            emit loadFailed(requestId, message);
            return;
        }

        bool ok = false;
        const ModelInfoList models = LlmApi::parseModelList(payload, &ok);
        if (!ok) {
            emit loadFailed(requestId, tr("Invalid response format."));
            return;
        }
        emit modelsLoaded(requestId, models);
    });
}
