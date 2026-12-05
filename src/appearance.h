#pragma once

#include <QPalette>
#include <QString>

// KDE 4 "Oxygen" colour scheme.
QPalette oxygenPalette();
QString appearanceTheme();

// The requested widget style, including the environment override.
QString requestedWidgetStyle();

// Applies widget style, palette and font from QSettings ("ui/..." keys).
void applyAppearance();
