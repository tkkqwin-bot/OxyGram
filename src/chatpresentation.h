#pragma once

#include <QDate>
#include <QImage>
#include <QStyledItemDelegate>
#include <QTextCursor>

class QPalette;

enum ChatItemRole {
    ChatIdRole = Qt::UserRole + 1,
    ChatTitleRole,
    ChatPreviewRole,
    ChatTimeRole,
    ChatUnreadRole,
};

inline constexpr int MessageAvatarGutter = 42;

class ChatListDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

struct MessageCard {
    QImage avatar;
    QString bodyHtml;
    QString plainText;
    QString author;
    QString quote;
    QString time;
    QString status;
    int mediaWidth = 0;
    bool outgoing = false;
    bool grouped = false;
};

class ChatTranscript {
public:
    ChatTranscript(QTextDocument &document, const QPalette &palette, int cardWidth, bool leftWithAvatars);
    void addDay(QDate date);
    void addMessage(const MessageCard &message);
    void showEmpty(bool chatSelected);

private:
    void gap(int height);

    QTextCursor cursor_;
    QColor ink_;
    QColor muted_;
    QColor paper_;
    QColor accent_;
    QColor link_;
    int cardWidth_;
    bool leftWithAvatars_;
};
