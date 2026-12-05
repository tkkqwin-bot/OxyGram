#include "mainwindow.h"
#include "settingsdialog.h"
#include "tdclient.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QSysInfo>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>

namespace {

constexpr int kChatIdRole = Qt::UserRole + 1;
constexpr int kAvatarSize = 40;

QIcon themedIcon(const char *name, QStyle::StandardPixmap fallback)
{
    return QIcon::fromTheme(QString::fromLatin1(name), qApp->style()->standardIcon(fallback));
}

// Round "avatar" with initials, coloured like KDE 4 accent colours.
QIcon initialsAvatar(qint64 id, const QString &title)
{
    static const QColor colors[] = {
        QColor(67, 172, 232), QColor(224, 83, 51), QColor(119, 183, 83), QColor(232, 154, 46),
        QColor(146, 99, 186), QColor(46, 168, 160), QColor(201, 79, 124),
    };
    const QColor color = colors[static_cast<quint64>(id) % (sizeof(colors) / sizeof(colors[0]))];

    QString initials;
    const QStringList words = title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &word : words) {
        if (initials.size() >= 2) {
            break;
        }
        if (word.at(0).isLetterOrNumber()) {
            initials += word.at(0).toUpper();
        }
    }
    if (initials.isEmpty()) {
        initials = QStringLiteral("?");
    }

    QPixmap pixmap(kAvatarSize, kAvatarSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient gradient(0, 0, 0, kAvatarSize);
    gradient.setColorAt(0, color.lighter(125));
    gradient.setColorAt(1, color.darker(110));
    painter.setPen(QPen(color.darker(140), 1));
    painter.setBrush(gradient);
    painter.drawEllipse(QRectF(1.5, 1.5, kAvatarSize - 3, kAvatarSize - 3));
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(15);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(pixmap.rect(), Qt::AlignCenter, initials);
    return QIcon(pixmap);
}

// Real photo cropped into a circle with a thin Oxygen-like rim.
QIcon roundAvatar(const QImage &image)
{
    QPixmap pixmap(kAvatarSize, kAvatarSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF circle(1.5, 1.5, kAvatarSize - 3, kAvatarSize - 3);
    QPainterPath clip;
    clip.addEllipse(circle);
    painter.save();
    painter.setClipPath(clip);
    const QImage scaled = image.scaled(kAvatarSize, kAvatarSize, Qt::KeepAspectRatioByExpanding,
                                       Qt::SmoothTransformation);
    painter.drawImage((kAvatarSize - scaled.width()) / 2, (kAvatarSize - scaled.height()) / 2, scaled);
    painter.restore();
    painter.setPen(QPen(QColor(0, 0, 0, 70), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(circle);
    return QIcon(pixmap);
}

QString formatDuration(int seconds)
{
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString linkify(const QString &plain)
{
    static const QRegularExpression url(QStringLiteral(R"(((?:https?://|t\.me/)[^\s<]+))"));
    QString html = plain.toHtmlEscaped();
    html.replace(url, QStringLiteral("<a href=\"\\1\">\\1</a>"));
    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    return html;
}

// Short plain-text description, used for chat list previews.
QString contentText(const QJsonObject &content)
{
    const QString type = content.value("@type").toString();
    if (type == QLatin1String("messageText")) {
        return content.value("text").toObject().value("text").toString();
    }
    static const QHash<QString, QString> names = {
        {"messagePhoto", "[Фото]"},       {"messageVideo", "[Видео]"},
        {"messageDocument", "[Файл]"},    {"messageSticker", "[Стикер]"},
        {"messageVoiceNote", "[Голосовое]"}, {"messageVideoNote", "[Кружок]"},
        {"messageAnimation", "[GIF]"},    {"messageAudio", "[Аудио]"},
        {"messagePoll", "[Опрос]"},       {"messageLocation", "[Геопозиция]"},
        {"messageContact", "[Контакт]"},  {"messageCall", "[Звонок]"},
    };
    QString text = names.value(type, QStringLiteral("[%1]").arg(type.mid(7)));
    if (type == QLatin1String("messageSticker")) {
        text += QLatin1Char(' ') + content.value("sticker").toObject().value("emoji").toString();
    } else if (type == QLatin1String("messageDocument")) {
        text += QLatin1Char(' ') + content.value("document").toObject().value("file_name").toString();
    }
    const QString caption = content.value("caption").toObject().value("text").toString();
    if (!caption.isEmpty()) {
        text += QLatin1Char(' ') + caption;
    }
    return text;
}

bool isMainList(const QJsonObject &position)
{
    return position.value("list").toObject().value("@type").toString() == QLatin1String("chatListMain");
}

int fileId(const QJsonObject &file)
{
    return file.value("id").toInt();
}

}  // namespace

QVariant ChatView::loadResource(int type, const QUrl &name)
{
    if (type == QTextDocument::ImageResource && name.scheme() == QLatin1String("tdimg")) {
        return images.value(name.path());
    }
    return QTextBrowser::loadResource(type, name);
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Oxygram"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("internet-telephony"),
                                   QIcon::fromTheme(QStringLiteral("kopete"))));
    resize(980, 680);

    // Menus, KDE 4 style
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&Файл"));
    QAction *quit = fileMenu->addAction(themedIcon("application-exit", QStyle::SP_DialogCloseButton),
                                        QStringLiteral("В&ыход"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, qApp, &QApplication::quit);

    QMenu *settingsMenu = menuBar()->addMenu(QStringLiteral("&Настройка"));
    QAction *configure = settingsMenu->addAction(themedIcon("configure", QStyle::SP_FileDialogDetailedView),
                                                 QStringLiteral("&Настроить Oxygram..."));
    configure->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+,")));
    connect(configure, &QAction::triggered, this, &MainWindow::openSettings);

    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Справка"));
    QAction *about = helpMenu->addAction(themedIcon("help-about", QStyle::SP_MessageBoxInformation),
                                         QStringLiteral("&О программе Oxygram"));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("О программе Oxygram"),
                           QStringLiteral("<b>Oxygram 0.2</b><br>Нативный клиент Telegram на TDLib и Qt6,"
                                          " в духе KDE 4 / Oxygen."));
    });

    // Left: search + chat list
    auto *left = new QWidget;
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    filter_ = new QLineEdit;
    filter_->setPlaceholderText(QStringLiteral("Поиск..."));
    filter_->setClearButtonEnabled(true);
    filter_->addAction(themedIcon("edit-find", QStyle::SP_FileDialogContentsView), QLineEdit::LeadingPosition);
    chatList_ = new QListWidget;
    chatList_->setIconSize(QSize(kAvatarSize, kAvatarSize));
    chatList_->setAlternatingRowColors(true);
    chatList_->setUniformItemSizes(true);
    chatList_->setTextElideMode(Qt::ElideRight);
    leftLayout->addWidget(filter_);
    leftLayout->addWidget(chatList_);

    // Right: title, history, input
    auto *right = new QWidget;
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    chatTitle_ = new QLabel(QStringLiteral("Выберите чат слева"));
    QFont titleFont = chatTitle_->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.25);
    chatTitle_->setFont(titleFont);
    chatTitle_->setContentsMargins(4, 4, 4, 4);
    view_ = new ChatView;
    view_->setOpenLinks(false);
    view_->setOpenExternalLinks(false);
    auto *inputRow = new QHBoxLayout;
    input_ = new QLineEdit;
    input_->setPlaceholderText(QStringLiteral("Напишите сообщение..."));
    input_->setEnabled(false);
    sendButton_ = new QPushButton(themedIcon("mail-send", QStyle::SP_ArrowForward), QStringLiteral("&Отправить"));
    sendButton_->setEnabled(false);
    inputRow->addWidget(input_);
    inputRow->addWidget(sendButton_);
    rightLayout->addWidget(chatTitle_);
    rightLayout->addWidget(view_);
    rightLayout->addLayout(inputRow);

    auto *splitter = new QSplitter;
    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({300, 680});
    auto *central = new QWidget;
    auto *centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(6, 6, 6, 6);
    centralLayout->addWidget(splitter);
    setCentralWidget(central);

    connection_ = new QLabel(QStringLiteral("Запуск..."));
    statusBar()->addPermanentWidget(connection_);

    rebuildTimer_ = new QTimer(this);
    rebuildTimer_->setSingleShot(true);
    rebuildTimer_->setInterval(150);
    connect(rebuildTimer_, &QTimer::timeout, this, &MainWindow::rebuildChatList);
    renderTimer_ = new QTimer(this);
    renderTimer_->setSingleShot(true);
    renderTimer_->setInterval(80);
    connect(renderTimer_, &QTimer::timeout, this, &MainWindow::renderMessages);

    connect(chatList_, &QListWidget::itemSelectionChanged, this, &MainWindow::onChatSelected);
    connect(filter_, &QLineEdit::textChanged, this, &MainWindow::onFilter);
    connect(input_, &QLineEdit::returnPressed, this, &MainWindow::onSend);
    connect(sendButton_, &QPushButton::clicked, this, &MainWindow::onSend);
    connect(view_, &QTextBrowser::anchorClicked, this, &MainWindow::onAnchorClicked);
    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::onHistoryScrolled);

    td_ = new TdClient(this);
    connect(td_, &TdClient::update, this, &MainWindow::onUpdate);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(td_, this);
    dialog.exec();
    initials_.clear();  // font may have changed
    scheduleChatListRebuild();
    scheduleRender();
}

// ---------------------------------------------------------------- updates

MainWindow::Chat &MainWindow::chatRef(qint64 id)
{
    Chat &chat = chats_[id];
    chat.id = id;
    return chat;
}

void MainWindow::onUpdate(const QJsonObject &u)
{
    const QString type = u.value("@type").toString();

    if (type == QLatin1String("updateAuthorizationState")) {
        handleAuth(u.value("authorization_state").toObject());
    } else if (type == QLatin1String("updateConnectionState")) {
        static const QHash<QString, QString> states = {
            {"connectionStateWaitingForNetwork", "Ожидание сети..."},
            {"connectionStateConnectingToProxy", "Подключение к прокси..."},
            {"connectionStateConnecting", "Подключение..."},
            {"connectionStateUpdating", "Обновление..."},
            {"connectionStateReady", "В сети"},
        };
        connection_->setText(states.value(u.value("state").toObject().value("@type").toString()));
    } else if (type == QLatin1String("updateUser")) {
        const QJsonObject user = u.value("user").toObject();
        const QString name = (user.value("first_name").toString() + QLatin1Char(' ')
                              + user.value("last_name").toString()).trimmed();
        users_.insert(user.value("id").toInteger(), name);
    } else if (type == QLatin1String("updateNewChat")) {
        const QJsonObject c = u.value("chat").toObject();
        Chat &chat = chatRef(c.value("id").toInteger());
        chat.title = c.value("title").toString();
        chat.unread = c.value("unread_count").toInt();
        chat.photoFileId = fileId(c.value("photo").toObject().value("small").toObject());
        const QJsonObject last = c.value("last_message").toObject();
        if (!last.isEmpty()) {
            chat.lastText = contentText(last.value("content").toObject());
        }
        setChatPositions(chat, c.value("positions").toArray());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatTitle")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        chat.title = u.value("title").toString();
        initials_.remove(chat.id);
        if (chat.id == currentChat_) {
            chatTitle_->setText(chat.title);
        }
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatPhoto")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        chat.photoFileId = fileId(u.value("photo").toObject().value("small").toObject());
        avatars_.remove(chat.id);
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatPosition")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        setChatPosition(chat, u.value("position").toObject());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatLastMessage")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        const QJsonObject last = u.value("last_message").toObject();
        chat.lastText = last.isEmpty() ? QString() : contentText(last.value("content").toObject());
        setChatPositions(chat, u.value("positions").toArray());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatReadInbox")) {
        chatRef(u.value("chat_id").toInteger()).unread = u.value("unread_count").toInt();
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateNewMessage")) {
        const QJsonObject message = u.value("message").toObject();
        if (message.value("chat_id").toInteger() == currentChat_) {
            addMessage(message);
            scheduleRender();
        }
    } else if (type == QLatin1String("updateMessageSendSucceeded")) {
        const QJsonObject message = u.value("message").toObject();
        if (message.value("chat_id").toInteger() == currentChat_) {
            messages_.remove(u.value("old_message_id").toInteger());
            addMessage(message);
            scheduleRender();
        }
    } else if (type == QLatin1String("updateMessageContent")) {
        const qint64 id = u.value("message_id").toInteger();
        if (u.value("chat_id").toInteger() == currentChat_ && messages_.contains(id)) {
            messages_[id].insert("content", u.value("new_content"));
            scheduleRender();
        }
    } else if (type == QLatin1String("updateDeleteMessages")) {
        if (u.value("is_permanent").toBool() && u.value("chat_id").toInteger() == currentChat_) {
            for (const QJsonValue &id : u.value("message_ids").toArray()) {
                messages_.remove(id.toInteger());
            }
            scheduleRender();
        }
    }
}

// ---------------------------------------------------------------- authorization

void MainWindow::authRequest(const QJsonObject &request)
{
    td_->send(request, [this](const QJsonObject &result) {
        if (result.value("@type").toString() == QLatin1String("error")) {
            QMessageBox::warning(this, QStringLiteral("Ошибка входа"), result.value("message").toString());
            // Stay in the same state and ask again.
            QTimer::singleShot(0, this, [this] { handleAuth(authState_); });
        }
    });
}

void MainWindow::handleAuth(const QJsonObject &state)
{
    authState_ = state;
    const QString type = state.value("@type").toString();
    bool ok = false;

    if (type == QLatin1String("authorizationStateWaitTdlibParameters")) {
        QSettings settings;
        int apiId = settings.value("api/id").toInt();
        QString apiHash = settings.value("api/hash").toString();
        if (apiId == 0 || apiHash.isEmpty()) {
            QMessageBox::information(
                this, QStringLiteral("Ключи API"),
                QStringLiteral("Для работы нужны api_id и api_hash.<br>"
                               "Получите их на <a href=\"https://my.telegram.org\">my.telegram.org</a> "
                               "(раздел API development tools)."));
            apiId = QInputDialog::getInt(this, QStringLiteral("Ключи API"), QStringLiteral("api_id:"),
                                         0, 0, INT_MAX, 1, &ok);
            if (!ok) {
                qApp->quit();
                return;
            }
            apiHash = QInputDialog::getText(this, QStringLiteral("Ключи API"), QStringLiteral("api_hash:"),
                                            QLineEdit::Normal, QString(), &ok).trimmed();
            if (!ok || apiHash.isEmpty()) {
                qApp->quit();
                return;
            }
            settings.setValue("api/id", apiId);
            settings.setValue("api/hash", apiHash);
        }
        const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dataDir);
        td_->send(QJsonObject{
            {"@type", "setTdlibParameters"},
            {"use_test_dc", false},
            {"database_directory", dataDir + QStringLiteral("/tdlib")},
            {"files_directory", dataDir + QStringLiteral("/files")},
            {"database_encryption_key", QString()},
            {"use_file_database", true},
            {"use_chat_info_database", true},
            {"use_message_database", true},
            {"use_secret_chats", false},
            {"api_id", apiId},
            {"api_hash", apiHash},
            {"system_language_code", QLocale::system().name().left(2)},
            {"device_model", QSysInfo::prettyProductName()},
            {"system_version", QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion()},
            {"application_version", QStringLiteral("Oxygram 0.1")},
        }, [this](const QJsonObject &result) {
            if (result.value("@type").toString() == QLatin1String("error")) {
                QMessageBox::critical(this, QStringLiteral("TDLib"),
                                      QStringLiteral("Не удалось запустить TDLib: ")
                                          + result.value("message").toString()
                                          + QStringLiteral("\nПроверьте api_id/api_hash."));
                QSettings().remove("api");
            }
        });
    } else if (type == QLatin1String("authorizationStateWaitPhoneNumber")) {
        const QString phone = QInputDialog::getText(this, QStringLiteral("Вход в Telegram"),
                                                    QStringLiteral("Номер телефона (+7...):"),
                                                    QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok) {
            qApp->quit();
            return;
        }
        authRequest(QJsonObject{{"@type", "setAuthenticationPhoneNumber"}, {"phone_number", phone}});
    } else if (type == QLatin1String("authorizationStateWaitCode")) {
        const QString code = QInputDialog::getText(this, QStringLiteral("Вход в Telegram"),
                                                   QStringLiteral("Код из Telegram или SMS:"),
                                                   QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok) {
            qApp->quit();
            return;
        }
        authRequest(QJsonObject{{"@type", "checkAuthenticationCode"}, {"code", code}});
    } else if (type == QLatin1String("authorizationStateWaitPassword")) {
        const QString hint = state.value("password_hint").toString();
        QString label = QStringLiteral("Облачный пароль (2FA):");
        if (!hint.isEmpty()) {
            label += QStringLiteral("\nПодсказка: ") + hint;
        }
        const QString password = QInputDialog::getText(this, QStringLiteral("Вход в Telegram"), label,
                                                       QLineEdit::Password, QString(), &ok);
        if (!ok) {
            qApp->quit();
            return;
        }
        authRequest(QJsonObject{{"@type", "checkAuthenticationPassword"}, {"password", password}});
    } else if (type == QLatin1String("authorizationStateWaitEmailAddress")) {
        const QString email = QInputDialog::getText(this, QStringLiteral("Вход в Telegram"),
                                                    QStringLiteral("Telegram просит e-mail для входа:"),
                                                    QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok) {
            qApp->quit();
            return;
        }
        authRequest(QJsonObject{{"@type", "setAuthenticationEmailAddress"}, {"email_address", email}});
    } else if (type == QLatin1String("authorizationStateWaitEmailCode")) {
        const QString code = QInputDialog::getText(this, QStringLiteral("Вход в Telegram"),
                                                   QStringLiteral("Код из письма:"),
                                                   QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok) {
            qApp->quit();
            return;
        }
        authRequest(QJsonObject{
            {"@type", "checkAuthenticationEmailCode"},
            {"code", QJsonObject{{"@type", "emailAddressAuthenticationCode"}, {"code", code}}},
        });
    } else if (type == QLatin1String("authorizationStateWaitRegistration")
               || type == QLatin1String("authorizationStateWaitOtherDeviceConfirmation")
               || type == QLatin1String("authorizationStateWaitPremiumPurchase")) {
        QMessageBox::warning(this, QStringLiteral("Вход в Telegram"),
                             QStringLiteral("Этот способ входа Oxygram пока не умеет.\n"
                                            "Зарегистрируйтесь или войдите сначала в официальном клиенте."));
    } else if (type == QLatin1String("authorizationStateReady")) {
        statusBar()->showMessage(QStringLiteral("Авторизация успешна"), 5000);
        loadMoreChats(0);
    } else if (type == QLatin1String("authorizationStateClosed")) {
        connection_->setText(QStringLiteral("Отключено"));
    }
}

// ---------------------------------------------------------------- chat list

void MainWindow::setChatPositions(Chat &chat, const QJsonArray &positions)
{
    for (const QJsonValue &value : positions) {
        setChatPosition(chat, value.toObject());
    }
}

void MainWindow::setChatPosition(Chat &chat, const QJsonObject &position)
{
    if (isMainList(position)) {
        // int64 values come as strings in TDLib JSON; "0" means "not in the list".
        chat.order = position.value("order").toString().toLongLong();
    }
}

void MainWindow::loadMoreChats(int round)
{
    if (round >= 5) {
        return;
    }
    td_->send(QJsonObject{
        {"@type", "loadChats"},
        {"chat_list", QJsonObject{{"@type", "chatListMain"}}},
        {"limit", 100},
    }, [this, round](const QJsonObject &result) {
        // Error 404 means every chat is already loaded.
        if (result.value("@type").toString() == QLatin1String("ok")) {
            loadMoreChats(round + 1);
        }
    });
}

void MainWindow::scheduleChatListRebuild()
{
    if (!rebuildTimer_->isActive()) {
        rebuildTimer_->start();
    }
}

QIcon MainWindow::chatIcon(const Chat &chat)
{
    const auto real = avatars_.constFind(chat.id);
    if (real != avatars_.cend()) {
        return real.value();
    }
    if (chat.photoFileId != 0 && !avatarRequested_.contains(chat.photoFileId)) {
        avatarRequested_.insert(chat.photoFileId);
        const qint64 chatId = chat.id;
        td_->downloadFile(chat.photoFileId, 1, [this, chatId](const QString &path) {
            const QImage image(path);
            if (!image.isNull()) {
                avatars_.insert(chatId, roundAvatar(image));
                scheduleChatListRebuild();
            }
        });
    }
    if (!initials_.contains(chat.id)) {
        initials_.insert(chat.id, initialsAvatar(chat.id, chat.title));
    }
    return initials_.value(chat.id);
}

void MainWindow::rebuildChatList()
{
    QList<const Chat *> visible;
    for (const Chat &chat : std::as_const(chats_)) {
        if (chat.order != 0) {
            visible.append(&chat);
        }
    }
    std::sort(visible.begin(), visible.end(), [](const Chat *a, const Chat *b) {
        return a->order > b->order;
    });

    const QSignalBlocker blocker(chatList_);
    const int scroll = chatList_->verticalScrollBar()->value();
    chatList_->clear();
    for (const Chat *chat : visible) {
        QString preview = chat->lastText;
        preview.replace(QLatin1Char('\n'), QLatin1Char(' '));
        if (preview.size() > 60) {
            preview = preview.left(60) + QStringLiteral("…");
        }
        QString title = chat->title;
        if (chat->unread > 0) {
            title += QStringLiteral("  (%1)").arg(chat->unread);
        }
        auto *item = new QListWidgetItem(chatIcon(*chat), title + QLatin1Char('\n') + preview);
        item->setData(kChatIdRole, chat->id);
        item->setToolTip(chat->title);
        if (chat->unread > 0) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
        chatList_->addItem(item);
        if (chat->id == currentChat_) {
            item->setSelected(true);
        }
    }
    onFilter(filter_->text());
    chatList_->verticalScrollBar()->setValue(scroll);
}

void MainWindow::onFilter(const QString &text)
{
    for (int i = 0; i < chatList_->count(); ++i) {
        QListWidgetItem *item = chatList_->item(i);
        item->setHidden(!text.isEmpty() && !item->toolTip().contains(text, Qt::CaseInsensitive));
    }
}

// ---------------------------------------------------------------- history

void MainWindow::onChatSelected()
{
    const QList<QListWidgetItem *> selected = chatList_->selectedItems();
    if (selected.isEmpty()) {
        return;
    }
    const qint64 chatId = selected.first()->data(kChatIdRole).toLongLong();
    if (chatId == currentChat_) {
        return;
    }
    if (currentChat_ != 0) {
        td_->send(QJsonObject{{"@type", "closeChat"}, {"chat_id", currentChat_}});
    }
    currentChat_ = chatId;
    messages_.clear();
    viewed_.clear();
    view_->images.clear();
    imageRequested_.clear();
    loadingHistory_ = false;
    historyEnd_ = false;
    chatTitle_->setText(chats_.value(chatId).title);
    input_->setEnabled(true);
    sendButton_->setEnabled(true);
    input_->setFocus();
    renderMessages();

    td_->send(QJsonObject{{"@type", "openChat"}, {"chat_id", chatId}});
    loadHistory(chatId, 0, 40);
}

void MainWindow::loadHistory(qint64 chatId, qint64 fromMessageId, int wanted)
{
    loadingHistory_ = true;
    td_->send(QJsonObject{
        {"@type", "getChatHistory"},
        {"chat_id", chatId},
        {"from_message_id", fromMessageId},
        {"offset", 0},
        {"limit", qMin(wanted, 100)},
        {"only_local", false},
    }, [this, chatId, wanted](const QJsonObject &result) {
        if (chatId != currentChat_) {
            return;
        }
        if (result.value("@type").toString() != QLatin1String("messages")) {
            loadingHistory_ = false;
            return;
        }
        int added = 0;
        for (const QJsonValue &value : result.value("messages").toArray()) {
            const QJsonObject message = value.toObject();
            if (!messages_.contains(message.value("id").toInteger())) {
                ++added;
            }
            addMessage(message);
        }
        if (added == 0) {
            historyEnd_ = true;
            loadingHistory_ = false;
            return;
        }
        renderMessages();
        // TDLib often returns just a few messages at once; keep asking.
        if (added < wanted) {
            loadHistory(chatId, messages_.firstKey(), wanted - added);
        } else {
            loadingHistory_ = false;
        }
    });
}

void MainWindow::onHistoryScrolled(int value)
{
    // Scrolled to the very top: fetch older messages.
    if (!rendering_ && value == 0 && currentChat_ != 0 && !loadingHistory_ && !historyEnd_ && !messages_.isEmpty()) {
        loadHistory(currentChat_, messages_.firstKey(), 40);
    }
}

void MainWindow::addMessage(const QJsonObject &message)
{
    messages_.insert(message.value("id").toInteger(), message);
}

QString MainWindow::senderName(const QJsonObject &message) const
{
    if (message.value("is_outgoing").toBool()) {
        return QStringLiteral("Вы");
    }
    const QJsonObject sender = message.value("sender_id").toObject();
    if (sender.value("@type").toString() == QLatin1String("messageSenderUser")) {
        return users_.value(sender.value("user_id").toInteger(), QStringLiteral("Пользователь"));
    }
    return chats_.value(sender.value("chat_id").toInteger()).title;
}

void MainWindow::scheduleRender()
{
    if (!renderTimer_->isActive()) {
        renderTimer_->start();
    }
}

// ---------------------------------------------------------------- media

QString MainWindow::imageHtml(const QJsonObject &file, int maxSide, const QString &href,
                              const QJsonObject &minithumbnail)
{
    const int id = fileId(file);
    if (id == 0 || imageFailed_.contains(id)) {
        return QString();
    }
    const QString key = QString::number(id);
    QString img;
    if (view_->images.contains(key)) {
        img = QStringLiteral("<img src=\"tdimg:%1\">").arg(key);
    } else {
        if (!imageRequested_.contains(id)) {
            imageRequested_.insert(id);
            td_->downloadFile(id, 8, [this, id, maxSide](const QString &path) {
                QImage image(path);
                if (image.isNull()) {
                    imageFailed_.insert(id);
                } else {
                    if (image.width() > maxSide || image.height() > maxSide) {
                        image = image.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    }
                    view_->images.insert(QString::number(id), image);
                }
                scheduleRender();
            });
        }
        // Blurry preview that Telegram sends inline, until the real image arrives.
        const QString miniKey = QLatin1Char('m') + key;
        if (!view_->images.contains(miniKey)) {
            const QImage mini = QImage::fromData(
                QByteArray::fromBase64(minithumbnail.value("data").toString().toLatin1()));
            if (!mini.isNull()) {
                view_->images.insert(miniKey, mini.scaled(maxSide, maxSide, Qt::KeepAspectRatio,
                                                          Qt::SmoothTransformation));
            }
        }
        img = view_->images.contains(miniKey) ? QStringLiteral("<img src=\"tdimg:%1\">").arg(miniKey)
                                              : QStringLiteral("<i>[загрузка...]</i>");
    }
    if (!href.isEmpty()) {
        img = QStringLiteral("<a href=\"%1\">%2</a>").arg(href, img);
    }
    return img;
}

QString MainWindow::fileLinks(const QJsonObject &file, const QString &name, const QString &openText)
{
    const int id = fileId(file);
    fileNames_.insert(id, name);
    return QStringLiteral("<a href=\"tdopen:%1\">%2</a> · <a href=\"tdsave:%1\">сохранить</a>")
        .arg(QString::number(id), openText);
}

QString MainWindow::messageBody(const QJsonObject &content)
{
    const QString type = content.value("@type").toString();
    const QString caption = linkify(content.value("caption").toObject().value("text").toString());
    auto withCaption = [&caption](const QString &media) {
        return caption.isEmpty() ? media : media + QStringLiteral("<br>") + caption;
    };
    const QLocale locale;

    if (type == QLatin1String("messageText")) {
        return linkify(content.value("text").toObject().value("text").toString());
    }

    if (type == QLatin1String("messagePhoto")) {
        const QJsonObject photo = content.value("photo").toObject();
        const QJsonArray sizes = photo.value("sizes").toArray();
        if (sizes.isEmpty()) {
            return withCaption(QStringLiteral("[Фото]"));
        }
        // Sizes go from small to big: preview = biggest up to 1280px, click = biggest.
        QJsonObject preview = sizes.first().toObject();
        for (const QJsonValue &value : sizes) {
            const QJsonObject size = value.toObject();
            if (qMax(size.value("width").toInt(), size.value("height").toInt()) <= 1280) {
                preview = size;
            }
        }
        const QJsonObject full = sizes.last().toObject().value("photo").toObject();
        fileNames_.insert(fileId(full), QStringLiteral("photo.jpg"));
        const QString img = imageHtml(preview.value("photo").toObject(), 360,
                                      QStringLiteral("tdopen:%1").arg(fileId(full)),
                                      photo.value("minithumbnail").toObject());
        return withCaption(img.isEmpty() ? QStringLiteral("[Фото]") : img);
    }

    if (type == QLatin1String("messageVideo") || type == QLatin1String("messageAnimation")
        || type == QLatin1String("messageVideoNote")) {
        QString key, fileKey, label;
        if (type == QLatin1String("messageVideo")) {
            key = fileKey = QStringLiteral("video");
            label = QStringLiteral("▶ Видео");
        } else if (type == QLatin1String("messageAnimation")) {
            key = fileKey = QStringLiteral("animation");
            label = QStringLiteral("▶ GIF");
        } else {
            key = QStringLiteral("video_note");
            fileKey = QStringLiteral("video");
            label = QStringLiteral("▶ Кружок");
        }
        const QJsonObject media = content.value(key).toObject();
        const QJsonObject file = media.value(fileKey).toObject();
        const int duration = media.value("duration").toInt();
        if (duration > 0) {
            label += QLatin1Char(' ') + formatDuration(duration);
        }
        QString name = media.value("file_name").toString();
        if (name.isEmpty()) {
            name = QStringLiteral("video.mp4");
        }
        const QString href = QStringLiteral("tdopen:%1").arg(fileId(file));
        const QString thumb = imageHtml(media.value("thumbnail").toObject().value("file").toObject(),
                                        type == QLatin1String("messageVideoNote") ? 200 : 360, href,
                                        media.value("minithumbnail").toObject());
        QString html = thumb.isEmpty() ? QString() : thumb + QStringLiteral("<br>");
        html += fileLinks(file, name, label);
        return withCaption(html);
    }

    if (type == QLatin1String("messageSticker")) {
        const QJsonObject sticker = content.value("sticker").toObject();
        const QString emoji = sticker.value("emoji").toString();
        QJsonObject file;
        if (sticker.value("format").toObject().value("@type").toString() == QLatin1String("stickerFormatWebp")) {
            file = sticker.value("sticker").toObject();
        } else {
            // Animated (tgs/webm) stickers: show the static thumbnail if it is a picture.
            const QJsonObject thumbnail = sticker.value("thumbnail").toObject();
            const QString format = thumbnail.value("format").toObject().value("@type").toString();
            if (format == QLatin1String("thumbnailFormatWebp") || format == QLatin1String("thumbnailFormatPng")
                || format == QLatin1String("thumbnailFormatJpeg")) {
                file = thumbnail.value("file").toObject();
            }
        }
        const QString img = file.isEmpty() ? QString() : imageHtml(file, 160, QString());
        return img.isEmpty() ? QStringLiteral("<span style=\"font-size:xx-large\">%1</span>").arg(emoji.toHtmlEscaped())
                             : img;
    }

    if (type == QLatin1String("messageDocument")) {
        const QJsonObject document = content.value("document").toObject();
        const QJsonObject file = document.value("document").toObject();
        const QString name = document.value("file_name").toString();
        return withCaption(QStringLiteral("📄 <b>%1</b> (%2) — %3")
                               .arg(name.toHtmlEscaped(),
                                    locale.formattedDataSize(file.value("size").toInteger()),
                                    fileLinks(file, name, QStringLiteral("открыть"))));
    }

    if (type == QLatin1String("messageAudio")) {
        const QJsonObject audio = content.value("audio").toObject();
        const QJsonObject file = audio.value("audio").toObject();
        QString title = audio.value("performer").toString();
        if (!audio.value("title").toString().isEmpty()) {
            title += (title.isEmpty() ? QString() : QStringLiteral(" — ")) + audio.value("title").toString();
        }
        if (title.isEmpty()) {
            title = audio.value("file_name").toString();
        }
        return withCaption(QStringLiteral("🎵 <b>%1</b> %2 — %3")
                               .arg(title.toHtmlEscaped(), formatDuration(audio.value("duration").toInt()),
                                    fileLinks(file, audio.value("file_name").toString(),
                                              QStringLiteral("слушать"))));
    }

    if (type == QLatin1String("messageVoiceNote")) {
        const QJsonObject voice = content.value("voice_note").toObject();
        return withCaption(QStringLiteral("🎤 Голосовое %1 — %2")
                               .arg(formatDuration(voice.value("duration").toInt()),
                                    fileLinks(voice.value("voice").toObject(), QStringLiteral("voice.ogg"),
                                              QStringLiteral("слушать"))));
    }

    return contentText(content).toHtmlEscaped();
}

void MainWindow::onAnchorClicked(const QUrl &url)
{
    const QString scheme = url.scheme();
    if (scheme == QLatin1String("tdopen") || scheme == QLatin1String("tdsave")) {
        const int id = url.path().toInt();
        QString target;
        if (scheme == QLatin1String("tdsave")) {
            const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
            target = QFileDialog::getSaveFileName(this, QStringLiteral("Сохранить файл"),
                                                  dir + QLatin1Char('/') + fileNames_.value(id, QStringLiteral("file")));
            if (target.isEmpty()) {
                return;
            }
        }
        statusBar()->showMessage(QStringLiteral("Загрузка файла..."));
        td_->downloadFile(id, 32, [this, target](const QString &path) {
            if (path.isEmpty()) {
                statusBar()->showMessage(QStringLiteral("Не удалось загрузить файл"), 6000);
                return;
            }
            if (target.isEmpty()) {
                statusBar()->clearMessage();
                QDesktopServices::openUrl(QUrl::fromLocalFile(path));
                return;
            }
            QFile::remove(target);
            statusBar()->showMessage(QFile::copy(path, target) ? QStringLiteral("Сохранено: ") + target
                                                               : QStringLiteral("Не удалось сохранить ") + target,
                                     6000);
        });
        return;
    }
    QUrl real = url;
    if (real.scheme().isEmpty()) {
        real = QUrl(QStringLiteral("https://") + url.toString());
    }
    QDesktopServices::openUrl(real);
}

// ---------------------------------------------------------------- render / send

void MainWindow::renderMessages()
{
    const QColor highlight = palette().color(QPalette::Highlight);
    const QColor muted = palette().color(QPalette::PlaceholderText);

    QString html;
    QJsonArray newlyViewed;
    for (auto it = messages_.cbegin(); it != messages_.cend(); ++it) {
        const QJsonObject &m = it.value();
        const bool outgoing = m.value("is_outgoing").toBool();
        const QString time = QDateTime::fromSecsSinceEpoch(m.value("date").toInteger())
                                 .toString(QStringLiteral("dd.MM hh:mm"));
        const QString nameColor = outgoing ? highlight.darker(130).name() : QStringLiteral("#2f6e1e");
        html += QStringLiteral("<p style=\"margin:4px 2px;\"><b style=\"color:%1\">%2</b>"
                               " <span style=\"color:%3; font-size:small\">%4</span><br>%5</p>")
                    .arg(nameColor, senderName(m).toHtmlEscaped(), muted.name(), time,
                         messageBody(m.value("content").toObject()));
        if (!outgoing && !viewed_.contains(it.key())) {
            viewed_.insert(it.key());
            newlyViewed.append(it.key());
        }
    }

    // Keep the same distance from the bottom (sticks to bottom, survives loading older messages).
    QScrollBar *bar = view_->verticalScrollBar();
    const int fromBottom = bar->maximum() - bar->value();
    rendering_ = true;  // don't treat our own scrolling as "user scrolled to top"
    view_->setHtml(html);
    bar->setValue(bar->maximum() - fromBottom);
    rendering_ = false;

    if (currentChat_ != 0 && !newlyViewed.isEmpty()) {
        td_->send(QJsonObject{
            {"@type", "viewMessages"},
            {"chat_id", currentChat_},
            {"message_ids", newlyViewed},
            {"source", QJsonObject{{"@type", "messageSourceChatHistory"}}},
            {"force_read", true},
        });
    }
}

void MainWindow::onSend()
{
    const QString text = input_->text().trimmed();
    if (currentChat_ == 0 || text.isEmpty()) {
        return;
    }
    input_->clear();
    td_->send(QJsonObject{
        {"@type", "sendMessage"},
        {"chat_id", currentChat_},
        {"input_message_content", QJsonObject{
            {"@type", "inputMessageText"},
            {"text", QJsonObject{{"@type", "formattedText"}, {"text", text}}},
        }},
    }, [this](const QJsonObject &result) {
        if (result.value("@type").toString() == QLatin1String("error")) {
            statusBar()->showMessage(QStringLiteral("Не отправлено: ") + result.value("message").toString(), 8000);
        }
    });
}
