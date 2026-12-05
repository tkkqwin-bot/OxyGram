#pragma once

#include <QDialog>
#include <QJsonObject>

class QCheckBox;
class QImage;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class TdClient;

// KDE 4 style settings dialog (icon list on the left, pages on the right).
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(TdClient *td, QWidget *parent = nullptr);

signals:
    void appearanceChanged();

private slots:
    void apply();
    void changePhoto();
    void logOut();

private:
    QWidget *createProfilePage();
    QWidget *createAppearancePage();
    QWidget *createAccountPage();
    void loadProfile();
    void setPhoto(const QImage &image);
    void sendChecked(const QJsonObject &request, const QString &what);

    TdClient *td_;

    QLabel *photo_ = nullptr;
    QLineEdit *firstName_ = nullptr;
    QLineEdit *lastName_ = nullptr;
    QLineEdit *username_ = nullptr;
    QPlainTextEdit *bio_ = nullptr;
    QLabel *phone_ = nullptr;

    QComboBox *style_ = nullptr;
    QSpinBox *fontSize_ = nullptr;
    QComboBox *theme_ = nullptr;
    QCheckBox *wideChatLayout_ = nullptr;

    QString origFirst_, origLast_, origUsername_, origBio_;
    bool profileLoaded_ = false;
};
