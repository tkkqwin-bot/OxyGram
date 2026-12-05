#include "appearance.h"
#include "mainwindow.h"

#include <QApplication>
#include <QFile>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("oxygram"));
    QApplication::setApplicationName(QStringLiteral("Oxygram"));

    // Oxygen widget style + palette + font, from settings.
    applyAppearance();

    // Oxygen icons.
    QStringList iconPaths = QIcon::themeSearchPaths();
    for (const QString &path : {QStringLiteral("/usr/pkg/share/icons"), QStringLiteral("/usr/local/share/icons")}) {
        if (!iconPaths.contains(path)) {
            iconPaths.append(path);
        }
    }
    QIcon::setThemeSearchPaths(iconPaths);
    for (const QString &path : std::as_const(iconPaths)) {
        if (QFile::exists(path + QStringLiteral("/oxygen/index.theme"))) {
            QIcon::setThemeName(QStringLiteral("oxygen"));
            break;
        }
    }

    MainWindow window;
    window.show();
    return app.exec();
}
