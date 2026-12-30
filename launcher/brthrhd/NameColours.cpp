// SPDX-License-Identifier: GPL-3.0-only
#include "NameColours.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace NameColours {
namespace {
constexpr int kRoundMs = 3000;  // how long moving colours take to come round

/** A bright, slightly soft colour of the rainbow: 0 is red, 1 is red again. */
QColor hue(double h)
{
    h -= std::floor(h);
    const auto part = [h](int n) {
        const double k = std::fmod(n + h * 6, 6);
        return int(std::lround(255 * (1 - 0.65 * std::clamp(std::min(k, 4 - k), 0.0, 1.0))));
    };
    return { part(5), part(3), part(1) };
}

QColor mix(const QColor& a, const QColor& b, double t)
{
    const auto part = [t](int x, int y) { return int(std::lround(x + (y - x) * t)); };
    return { part(a.red(), b.red()), part(a.green(), b.green()), part(a.blue(), b.blue()) };
}
}  // namespace

QString Look::toString() const
{
    if (plain())
        return {};
    QStringList parts;
    for (const auto& c : colours)
        parts << c.name().mid(1);
    const QString text = rainbow ? QStringLiteral("rainbow") : parts.join('-');
    return moves && (rainbow || colours.size() > 1) ? text + '~' : text;
}

Look parse(const QString& text)
{
    static const QRegularExpression form("\\A(?:(rainbow)|([0-9a-f]{6}(?:-[0-9a-f]{6}){0,2}))(~?)\\z");
    const auto m = form.match(text);
    Look look;
    if (!m.hasMatch())
        return look;
    look.rainbow = !m.captured(1).isEmpty();
    look.moves = !m.captured(3).isEmpty();
    for (const auto& c : m.captured(2).split('-', Qt::SkipEmptyParts))
        look.colours << QColor('#' + c);
    return look;
}

QList<QColor> letters(const Look& look, int count, qint64 ms)
{
    QList<QColor> out;
    const double shift = look.moves ? double(ms % kRoundMs) / kRoundMs : 0;
    for (int i = 0; i < count; ++i) {
        double at = i / double(std::max(1, count - 1));
        if (look.rainbow) {
            out << hue(0.8 * at - shift);
            continue;
        }
        if (look.colours.isEmpty()) {
            out << QColor(Qt::white);
            continue;
        }
        if (look.moves) {
            // there and back again, so that it has no seam
            double round = at / 2 - shift;
            round -= std::floor(round);
            at = round < 0.5 ? round * 2 : 2 - round * 2;
        }
        const int last = int(look.colours.size()) - 1;
        const double place = at * last;
        const int from = std::min(int(place), std::max(0, last - 1));
        out << mix(look.colours[from], look.colours[std::min(from + 1, last)], place - from);
    }
    return out;
}
}  // namespace NameColours
