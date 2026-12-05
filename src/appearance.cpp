#include "appearance.h"

#include <QApplication>
#include <QFont>
#include <QSettings>
#include <QStyle>
#include <QStyleFactory>

QPalette oxygenPalette()
{
    QPalette p;
    const QColor text(31, 28, 27);
    p.setColor(QPalette::Window, QColor(224, 223, 222));
    p.setColor(QPalette::WindowText, QColor(20, 19, 18));
    p.setColor(QPalette::Base, Qt::white);
    p.setColor(QPalette::AlternateBase, QColor(248, 247, 246));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, QColor(232, 231, 230));
    p.setColor(QPalette::ButtonText, QColor(20, 19, 18));
    p.setColor(QPalette::Highlight, QColor(67, 172, 232));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, QColor(0, 87, 174));
    p.setColor(QPalette::LinkVisited, QColor(69, 40, 134));
    p.setColor(QPalette::ToolTipBase, QColor(24, 21, 19));
    p.setColor(QPalette::ToolTipText, QColor(231, 253, 255));
    p.setColor(QPalette::PlaceholderText, QColor(137, 136, 135));
    p.setColor(QPalette::Light, Qt::white);
    p.setColor(QPalette::Midlight, QColor(242, 241, 240));
    p.setColor(QPalette::Mid, QColor(184, 181, 178));
    p.setColor(QPalette::Dark, QColor(136, 134, 132));
    p.setColor(QPalette::Shadow, QColor(118, 116, 114));
    p.setColor(QPalette::Inactive, QPalette::Highlight, QColor(194, 224, 245));
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, text);
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(161, 159, 157));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(161, 159, 157));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(161, 159, 157));
    return p;
}

QString requestedWidgetStyle()
{
    const QString override = qEnvironmentVariable("OXYGRAM_STYLE");
    return override.isEmpty()
        ? QSettings().value("ui/style", QStringLiteral("Oxygen")).toString()
        : override;
}

void applyAppearance()
{
    static const QFont defaultFont = QApplication::font();
    QSettings settings;
    const QString wanted = requestedWidgetStyle();
    if (QApplication::setStyle(wanted) == nullptr) {
        qWarning("Style \"%s\" not found (installed: %s), falling back to Fusion. "
                 "Install the Qt6 Oxygen style for the real Oxygen look.",
                 qPrintable(wanted), qPrintable(QStyleFactory::keys().join(QStringLiteral(", "))));
        QApplication::setStyle(QStringLiteral("Fusion"));
    }

    QApplication::setPalette(settings.value("ui/oxygenPalette", true).toBool()
                                 ? oxygenPalette()
                                 : QApplication::style()->standardPalette());

    QFont font = defaultFont;
    const int size = settings.value("ui/fontSize", 0).toInt();
    if (size > 0) {
        font.setPointSize(size);
    }
    QApplication::setFont(font);
}
