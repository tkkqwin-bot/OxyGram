#include "settingsdialog.h"
#include "appearance.h"
#include "tdclient.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>
#include <QVBoxLayout>

namespace {

QIcon icon(const char *name, QStyle::StandardPixmap fallback)
{
    return QIcon::fromTheme(QString::fromLatin1(name), qApp->style()->standardIcon(fallback));
}

// Page with a KPageDialog-like header: big bold title and a separator line.
QWidget *makePage(const QString &title, QWidget *content)
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *header = new QLabel(title);
    QFont font = header->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.3);
    header->setFont(font);
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    layout->addWidget(header);
    layout->addWidget(line);
    layout->addWidget(content);
    layout->addStretch();
    return page;
}

}  // namespace

SettingsDialog::SettingsDialog(TdClient *td, QWidget *parent)
    : QDialog(parent)
    , td_(td)
{
    setWindowTitle(QStringLiteral("Настройка — Oxygram"));
    setWindowIcon(icon("configure", QStyle::SP_FileDialogDetailedView));
    resize(640, 460);

    auto *pages = new QListWidget;
    pages->setViewMode(QListView::IconMode);
    pages->setFlow(QListView::TopToBottom);
    pages->setWrapping(false);
    pages->setMovement(QListView::Static);
    pages->setIconSize(QSize(32, 32));
    pages->setGridSize(QSize(104, 64));
    pages->setFixedWidth(112);
    pages->setSpacing(2);

    auto *stack = new QStackedWidget;
    auto addPage = [&](const QIcon &pageIcon, const QString &name, QWidget *page) {
        auto *item = new QListWidgetItem(pageIcon, name, pages);
        item->setTextAlignment(Qt::AlignHCenter);
        stack->addWidget(page);
    };
    addPage(icon("user-identity", QStyle::SP_DirHomeIcon), QStringLiteral("Профиль"), createProfilePage());
    addPage(icon("preferences-desktop-theme", QStyle::SP_DesktopIcon), QStringLiteral("Внешний вид"),
            createAppearancePage());
    addPage(icon("preferences-system-login", QStyle::SP_DialogApplyButton), QStringLiteral("Аккаунт"),
            createAccountPage());
    connect(pages, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    pages->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("ОК"));
    buttons->button(QDialogButtonBox::Apply)->setText(QStringLiteral("Применить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &SettingsDialog::apply);

    auto *body = new QHBoxLayout;
    body->addWidget(pages);
    body->addWidget(stack, 1);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(body);
    layout->addWidget(buttons);

    loadProfile();
}

// ---------------------------------------------------------------- pages

QWidget *SettingsDialog::createProfilePage()
{
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);

    auto *photoRow = new QHBoxLayout;
    photo_ = new QLabel;
    photo_->setFixedSize(96, 96);
    photo_->setAlignment(Qt::AlignCenter);
    photo_->setFrameShape(QFrame::StyledPanel);
    auto *changePhoto = new QPushButton(icon("camera-photo", QStyle::SP_DialogOpenButton),
                                        QStringLiteral("Сменить фото..."));
    connect(changePhoto, &QPushButton::clicked, this, &SettingsDialog::changePhoto);
    photoRow->addWidget(photo_);
    photoRow->addWidget(changePhoto, 0, Qt::AlignVCenter);
    photoRow->addStretch();
    layout->addLayout(photoRow);

    auto *form = new QFormLayout;
    firstName_ = new QLineEdit;
    lastName_ = new QLineEdit;
    username_ = new QLineEdit;
    username_->setPlaceholderText(QStringLiteral("без @"));
    bio_ = new QPlainTextEdit;
    bio_->setMaximumHeight(80);
    bio_->setPlaceholderText(QStringLiteral("Несколько слов о себе (до 70 символов)"));
    form->addRow(QStringLiteral("&Имя:"), firstName_);
    form->addRow(QStringLiteral("&Фамилия:"), lastName_);
    form->addRow(QStringLiteral("Имя &пользователя:"), username_);
    form->addRow(QStringLiteral("&О себе:"), bio_);
    layout->addLayout(form);

    return makePage(QStringLiteral("Профиль"), content);
}

QWidget *SettingsDialog::createAppearancePage()
{
    QSettings settings;
    auto *content = new QWidget;
    auto *form = new QFormLayout(content);

    style_ = new QComboBox;
    const auto styles = QStyleFactory::keys();
    const auto oxygen = QStringLiteral("Oxygen");
    style_->addItem(QStringLiteral("Oxygen (автовыбор)"), oxygen);
    for (const QString &key : styles) {
        if (key.compare(oxygen, Qt::CaseInsensitive) != 0) {
            style_->addItem(key, key);
        }
    }
    const int current = style_->findData(settings.value("ui/style", oxygen).toString(),
                                         Qt::UserRole, Qt::MatchFixedString);
    style_->setCurrentIndex(current >= 0 ? current : 0);

    theme_ = new QComboBox;
    theme_->addItem(QStringLiteral("Светлая Oxygen"), QStringLiteral("light"));
    theme_->addItem(QStringLiteral("Тёмная Oxygen"), QStringLiteral("dark"));
    theme_->addItem(QStringLiteral("Системная"), QStringLiteral("system"));
    theme_->setCurrentIndex(qMax(0, theme_->findData(appearanceTheme())));
    wideChatLayout_ = new QCheckBox(QStringLiteral("Сообщения слева и аватары отправителей"));
    wideChatLayout_->setChecked(settings.value("ui/wideChatLayout", true).toBool());

    fontSize_ = new QSpinBox;
    fontSize_->setRange(0, 24);
    fontSize_->setSpecialValueText(QStringLiteral("Системный"));
    fontSize_->setSuffix(QStringLiteral(" пт"));
    fontSize_->setValue(settings.value("ui/fontSize", 0).toInt());

    form->addRow(QStringLiteral("&Стиль виджетов:"), style_);
    form->addRow(QStringLiteral("&Цветовая схема:"), theme_);
    form->addRow(QStringLiteral("&Размер шрифта:"), fontSize_);
    form->addRow(QStringLiteral("В развёрнутом окне:"), wideChatLayout_);
    if (!styles.contains(oxygen, Qt::CaseInsensitive)) {
        auto *hint = new QLabel(QStringLiteral("Плагин Oxygen для Qt6 не найден. Автовыбор поддерживает встроенное оформление."));
        hint->setWordWrap(true);
        form->addRow(hint);
    }
    if (!qEnvironmentVariableIsEmpty("OXYGRAM_STYLE")) {
        auto *hint = new QLabel(QStringLiteral("В этом сеансе стиль задаёт OXYGRAM_STYLE (%1).")
                                    .arg(requestedWidgetStyle()));
        hint->setTextFormat(Qt::PlainText);
        hint->setWordWrap(true);
        form->addRow(hint);
    }
    return makePage(QStringLiteral("Внешний вид"), content);
}

QWidget *SettingsDialog::createAccountPage()
{
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    auto *form = new QFormLayout;
    phone_ = new QLabel(QStringLiteral("..."));
    phone_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *dataDir = new QLabel(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    dataDir->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dataDir->setWordWrap(true);
    form->addRow(QStringLiteral("Телефон:"), phone_);
    form->addRow(QStringLiteral("Данные:"), dataDir);
    layout->addLayout(form);

    auto *resetKeys = new QPushButton(icon("edit-clear", QStyle::SP_DialogResetButton),
                                      QStringLiteral("Сбросить api_id / api_hash"));
    connect(resetKeys, &QPushButton::clicked, this, [this] {
        QSettings().remove("api");
        QMessageBox::information(this, windowTitle(),
                                 QStringLiteral("Ключи будут запрошены при следующем запуске."));
    });
    auto *logout = new QPushButton(icon("system-log-out", QStyle::SP_DialogCloseButton),
                                   QStringLiteral("Выйти из аккаунта"));
    connect(logout, &QPushButton::clicked, this, &SettingsDialog::logOut);
    layout->addSpacing(12);
    layout->addWidget(resetKeys, 0, Qt::AlignLeft);
    layout->addWidget(logout, 0, Qt::AlignLeft);
    return makePage(QStringLiteral("Аккаунт"), content);
}

// ---------------------------------------------------------------- profile

void SettingsDialog::setPhoto(const QImage &image)
{
    const int side = 92;
    QPixmap pixmap(side, side);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, side, side));
    painter.setClipPath(clip);
    const QImage scaled = image.scaled(side, side, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    painter.drawImage((side - scaled.width()) / 2, (side - scaled.height()) / 2, scaled);
    photo_->setPixmap(pixmap);
}

void SettingsDialog::loadProfile()
{
    QPointer<SettingsDialog> self(this);
    td_->send(QJsonObject{{"@type", "getMe"}}, [self](const QJsonObject &user) {
        if (!self || user.value("@type").toString() != QLatin1String("user")) {
            return;
        }
        self->origFirst_ = user.value("first_name").toString();
        self->origLast_ = user.value("last_name").toString();
        self->origUsername_ = user.value("usernames").toObject().value("editable_username").toString();
        self->firstName_->setText(self->origFirst_);
        self->lastName_->setText(self->origLast_);
        self->username_->setText(self->origUsername_);
        self->phone_->setText(QLatin1Char('+') + user.value("phone_number").toString());

        const int photoId = user.value("profile_photo").toObject().value("big").toObject().value("id").toInt();
        if (photoId != 0) {
            self->td_->downloadFile(photoId, 16, [self](const QString &path) {
                if (self && !path.isEmpty()) {
                    self->setPhoto(QImage(path));
                }
            });
        }

        self->td_->send(QJsonObject{{"@type", "getUserFullInfo"}, {"user_id", user.value("id").toInteger()}},
                        [self](const QJsonObject &full) {
            if (!self) {
                return;
            }
            self->origBio_ = full.value("bio").toObject().value("text").toString();
            self->bio_->setPlainText(self->origBio_);
            self->profileLoaded_ = true;
        });
    });
}

void SettingsDialog::changePhoto()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Выберите фото"),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        QStringLiteral("Изображения (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (path.isEmpty()) {
        return;
    }
    const QImage image(path);
    if (image.isNull()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Не удалось открыть изображение."));
        return;
    }
    setPhoto(image);
    sendChecked(QJsonObject{
        {"@type", "setProfilePhoto"},
        {"photo", QJsonObject{
            {"@type", "inputChatPhotoStatic"},
            {"photo", QJsonObject{{"@type", "inputFileLocal"}, {"path", path}}},
        }},
        {"is_public", false},
    }, QStringLiteral("фото профиля"));
}

void SettingsDialog::sendChecked(const QJsonObject &request, const QString &what)
{
    QPointer<SettingsDialog> self(this);
    QWidget *owner = parentWidget();
    td_->send(request, [self, owner, what](const QJsonObject &result) {
        if (result.value("@type").toString() == QLatin1String("error")) {
            QMessageBox::warning(self ? static_cast<QWidget *>(self.data()) : owner,
                                 QStringLiteral("Oxygram"),
                                 QStringLiteral("Не удалось изменить %1: %2")
                                     .arg(what, result.value("message").toString()));
        }
    });
}

// ---------------------------------------------------------------- apply / logout

void SettingsDialog::apply()
{
    if (profileLoaded_) {
        const QString first = firstName_->text().trimmed();
        const QString last = lastName_->text().trimmed();
        if (first != origFirst_ || last != origLast_) {
            if (first.isEmpty()) {
                QMessageBox::warning(this, windowTitle(), QStringLiteral("Имя не может быть пустым."));
            } else {
                sendChecked(QJsonObject{{"@type", "setName"}, {"first_name", first}, {"last_name", last}},
                            QStringLiteral("имя"));
                origFirst_ = first;
                origLast_ = last;
            }
        }
        QString username = username_->text().trimmed();
        if (username.startsWith(QLatin1Char('@'))) {
            username.remove(0, 1);
        }
        if (username != origUsername_) {
            sendChecked(QJsonObject{{"@type", "setUsername"}, {"username", username}},
                        QStringLiteral("имя пользователя"));
            origUsername_ = username;
        }
        const QString bio = bio_->toPlainText().trimmed();
        if (bio != origBio_) {
            sendChecked(QJsonObject{{"@type", "setBio"}, {"bio", bio}}, QStringLiteral("описание"));
            origBio_ = bio;
        }
    }

    QSettings settings;
    settings.setValue("ui/style", style_->currentData());
    settings.setValue("ui/theme", theme_->currentData());
    settings.setValue("ui/wideChatLayout", wideChatLayout_->isChecked());
    settings.setValue("ui/fontSize", fontSize_->value());
    applyAppearance();
    emit appearanceChanged();
}

void SettingsDialog::logOut()
{
    if (QMessageBox::question(this, windowTitle(),
                              QStringLiteral("Выйти из аккаунта Telegram на этом компьютере?\n"
                                             "Локальная история будет удалена, Oxygram закроется."))
        != QMessageBox::Yes) {
        return;
    }
    td_->send(QJsonObject{{"@type", "logOut"}}, [](const QJsonObject &) { qApp->quit(); });
}
