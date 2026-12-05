#pragma once

#include <QDialog>
#include <QJsonObject>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTabWidget;
class TdClient;

class MediaPicker : public QDialog {
public:
    explicit MediaPicker(TdClient &td, QWidget *parent = nullptr);
    QJsonObject content() const { return content_; }

private:
    void loadStickerSets();
    void loadStickers();
    void loadGifs();
    void chooseCurrent();
    void chooseLocalGif();
    void addMedia(QListWidget &list, const QString &label, QJsonObject content, int previewId,
                  const QString &minithumbnail = QString());
    void updateButtons();

    TdClient &td_;
    QTabWidget *tabs_;
    QComboBox *sets_;
    QListWidget *stickers_;
    QListWidget *gifs_;
    QLabel *stickerStatus_;
    QLabel *gifStatus_;
    QPushButton *send_;
    QPushButton *openGif_;
    QJsonObject content_;
    int stickerGeneration_ = 0;
    bool gifsRequested_ = false;
};
