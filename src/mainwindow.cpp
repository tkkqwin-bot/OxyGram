#include "mainwindow.h"
#include "chatpresentation.h"
#include "mediapicker.h"
#include "settingsdialog.h"
#include "tdclient.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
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
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QSysInfo>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>

namespace {

constexpr int kAvatarSize = 40;

const auto kChromeStyle = QStringLiteral(
    "QFrame#oxygenChrome { border: 1px solid palette(mid); border-radius: 7px;"
    "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 palette(midlight),"
    "stop:0.48 palette(button), stop:1 palette(window)); }");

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

QString chatListTime(qint64 seconds)
{
    if (seconds <= 0) {
        return {};
    }
    const auto time = QDateTime::fromSecsSinceEpoch(seconds);
    return time.toString(time.date() == QDate::currentDate() ? QStringLiteral("HH:mm") : QStringLiteral("dd.MM"));
}

}  // namespace

int ChatView::cardWidth(bool leftWithAvatars) const
{
    const int available = viewport()->width() - 32 - (leftWithAvatars ? MessageAvatarGutter : 0);
    return qBound(72, available * 4 / 5, 510);
}

void ChatView::resizeEvent(QResizeEvent *event)
{
    QTextBrowser::resizeEvent(event);
    if (event->size().width() != event->oldSize().width()) {
        emit widthChanged();
    }
}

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
    QAction *configure = settingsMenu->addAction(themedIcon("preferences-system", QStyle::SP_FileDialogDetailedView),
                                                 QStringLiteral("&Настроить Oxygram..."));
    configure->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+,")));
    connect(configure, &QAction::triggered, this, &MainWindow::openSettings);
    auto *viewMenu = menuBar()->addMenu(QStringLiteral("&Вид"));
    auto *fullScreen = viewMenu->addAction(QStringLiteral("&Полноэкранный режим"));
    fullScreen->setShortcut(Qt::Key_F11);
    connect(fullScreen, &QAction::triggered, this, [this] {
        setWindowState(windowState() ^ Qt::WindowFullScreen);
    });

    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Справка"));
    QAction *about = helpMenu->addAction(themedIcon("help-about", QStyle::SP_MessageBoxInformation),
                                         QStringLiteral("&О программе Oxygram"));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("О программе Oxygram"),
                           QStringLiteral("<b>Oxygram 0.2</b><br>Нативный клиент Telegram на TDLib и Qt6,"
                                          " в духе KDE 4 / Oxygen."));
    });

    // Left: search + chat list
    auto *left = new QFrame;
    left->setObjectName(QStringLiteral("oxygenChrome"));
    left->setStyleSheet(kChromeStyle);
    left->setMinimumWidth(174);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(5, 5, 5, 5);
    leftLayout->setSpacing(6);
    filter_ = new QLineEdit;
    filter_->setPlaceholderText(QStringLiteral("Поиск по чатам"));
    filter_->setToolTip(QStringLiteral("Поиск по чатам (Ctrl+K)"));
    filter_->setMinimumHeight(32);
    filter_->setClearButtonEnabled(true);
    filter_->addAction(themedIcon("edit-find", QStyle::SP_FileDialogContentsView), QLineEdit::LeadingPosition);
    chatList_ = new QListWidget;
    chatList_->setItemDelegate(new ChatListDelegate(chatList_));
    chatList_->setIconSize(QSize(kAvatarSize, kAvatarSize));
    chatList_->setMouseTracking(true);
    chatList_->setUniformItemSizes(true);
    chatList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftLayout->addWidget(filter_);
    leftLayout->addWidget(chatList_);

    // Right: title, history, input
    auto *right = new QWidget;
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(6);
    auto *header = new QFrame;
    header->setObjectName(QStringLiteral("oxygenChrome"));
    header->setStyleSheet(kChromeStyle);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 6, 10, 6);
    chatAvatar_ = new QLabel;
    chatAvatar_->setFixedSize(34, 34);
    chatTitle_ = new QLabel(QStringLiteral("Переписка"));
    chatTitle_->setTextFormat(Qt::PlainText);
    chatTitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont titleFont = chatTitle_->font();
    titleFont.setBold(true);
    chatTitle_->setFont(titleFont);
    headerLayout->addWidget(chatAvatar_);
    headerLayout->addWidget(chatTitle_, 1);
    auto *configureButton = new QToolButton(header);
    configureButton->setDefaultAction(configure);
    configureButton->setIconSize(QSize(22, 22));
    configureButton->setAccessibleName(QStringLiteral("Настроить OxyGram"));
    headerLayout->addWidget(configureButton);
    chatAvatar_->setPixmap(themedIcon("internet-telephony", QStyle::SP_FileDialogInfoView).pixmap(30, 30));
    view_ = new ChatView;
    view_->setOpenLinks(false);
    view_->setOpenExternalLinks(false);
    view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    view_->setMinimumWidth(165);
    auto *composer = new QFrame;
    composer->setObjectName(QStringLiteral("oxygenChrome"));
    composer->setStyleSheet(kChromeStyle);
    auto *inputRow = new QHBoxLayout(composer);
    inputRow->setContentsMargins(6, 5, 6, 5);
    input_ = new QLineEdit;
    input_->setPlaceholderText(QStringLiteral("Напишите сообщение..."));
    input_->setMinimumHeight(36);
    input_->setEnabled(false);
    mediaButton_ = new QPushButton(themedIcon("face-smile", QStyle::SP_FileDialogListView),
                                    QStringLiteral("GIF"));
    mediaButton_->setAccessibleName(QStringLiteral("Стикеры и GIF"));
    mediaButton_->setToolTip(mediaButton_->accessibleName());
    mediaButton_->setIconSize(QSize(22, 22));
    mediaButton_->setEnabled(false);
    mediaButton_->setMinimumHeight(36);
    jumpButton_ = new QPushButton(themedIcon("go-bottom", QStyle::SP_ArrowDown), QString());
    jumpButton_->setAccessibleName(QStringLiteral("К последним сообщениям"));
    jumpButton_->setToolTip(jumpButton_->accessibleName());
    jumpButton_->setMinimumHeight(36);
    jumpButton_->hide();
    sendButton_ = new QPushButton(themedIcon("mail-send", QStyle::SP_ArrowForward), QStringLiteral("&Отправить"));
    sendButton_->setIconSize(QSize(22, 22));
    sendButton_->setEnabled(false);
    sendButton_->setMinimumHeight(36);
    inputRow->addWidget(jumpButton_);
    inputRow->addWidget(mediaButton_);
    inputRow->addWidget(input_, 1);
    inputRow->addWidget(sendButton_);
    rightLayout->addWidget(header);
    rightLayout->addWidget(view_);
    rightLayout->addWidget(composer);

    auto *splitter = new QSplitter;
    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({310, 670});
    splitter->setChildrenCollapsible(false);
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
    new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this, [this] {
        filter_->setFocus();
        filter_->selectAll();
    });
    connect(input_, &QLineEdit::returnPressed, this, &MainWindow::onSend);
    connect(sendButton_, &QPushButton::clicked, this, &MainWindow::onSend);
    connect(mediaButton_, &QPushButton::clicked, this, &MainWindow::openMediaPicker);
    connect(view_, &QTextBrowser::anchorClicked, this, &MainWindow::onAnchorClicked);
    connect(view_, &ChatView::widthChanged, this, &MainWindow::scheduleRender);
    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::onHistoryScrolled);
    auto *historyScroll = view_->verticalScrollBar();
    connect(historyScroll, &QScrollBar::valueChanged, this, &MainWindow::updateJumpButton);
    connect(historyScroll, &QScrollBar::rangeChanged, this, &MainWindow::updateJumpButton);
    connect(jumpButton_, &QPushButton::clicked, this, [historyScroll] { historyScroll->setValue(historyScroll->maximum()); });

    td_ = new TdClient(this);
    connect(td_, &TdClient::update, this, &MainWindow::onUpdate);
    renderMessages();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && renderTimer_) {
        updateChatLayout();
    }
}

void MainWindow::updateChatLayout()
{
    const bool wide = (isFullScreen() || isMaximized()) && QSettings().value("ui/wideChatLayout", true).toBool();
    if (leftWithAvatars_ != wide) {
        leftWithAvatars_ = wide;
        scheduleRender();
    }
}

void MainWindow::updateJumpButton()
{
    const auto *bar = view_->verticalScrollBar();
    jumpButton_->setVisible(currentChat_ != 0 && bar->maximum() - bar->value() > 64);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(td_, this);
    connect(&dialog, &SettingsDialog::appearanceChanged, this, [this] {
        initials_.clear();
        updateChatLayout();
        scheduleChatListRebuild();
        scheduleRender();
    });
    dialog.exec();
}

void MainWindow::openMediaPicker()
{
    if (currentChat_ == 0) {
        return;
    }
    const qint64 chatId = currentChat_;
    MediaPicker picker(*td_, this);
    if (picker.exec() == QDialog::Accepted && !picker.content().isEmpty() && currentChat_ == chatId) {
        sendContent(chatId, picker.content());
    }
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
        const qint64 id = user.value("id").toInteger();
        const QString name = (user.value("first_name").toString() + QLatin1Char(' ')
                              + user.value("last_name").toString()).trimmed();
        const int photo = fileId(user.value("profile_photo").toObject().value("small").toObject());
        if (users_.value(id) != name || userPhotoFiles_.value(id) != photo) {
            users_.insert(id, name);
            userPhotoFiles_.insert(id, photo);
            if (!messages_.isEmpty()) {
                scheduleRender();
            }
        }
    } else if (type == QLatin1String("updateNewChat")) {
        const QJsonObject c = u.value("chat").toObject();
        Chat &chat = chatRef(c.value("id").toInteger());
        chat.title = c.value("title").toString();
        chat.unread = c.value("unread_count").toInt();
        chat.photoFileId = fileId(c.value("photo").toObject().value("small").toObject());
        chat.lastReadOutbox = c.value("last_read_outbox_message_id").toInteger();
        setLastMessage(chat, c.value("last_message").toObject());
        setChatPositions(chat, c.value("positions").toArray());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatTitle")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        chat.title = u.value("title").toString();
        initials_.remove(chat.id);
        if (chat.id == currentChat_) {
            updateChatHeader();
        }
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatPhoto")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        chat.photoFileId = fileId(u.value("photo").toObject().value("small").toObject());
        avatars_.remove(chat.id);
        if (chat.id == currentChat_) {
            updateChatHeader();
        }
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatPosition")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        setChatPosition(chat, u.value("position").toObject());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatLastMessage")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        setLastMessage(chat, u.value("last_message").toObject());
        setChatPositions(chat, u.value("positions").toArray());
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatReadInbox")) {
        chatRef(u.value("chat_id").toInteger()).unread = u.value("unread_count").toInt();
        scheduleChatListRebuild();
    } else if (type == QLatin1String("updateChatReadOutbox")) {
        Chat &chat = chatRef(u.value("chat_id").toInteger());
        chat.lastReadOutbox = u.value("last_read_outbox_message_id").toInteger();
        if (chat.id == currentChat_) {
            scheduleRender();
        }
    } else if (type == QLatin1String("updateNewMessage")) {
        const QJsonObject message = u.value("message").toObject();
        if (message.value("chat_id").toInteger() == currentChat_) {
            addMessage(message);
            scheduleRender();
        }
    } else if (type == QLatin1String("updateMessageSendSucceeded") || type == QLatin1String("updateMessageSendFailed")) {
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

void MainWindow::setLastMessage(Chat &chat, const QJsonObject &message)
{
    chat.lastText = message.isEmpty() ? QString() : contentText(message.value("content").toObject()).simplified();
    chat.lastMessageDate = message.value("date").toInteger();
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
        const int photoFileId = chat.photoFileId;
        td_->downloadFile(photoFileId, 1, [this, chatId, photoFileId](const QString &path) {
            const QImage image(path);
            const auto chat = chats_.constFind(chatId);
            if (chat != chats_.cend() && chat->photoFileId == photoFileId && !image.isNull()) {
                avatars_.insert(chatId, roundAvatar(image));
                if (chatId == currentChat_) {
                    updateChatHeader();
                }
                if (leftWithAvatars_) {
                    scheduleRender();
                }
                scheduleChatListRebuild();
            }
        });
    }
    if (!initials_.contains(chat.id)) {
        initials_.insert(chat.id, initialsAvatar(chat.id, chat.title));
    }
    return initials_.value(chat.id);
}

void MainWindow::updateChatHeader()
{
    const auto chat = chats_.constFind(currentChat_);
    if (chat != chats_.cend()) {
        chatTitle_->setText(chat->title);
        chatTitle_->setToolTip(chat->title);
        chatAvatar_->setPixmap(chatIcon(*chat).pixmap(34, 34));
    }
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
        auto *item = new QListWidgetItem(chatIcon(*chat), chat->title);
        item->setData(ChatIdRole, chat->id);
        item->setData(ChatTitleRole, chat->title);
        item->setData(ChatPreviewRole, chat->lastText);
        item->setData(ChatTimeRole, chatListTime(chat->lastMessageDate));
        item->setData(ChatUnreadRole, chat->unread);
        item->setData(Qt::AccessibleDescriptionRole, chat->lastText);
        item->setToolTip(chat->title);
        chatList_->addItem(item);
        if (chat->id == currentChat_) {
            chatList_->setCurrentItem(item);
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
    const qint64 chatId = selected.first()->data(ChatIdRole).toLongLong();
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
    updateChatHeader();
    input_->setEnabled(true);
    mediaButton_->setEnabled(true);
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

QIcon MainWindow::senderAvatar(const QJsonObject &message)
{
    const auto sender = message.value("sender_id").toObject();
    if (sender.value("@type").toString() == QLatin1String("messageSenderChat")) {
        const qint64 id = sender.value("chat_id").toInteger();
        const auto chat = chats_.constFind(id);
        return chat != chats_.cend() ? chatIcon(*chat) : initialsAvatar(id, senderName(message));
    }
    const qint64 id = sender.value("user_id").toInteger();
    const int photo = userPhotoFiles_.value(id);
    const auto icon = userAvatars_.constFind(photo);
    if (icon != userAvatars_.cend()) {
        return icon.value();
    }
    if (photo > 0 && !userAvatarsRequested_.contains(photo)) {
        userAvatarsRequested_.insert(photo);
        td_->downloadFile(photo, 1, [this, photo](const QString &path) {
            const QImage image(path);
            if (!image.isNull()) {
                userAvatars_.insert(photo, roundAvatar(image));
                if (leftWithAvatars_) {
                    scheduleRender();
                }
            }
        });
    }
    return initialsAvatar(id, users_.value(id, senderName(message)));
}

QString MainWindow::replyPreview(const QJsonObject &message) const
{
    const auto reply = message.value("reply_to").toObject();
    if (reply.value("@type").toString() != QLatin1String("messageReplyToMessage")) {
        return {};
    }
    const qint64 chatId = reply.value("chat_id").toInteger();
    const qint64 messageId = reply.value("message_id").toInteger();
    const bool sameChat = chatId == 0 || chatId == currentChat_;
    const auto original = sameChat ? messages_.constFind(messageId) : messages_.cend();
    QString text = reply.value("quote").toObject().value("text").toObject().value("text").toString();
    if (text.isEmpty()) {
        const auto content = original != messages_.cend() ? original->value("content").toObject()
                                                          : reply.value("content").toObject();
        if (!content.isEmpty()) {
            text = contentText(content);
        }
    }
    if (text.trimmed().isEmpty()) {
        return QStringLiteral("Ответ на сообщение");
    }
    const QString author = original != messages_.cend() ? senderName(*original) : QString();
    const QString quote = author.isEmpty() ? text : author + QStringLiteral(" · ") + text;
    return QFontMetrics(view_->font()).elidedText(quote.simplified(), Qt::ElideRight,
                                                 view_->cardWidth(leftWithAvatars_) - 42);
}

void MainWindow::scheduleRender()
{
    if (!renderTimer_->isActive()) {
        renderTimer_->start();
    }
}

// ---------------------------------------------------------------- media

QString MainWindow::imageHtml(const QJsonObject &file, int maxSide, const QString &href, int &mediaWidth,
                              const QJsonObject &minithumbnail)
{
    const int id = fileId(file);
    if (id == 0 || imageFailed_.contains(id)) {
        return QString();
    }
    const QString key = QString::number(id);
    QString displayKey = key;
    if (!view_->images.contains(key)) {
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
        displayKey = miniKey;
    }
    const auto preview = view_->images.constFind(displayKey);
    QString img = QStringLiteral("<i>[загрузка...]</i>");
    if (preview != view_->images.cend()) {
        QSize displaySize = preview->size();
        const int maxWidth = view_->cardWidth(leftWithAvatars_) - 30;
        if (displaySize.width() > maxWidth) {
            displaySize.scale(maxWidth, displaySize.height(), Qt::KeepAspectRatio);
        }
        img = QStringLiteral("<img src=\"tdimg:%1\" width=\"%2\" height=\"%3\">")
                  .arg(displayKey).arg(displaySize.width()).arg(displaySize.height());
        mediaWidth = displaySize.width();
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

QString MainWindow::messageBody(const QJsonObject &content, int &mediaWidth)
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
                                      QStringLiteral("tdopen:%1").arg(fileId(full)), mediaWidth,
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
                                        type == QLatin1String("messageVideoNote") ? 200 : 360, href, mediaWidth,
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
        const QString img = file.isEmpty() ? QString() : imageHtml(file, 160, QString(), mediaWidth);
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
    QScrollBar *bar = view_->verticalScrollBar();
    const int fromBottom = bar->maximum() - bar->value();
    rendering_ = true;
    // The old document remains visible while constructing the replacement.
    auto *document = new QTextDocument(view_);
    document->setDefaultFont(view_->font());
    ChatTranscript transcript(*document, view_->palette(), view_->cardWidth(leftWithAvatars_), leftWithAvatars_);
    if (messages_.isEmpty()) {
        transcript.showEmpty(currentChat_ != 0);
    }
    const auto chat = chats_.constFind(currentChat_);
    const qint64 lastRead = chat != chats_.cend() ? chat->lastReadOutbox : 0;
    QDate previousDate;
    qint64 previousSeconds = 0;
    QJsonObject previousSender;
    bool previousOutgoing = false;
    QJsonArray newlyViewed;
    for (auto it = messages_.cbegin(); it != messages_.cend(); ++it) {
        const QJsonObject &m = it.value();
        const bool outgoing = m.value("is_outgoing").toBool();
        const qint64 seconds = m.value("date").toInteger();
        const QDateTime time = QDateTime::fromSecsSinceEpoch(seconds);
        const bool sameDay = previousDate == time.date();
        if (!sameDay) {
            transcript.addDay(time.date());
        }
        const QJsonObject sender = m.value("sender_id").toObject();
        const QJsonObject content = m.value("content").toObject();
        MessageCard card;
        card.outgoing = outgoing;
        card.grouped = sameDay && outgoing == previousOutgoing && sender == previousSender
                       && seconds >= previousSeconds && seconds - previousSeconds <= 300;
        if (!card.grouped && !outgoing) {
            card.author = senderName(m);
        }
        if (leftWithAvatars_ && !card.grouped) {
            card.avatar = senderAvatar(m).pixmap(30, 30).toImage();
        }
        card.bodyHtml = messageBody(content, card.mediaWidth);
        card.plainText = contentText(content);
        card.quote = replyPreview(m);
        card.time = time.toString(QStringLiteral("HH:mm"));
        if (outgoing) {
            const QString state = m.value("sending_state").toObject().value("@type").toString();
            if (state == QLatin1String("messageSendingStatePending")) {
                card.status = QStringLiteral("· отправляется");
            } else if (state == QLatin1String("messageSendingStateFailed")) {
                card.status = QStringLiteral("· ошибка отправки");
            } else {
                card.status = it.key() <= lastRead ? QStringLiteral("✓✓") : QStringLiteral("✓");
            }
        }
        transcript.addMessage(card);
        previousDate = time.date();
        previousSeconds = seconds;
        previousSender = sender;
        previousOutgoing = outgoing;
        if (!outgoing && !viewed_.contains(it.key())) {
            viewed_.insert(it.key());
            newlyViewed.append(it.key());
        }
    }

    view_->setDocument(document);
    bar->setValue(bar->maximum() - fromBottom);
    rendering_ = false;
    updateJumpButton();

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
    sendContent(currentChat_, {
        {"@type", "inputMessageText"},
        {"text", QJsonObject{{"@type", "formattedText"}, {"text", text}}},
    });
}

void MainWindow::sendContent(qint64 chatId, const QJsonObject &content)
{
    td_->send(QJsonObject{
        {"@type", "sendMessage"},
        {"chat_id", chatId},
        {"input_message_content", content},
    }, [this](const QJsonObject &result) {
        if (result.value("@type").toString() == QLatin1String("error")) {
            statusBar()->showMessage(QStringLiteral("Не отправлено: ") + result.value("message").toString(), 8000);
        }
    });
}
