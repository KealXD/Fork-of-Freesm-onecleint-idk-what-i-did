// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QList>
#include <QString>

/**
 * The colours of a premium player's name in game: "rainbow", or one to three RRGGBB colours with dashes between them (more
 * than one is a gradient), with a ~ at the end when they move. "" is the game's own white. The cosmetics mod does the same
 * sums (its NameColours), so what the launcher shows is what others see.
 */
namespace NameColours {
struct Look {
    bool rainbow = false;
    QList<QColor> colours;
    bool moves = false;
    bool plain() const { return !rainbow && colours.isEmpty(); }
    QString toString() const;
};
/** Plain for anything that isn't a look. */
Look parse(const QString& text);
/** One colour for each of that many letters, `ms` into the movement. */
QList<QColor> letters(const Look& look, int count, qint64 ms = 0);
}  // namespace NameColours
