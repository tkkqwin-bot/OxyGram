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

static QPalette darkOxygenPalette()
{
    // Match the warm window, view and selection colors in KDE's Oxygen Dark.
    const QColor window(38, 36, 35);
    const QColor base(30, 29, 29);
    const QColor ink(255, 230, 222);
    const QColor muted(184, 171, 162);
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, QColor(255, 232, 223));
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(33, 31, 30));
    p.setColor(QPalette::Text, ink);
    p.setColor(QPalette::Button, QColor(57, 53, 50));
    p.setColor(QPalette::ButtonText, QColor(255, 234, 225));
    p.setColor(QPalette::Highlight, QColor(247, 159, 82));
    p.setColor(QPalette::HighlightedText, window);
    p.setColor(QPalette::Link, QColor(113, 184, 255));
    p.setColor(QPalette::LinkVisited, QColor(196, 164, 239));
    p.setColor(QPalette::ToolTipBase, QColor(24, 21, 19));
    p.setColor(QPalette::ToolTipText, ink);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Light, QColor(117, 105, 96));
    p.setColor(QPalette::Midlight, QColor(77, 69, 64));
    p.setColor(QPalette::Mid, QColor(63, 56, 52));
    p.setColor(QPalette::Dark, QColor(34, 31, 29));
    p.setColor(QPalette::Shadow, QColor(21, 19, 18));
    p.setColor(QPalette::Inactive, QPalette::Highlight, QColor(131, 86, 53));
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, ink);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, muted);
    }
    return p;
}

static QString oxygenFallbackStyleSheet()
{
    return QStringLiteral(R"(
        QPushButton, QToolButton {
            border: 1px solid palette(dark);
            border-radius: 6px;
            padding: 3px 9px;
            background: qlineargradient(x1:0,y1:0,x2:0,y2:1,
                stop:0 palette(light), stop:0.08 palette(midlight),
                stop:0.48 palette(button), stop:1 palette(window));
        }
        QPushButton:hover, QPushButton:focus, QToolButton:hover, QToolButton:focus {
            border-color: palette(highlight);
        }
        QPushButton:pressed, QToolButton:pressed {
            background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 palette(window), stop:1 palette(midlight));
        }
        QLineEdit {
            border: 1px solid palette(dark);
            border-radius: 5px;
            padding: 3px 6px;
            background: palette(base);
        }
        QLineEdit:focus, QComboBox:focus {
            border: 1px solid palette(highlight);
        }
    )");
}

QString appearanceTheme()
{
    QSettings settings;
    const auto previous = settings.value("ui/oxygenPalette", true).toBool() ? "light" : "system";
    return settings.value("ui/theme", QLatin1String(previous)).toString();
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
    qApp->setStyleSheet(QString());
    const bool useFallback = QApplication::setStyle(wanted) == nullptr;
    if (useFallback) {
        QApplication::setStyle(QStringLiteral("Fusion"));
        qWarning("Qt style %s is unavailable. Using the built-in fallback.", qPrintable(wanted));
    }

    const auto theme = appearanceTheme();
    QPalette palette = oxygenPalette();
    if (theme == QLatin1String("dark")) {
        palette = darkOxygenPalette();
    } else if (theme == QLatin1String("system")) {
        palette = QApplication::style()->standardPalette();
    }
    QApplication::setPalette(palette);
    if (useFallback && wanted.compare(QStringLiteral("Oxygen"), Qt::CaseInsensitive) == 0) {
        qApp->setStyleSheet(oxygenFallbackStyleSheet());
    }

    QFont font = defaultFont;
    const int size = settings.value("ui/fontSize", 0).toInt();
    if (size > 0) {
        font.setPointSize(size);
    }
    QApplication::setFont(font);
}
