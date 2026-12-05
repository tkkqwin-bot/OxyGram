#include "mediapicker.h"
#include "tdclient.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

QJsonObject fileInput(int id)
{
    return {{"@type", "inputFileId"}, {"id", id}};
}

QJsonObject gifContent(const QJsonObject &file, QSize size, int duration)
{
    return {
        {"@type", "inputMessageAnimation"},
        {"animation", QJsonObject{{"@type", "inputAnimation"}, {"animation", file},
                                   {"width", size.width()}, {"height", size.height()}, {"duration", duration}}},
    };
}

QJsonObject stickerContent(const QJsonObject &sticker)
{
    const int id = sticker.value("sticker").toObject().value("id").toInt();
    return {
        {"@type", "inputMessageSticker"},
        {"sticker", QJsonObject{{"@type", "inputSticker"}, {"sticker", fileInput(id)},
                                 {"width", sticker.value("width")}, {"height", sticker.value("height")}}},
        {"emoji", sticker.value("emoji")},
    };
}

int previewFileId(const QJsonObject &media)
{
    const auto thumb = media.value("thumbnail").toObject();
    // A GIF thumbnail can be a video. Only download thumbnails Qt can read.
    if (thumb.value("format").toObject().value("@type").toString() == QLatin1String("thumbnailFormatMpeg4")) {
        return 0;
    }
    return thumb.value("file").toObject().value("id").toInt();
}

void configureGrid(QListWidget &list, const QSize &itemSize, const QSize &iconSize)
{
    list.setViewMode(QListView::IconMode);
    list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);
    list.setUniformItemSizes(true);
    list.setGridSize(itemSize);
    list.setIconSize(iconSize);
    list.setTextElideMode(Qt::ElideRight);
}

void showMediaStatus(QLabel &status, const QJsonObject &result, bool empty, const QString &emptyMessage)
{
    if (result.value("@type").toString() == QLatin1String("error")) {
        status.setText(QStringLiteral("Не удалось загрузить · %1").arg(result.value("message").toString()));
    } else {
        status.setText(emptyMessage);
    }
    status.setVisible(empty);
}

}  // namespace

MediaPicker::MediaPicker(TdClient &td, QWidget *parent)
    : QDialog(parent),
      td_(td),
      tabs_(new QTabWidget),
      sets_(new QComboBox),
      stickers_(new QListWidget),
      gifs_(new QListWidget),
      stickerStatus_(new QLabel),
      gifStatus_(new QLabel)
{
    setWindowTitle(QStringLiteral("Стикеры и GIF"));
    resize(540, 420);
    sets_->setAccessibleName(QStringLiteral("Набор стикеров"));
    sets_->addItem(QStringLiteral("Недавние"), QStringLiteral("recent"));
    sets_->addItem(QStringLiteral("Избранное"), QStringLiteral("favorite"));
    configureGrid(*stickers_, {90, 87}, {56, 56});
    configureGrid(*gifs_, {122, 100}, {94, 64});
    stickerStatus_->setTextFormat(Qt::PlainText);
    stickerStatus_->setWordWrap(true);
    gifStatus_->setTextFormat(Qt::PlainText);
    gifStatus_->setWordWrap(true);

    auto *stickerPage = new QWidget;
    auto *stickerLayout = new QVBoxLayout(stickerPage);
    stickerLayout->addWidget(sets_);
    stickerLayout->addWidget(stickerStatus_);
    stickerLayout->addWidget(stickers_, 1);
    tabs_->addTab(stickerPage, QStringLiteral("Стикеры"));
    auto *gifPage = new QWidget;
    auto *gifLayout = new QVBoxLayout(gifPage);
    gifLayout->addWidget(gifStatus_);
    gifLayout->addWidget(gifs_, 1);
    tabs_->addTab(gifPage, QStringLiteral("GIF"));

    auto *buttons = new QDialogButtonBox;
    send_ = buttons->addButton(QStringLiteral("Отправить"), QDialogButtonBox::AcceptRole);
    openGif_ = buttons->addButton(QStringLiteral("Отправить GIF с диска…"), QDialogButtonBox::ActionRole);
    buttons->addButton(QStringLiteral("Отмена"), QDialogButtonBox::RejectRole);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs_);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(send_, &QPushButton::clicked, this, &MediaPicker::chooseCurrent);
    connect(openGif_, &QPushButton::clicked, this, &MediaPicker::chooseLocalGif);
    connect(sets_, &QComboBox::currentIndexChanged, this, &MediaPicker::loadStickers);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int tab) {
        if (tab == 1 && !gifsRequested_) {
            loadGifs();
        }
        updateButtons();
    });
    for (auto *list : {stickers_, gifs_}) {
        connect(list, &QListWidget::currentItemChanged, this, &MediaPicker::updateButtons);
        connect(list, &QListWidget::itemActivated, this, &MediaPicker::chooseCurrent);
    }
    updateButtons();
    loadStickerSets();
    loadStickers();
}

void MediaPicker::loadStickerSets()
{
    QPointer<MediaPicker> self(this);
    td_.send({{"@type", "getInstalledStickerSets"}, {"sticker_type", QJsonObject{{"@type", "stickerTypeRegular"}}}},
             [self](const QJsonObject &result) {
        if (!self) {
            return;
        }
        for (const auto &value : result.value("sets").toArray()) {
            const auto set = value.toObject();
            const auto id = set.value("id").toString();
            if (!id.isEmpty()) {
                self->sets_->addItem(set.value("title").toString(), id);
            }
        }
    });
}

void MediaPicker::loadStickers()
{
    const QString choice = sets_->currentData().toString();
    QJsonObject request;
    if (choice == QLatin1String("recent")) {
        request = {{"@type", "getRecentStickers"}, {"is_attached", false}};
    } else if (choice == QLatin1String("favorite")) {
        request = {{"@type", "getFavoriteStickers"}};
    } else {
        request = {{"@type", "getStickerSet"}, {"set_id", choice}};
    }
    stickers_->clear();
    stickerStatus_->setText(QStringLiteral("Загружаю стикеры…"));
    stickerStatus_->show();
    const int generation = ++stickerGeneration_;
    QPointer<MediaPicker> self(this);
    td_.send(request, [self, generation](const QJsonObject &result) {
        if (!self || generation != self->stickerGeneration_) {
            return;
        }
        for (const auto &value : result.value("stickers").toArray()) {
            const auto sticker = value.toObject();
            const int id = sticker.value("sticker").toObject().value("id").toInt();
            if (id <= 0) {
                continue;
            }
            int preview = previewFileId(sticker);
            if (!preview && sticker.value("format").toObject().value("@type").toString() == QLatin1String("stickerFormatWebp")) {
                preview = id;
            }
            const QString emoji = sticker.value("emoji").toString();
            self->addMedia(*self->stickers_, emoji.isEmpty() ? QStringLiteral("Стикер") : emoji,
                           stickerContent(sticker), preview);
        }
        showMediaStatus(*self->stickerStatus_, result, self->stickers_->count() == 0,
                        QStringLiteral("Здесь пока нет стикеров. Выберите другой набор."));
    });
}

void MediaPicker::loadGifs()
{
    gifsRequested_ = true;
    gifStatus_->setText(QStringLiteral("Загружаю сохранённые GIF…"));
    gifStatus_->show();
    QPointer<MediaPicker> self(this);
    td_.send({{"@type", "getSavedAnimations"}}, [self](const QJsonObject &result) {
        if (!self) {
            return;
        }
        for (const auto &value : result.value("animations").toArray()) {
            const auto animation = value.toObject();
            const int id = animation.value("animation").toObject().value("id").toInt();
            if (id <= 0) {
                continue;
            }
            const QString name = animation.value("file_name").toString();
            const QSize size(animation.value("width").toInt(), animation.value("height").toInt());
            self->addMedia(*self->gifs_, name.isEmpty() ? QStringLiteral("GIF") : name,
                           gifContent(fileInput(id), size, animation.value("duration").toInt()),
                           previewFileId(animation),
                           animation.value("minithumbnail").toObject().value("data").toString());
        }
        showMediaStatus(*self->gifStatus_, result, self->gifs_->count() == 0,
                        QStringLiteral("Сохранённых GIF пока нет. Можно выбрать GIF с диска."));
        self->gifsRequested_ = result.value("@type").toString() != QLatin1String("error");
    });
}

void MediaPicker::addMedia(QListWidget &list, const QString &label, QJsonObject content, int previewId,
                          const QString &minithumbnail)
{
    auto *item = new QListWidgetItem(label, &list);
    item->setData(Qt::UserRole, content);
    const QImage mini = QImage::fromData(QByteArray::fromBase64(minithumbnail.toLatin1()));
    if (!mini.isNull()) {
        item->setIcon(QPixmap::fromImage(mini.scaled(list.iconSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
    if (previewId <= 0) {
        return;
    }
    const QPersistentModelIndex index(list.indexFromItem(item));
    const QSize size = list.iconSize();
    QPointer<QListWidget> target(&list);
    td_.downloadFile(previewId, 1, [target, index, size](const QString &path) {
        if (!target || !index.isValid() || path.isEmpty()) {
            return;
        }
        QImageReader reader(path);
        const QSize source = reader.size();
        if (source.isValid()) {
            reader.setScaledSize(source.scaled(size, Qt::KeepAspectRatio));
        }
        const QImage preview = reader.read();
        if (!preview.isNull()) {
            target->model()->setData(index, QIcon(QPixmap::fromImage(preview)), Qt::DecorationRole);
        }
    });
}

void MediaPicker::chooseCurrent()
{
    auto *current = (tabs_->currentIndex() == 0 ? stickers_ : gifs_)->currentItem();
    if (current) {
        content_ = current->data(Qt::UserRole).toJsonObject();
        accept();
    }
}

void MediaPicker::chooseLocalGif()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Выберите GIF"), QString(),
                                                      QStringLiteral("GIF (*.gif *.GIF)"));
    if (path.isEmpty()) {
        return;
    }
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    const QSize size = reader.size();
    if (reader.format() != QByteArrayLiteral("gif") || !size.isValid() || size.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("GIF"), QStringLiteral("Файл не удалось прочитать как GIF."));
        return;
    }
    content_ = gifContent({{"@type", "inputFileLocal"}, {"path", QFileInfo(path).absoluteFilePath()}}, size, 0);
    accept();
}

void MediaPicker::updateButtons()
{
    const bool stickersTab = tabs_->currentIndex() == 0;
    send_->setEnabled((stickersTab ? stickers_ : gifs_)->currentItem() != nullptr);
    openGif_->setVisible(!stickersTab);
}
