#pragma once

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMainWindow>
#include <QMap>
#include <QSet>
#include <QTextBrowser>

class QLabel;
class QEvent;
class QLineEdit;
class QListWidget;
class QPushButton;
class QResizeEvent;
class QTimer;
class TdClient;

// Message history view; serves downloaded pictures as "tdimg:<key>" resources.
class ChatView : public QTextBrowser {
    Q_OBJECT
public:
    using QTextBrowser::QTextBrowser;
    QHash<QString, QImage> images;
    int cardWidth(bool leftWithAvatars = false) const;

signals:
    void widthChanged();

protected:
    QVariant loadResource(int type, const QUrl &name) override;
    void resizeEvent(QResizeEvent *event) override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void onUpdate(const QJsonObject &update);
    void onChatSelected();
    void onSend();
    void onFilter(const QString &text);
    void onAnchorClicked(const QUrl &url);
    void onHistoryScrolled(int value);
    void openSettings();
    void openMediaPicker();
    void rebuildChatList();
    void renderMessages();

private:
    struct Chat {
        qint64 id = 0;
        QString title;
        qint64 order = 0;
        QString lastText;
        qint64 lastMessageDate = 0;
        qint64 lastReadOutbox = 0;
        int unread = 0;
        int photoFileId = 0;
    };

    Chat &chatRef(qint64 id);
    void handleAuth(const QJsonObject &state);
    void authRequest(const QJsonObject &request);
    void setChatPositions(Chat &chat, const QJsonArray &positions);
    void setChatPosition(Chat &chat, const QJsonObject &position);
    void setLastMessage(Chat &chat, const QJsonObject &message);
    void loadMoreChats(int round);
    void loadHistory(qint64 chatId, qint64 fromMessageId, int wanted);
    void addMessage(const QJsonObject &message);
    void scheduleChatListRebuild();
    void scheduleRender();
    QIcon chatIcon(const Chat &chat);
    void updateChatHeader();
    void updateChatLayout();
    void updateJumpButton();
    void sendContent(qint64 chatId, const QJsonObject &content);
    QIcon senderAvatar(const QJsonObject &message);
    QString senderName(const QJsonObject &message) const;
    QString replyPreview(const QJsonObject &message) const;
    QString messageBody(const QJsonObject &content, int &mediaWidth);
    QString imageHtml(const QJsonObject &file, int maxSide, const QString &href, int &mediaWidth,
                      const QJsonObject &minithumbnail = QJsonObject());
    QString fileLinks(const QJsonObject &file, const QString &name, const QString &openText);

    TdClient *td_ = nullptr;
    QJsonObject authState_;

    QHash<qint64, Chat> chats_;
    QHash<qint64, QString> users_;
    QHash<qint64, int> userPhotoFiles_;
    QHash<int, QIcon> userAvatars_;
    QSet<int> userAvatarsRequested_;
    QHash<qint64, QIcon> avatars_;        // real chat photos, by chat id
    QHash<qint64, QIcon> initials_;       // generated avatars, by chat id
    QSet<int> avatarRequested_;           // file ids

    qint64 currentChat_ = 0;
    QMap<qint64, QJsonObject> messages_;  // messages of the open chat, by id
    QSet<qint64> viewed_;
    bool loadingHistory_ = false;
    bool historyEnd_ = false;
    bool rendering_ = false;
    bool leftWithAvatars_ = false;
    QSet<int> imageRequested_;
    QSet<int> imageFailed_;
    QHash<int, QString> fileNames_;

    QListWidget *chatList_ = nullptr;
    QLineEdit *filter_ = nullptr;
    QLabel *chatAvatar_ = nullptr;
    QLabel *chatTitle_ = nullptr;
    ChatView *view_ = nullptr;
    QLineEdit *input_ = nullptr;
    QPushButton *sendButton_ = nullptr;
    QPushButton *mediaButton_ = nullptr;
    QPushButton *jumpButton_ = nullptr;
    QLabel *connection_ = nullptr;
    QTimer *rebuildTimer_ = nullptr;
    QTimer *renderTimer_ = nullptr;
};
