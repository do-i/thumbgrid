// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 do-i and thumbgrid contributors
// Part of thumbgrid, a fork of easymodo/qimgv (GPLv3).
//
// Light/dark and contrast decisions shared by the theme, thumbnails and dialogs.

#pragma once

#include <QColor>

#include <initializer_list>

namespace tg::colorutil {

// HSV value at or below this counts as a dark background.
inline constexpr float kDarkValueMax = 0.45f;
// Perceived luma above this wants dark text on top (glyph on a chip or badge).
inline constexpr qreal kLightLumaMin = 0.55;

inline bool isDark(const QColor &c) { return c.valueF() <= kDarkValueMax; }

// Rec. 601 luma of the RGB channels, 0..1.
inline qreal luma(const QColor &c) {
    return 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
}

// Near-black on light backgrounds, near-white on dark ones.
inline QColor contrastGlyph(const QColor &background) {
    return luma(background) > kLightLumaMin ? QColor(25, 25, 25) : QColor(245, 245, 245);
}

// Linear RGB blend: t = 0 gives a, t = 1 gives b.
inline QColor mix(const QColor &a, const QColor &b, qreal t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

// Blend c toward target just far enough that its luma sits at least minDiff away
// from bg; target should be a color that contrasts with bg (e.g. the theme text).
// With several backgrounds, the result must clear every one of them.
inline QColor ensureContrast(const QColor &c, std::initializer_list<QColor> bgs, const QColor &target, qreal minDiff) {
    for(int step = 0; step <= 20; ++step) {
        const QColor m = mix(c, target, step / 20.0);
        bool clear = true;
        for(const QColor &bg : bgs)
            clear = clear && qAbs(luma(m) - luma(bg)) >= minDiff;
        if(clear)
            return m;
    }
    return target;
}

inline QColor ensureContrast(const QColor &c, const QColor &bg, const QColor &target, qreal minDiff) {
    return ensureContrast(c, {bg}, target, minDiff);
}

} // namespace tg::colorutil
