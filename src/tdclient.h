#pragma once

#include <QHash>
#include <QList>
#include <QJsonObject>
#include <QObject>
#include <QThread>

#include <atomic>
#include <functional>

// Pulls raw JSON from TDLib in a background thread.
class TdReceiver : public QThread {
    Q_OBJECT
public:
    void stop() { running_ = false; }

signals:
    void received(const QByteArray &json);

protected:
    void run() override;

private:
    std::atomic<bool> running_{true};
};

// Thin Qt wrapper around TDLib's JSON interface.
class TdClient : public QObject {
    Q_OBJECT
public:
    using Handler = std::function<void(const QJsonObject &)>;
    using PathHandler = std::function<void(const QString &path)>;

    explicit TdClient(QObject *parent = nullptr);
    ~TdClient() override;

    // Sends a request; if a handler is given it gets the response object.
    void send(QJsonObject request, Handler handler = {});
    static void execute(const QJsonObject &request);

    // Downloads a file (or returns it from cache) and calls done with its
    // local path; an empty path means the download failed.
    void downloadFile(int fileId, int priority, PathHandler done);

signals:
    void update(const QJsonObject &object);

private slots:
    void onReceived(const QByteArray &json);

private:
    int clientId_;
    qint64 nextExtra_ = 1;
    QHash<qint64, Handler> handlers_;
    QHash<int, QString> filePaths_;
    QHash<int, QList<PathHandler>> fileWaiters_;
    TdReceiver receiver_;
};
