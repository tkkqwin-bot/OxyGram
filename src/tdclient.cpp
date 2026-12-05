#include "tdclient.h"

#include <QFile>
#include <QJsonDocument>

#include <td/telegram/td_json_client.h>

void TdReceiver::run()
{
    while (running_) {
        const char *result = td_receive(1.0);
        if (result != nullptr) {
            emit received(QByteArray(result));
        }
    }
}

TdClient::TdClient(QObject *parent)
    : QObject(parent)
{
    execute(QJsonObject{{"@type", "setLogVerbosityLevel"}, {"new_verbosity_level", 1}});
    clientId_ = td_create_client_id();

    connect(&receiver_, &TdReceiver::received, this, &TdClient::onReceived, Qt::QueuedConnection);
    receiver_.start();

    // Any request wakes the client up and makes it start sending updates.
    send(QJsonObject{{"@type", "getOption"}, {"name", "version"}});
}

TdClient::~TdClient()
{
    send(QJsonObject{{"@type", "close"}});
    receiver_.stop();
    receiver_.wait();
}

void TdClient::send(QJsonObject request, Handler handler)
{
    if (handler) {
        const qint64 extra = nextExtra_++;
        handlers_.insert(extra, std::move(handler));
        request.insert("@extra", extra);
    }
    const QByteArray data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    td_send(clientId_, data.constData());
}

void TdClient::execute(const QJsonObject &request)
{
    const QByteArray data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    td_execute(data.constData());
}

void TdClient::onReceived(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.isEmpty()) {
        return;
    }
    if (object.contains("@extra")) {
        const qint64 extra = object.value("@extra").toInteger();
        auto it = handlers_.find(extra);
        if (it != handlers_.end()) {
            Handler handler = std::move(it.value());
            handlers_.erase(it);
            handler(object);
        }
        return;
    }
    emit update(object);
}

void TdClient::downloadFile(int fileId, int priority, PathHandler done)
{
    if (fileId == 0) {
        done(QString());
        return;
    }
    const auto cached = filePaths_.constFind(fileId);
    if (cached != filePaths_.cend() && QFile::exists(cached.value())) {
        done(cached.value());
        return;
    }
    QList<PathHandler> &waiters = fileWaiters_[fileId];
    waiters.append(std::move(done));
    if (waiters.size() > 1) {
        return;  // already downloading
    }
    send(QJsonObject{
        {"@type", "downloadFile"},
        {"file_id", fileId},
        {"priority", priority},
        {"offset", 0},
        {"limit", 0},
        {"synchronous", true},
    }, [this, fileId](const QJsonObject &result) {
        QString path;
        const QJsonObject local = result.value("local").toObject();
        if (result.value("@type").toString() == QLatin1String("file")
            && local.value("is_downloading_completed").toBool()) {
            path = local.value("path").toString();
            filePaths_.insert(fileId, path);
        }
        const QList<PathHandler> waiters = fileWaiters_.take(fileId);
        for (const PathHandler &handler : waiters) {
            handler(path);
        }
    });
}
