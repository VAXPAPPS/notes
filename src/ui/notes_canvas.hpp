#pragma once
/// @file notes_canvas.hpp
/// @brief 60fps Skia GPU ambient notes backdrop, checklist progress bar, note accent palette,
///        and crisp vector toolbar icons for VAXP Notes.

#include "enki/app/theme.hpp"
#include "enki/rendering/canvas.hpp"
#include "enki/rendering/color.hpp"
#include "enki/rendering/paint.hpp"
#include "enki/rendering/path.hpp"
#include "enki/widgets/detail/canvas_painter.hpp"

#include <algorithm>
#include <cmath>

namespace vnotes::gfx {

using namespace enki;

inline Color noteAccentColor(int idx, const ThemeData& theme) noexcept {
    switch (idx) {
        case 1: return 0xFFF59E0B; // Amber
        case 2: return 0xFF10B981; // Emerald
        case 3: return 0xFF38BDF8; // Sky
        case 4: return 0xFFA855F7; // Violet
        case 5: return 0xFFF43F5E; // Rose
        default: return theme.accent;
    }
}

inline Paint makeFill(Color c) {
    Paint p;
    p.setAntiAlias(true);
    p.setStyle(PaintStyle::Fill);
    p.setColor(c);
    return p;
}

inline Paint makeStroke(Color c, float w = 1.4f) {
    Paint p;
    p.setAntiAlias(true);
    p.setStyle(PaintStyle::Stroke);
    p.setStrokeWidth(w);
    p.setStrokeCap(StrokeCap::Round);
    p.setStrokeJoin(StrokeJoin::Round);
    p.setColor(c);
    return p;
}

// ── 1. Full-Window Ambient Writing Backdrop ──

inline WidgetPtr liveNotesBackdrop(Color accent, const ThemeData& theme) {
    return detail::canvasPainter({
        .painter = [accent, theme](Canvas& c, Size sz) {
            if (sz.width <= 4.0f || sz.height <= 4.0f) return;
            const bool dark = theme.is_dark;
            const Rect full{0.0f, 0.0f, sz.width, sz.height};

            Paint bg;
            bg.setAntiAlias(true);
            bg.setShader(Gradient::linear(
                Point{sz.width * 0.5f, 0.0f}, Point{sz.width * 0.5f, sz.height},
                {Colors::Transparent,
                 theme_colors::withAlpha(accent, dark ? 0.12f : 0.06f),
                 theme_colors::withAlpha(accent, dark ? 0.04f : 0.02f)},
                {0.0f, 0.38f, 1.0f}));
            c.drawRect(full, bg);

            Point orb{sz.width * 0.84f, sz.height * 0.18f};
            Paint glow;
            glow.setAntiAlias(true);
            glow.setShader(Gradient::radial(
                orb, 190.0f,
                {theme_colors::withAlpha(accent, dark ? 0.14f : 0.08f), Colors::Transparent},
                {0.0f, 1.0f}));
            c.drawCircle(orb, 190.0f, glow);
        },
        .width  = StyleValue::percent(100.0f),
        .height = StyleValue::percent(100.0f),
    });
}

// ── 2. Smooth Checklist Completion Progress Bar ──

inline WidgetPtr checklistProgressBar(float ratio, Color accent, const ThemeData& theme) {
    return detail::canvasPainter({
        .painter = [ratio, accent, theme](Canvas& c, Size sz) {
            const float h = 5.0f;
            const float y = (sz.height - h) * 0.5f;
            const BorderRadius rad = BorderRadius::circular(h * 0.5f);
            c.drawRRect(Rect{0.0f, y, sz.width, h}, rad,
                        makeFill(theme.is_dark ? 0x1AFFFFFF : 0x14000000));
            float w = std::clamp(ratio, 0.0f, 1.0f) * sz.width;
            if (w > 1.5f) {
                Color col = (ratio >= 0.999f) ? 0xFF10B981u : accent;
                c.drawRRect(Rect{0.0f, y, std::max(h, w), h}, rad, makeFill(col));
            }
        },
        .width  = StyleValue::point(84.0f),
        .height = StyleValue::point(10.0f),
    });
}

// ── 3. Interactive Markdown Checkbox Glyph ──

inline WidgetPtr checkBoxGlyph(bool checked, Color accent, const ThemeData& theme, float size = 16.0f) {
    return detail::canvasPainter({
        .painter = [checked, accent, theme](Canvas& c, Size sz) {
            Rect r{1.5f, 1.5f, sz.width - 3.0f, sz.height - 3.0f};
            BorderRadius rad = BorderRadius::circular(4.0f);
            if (checked) {
                c.drawRRect(r, rad, makeFill(accent));
                Path ck;
                ck.moveTo(sz.width * 0.28f, sz.height * 0.52f);
                ck.lineTo(sz.width * 0.44f, sz.height * 0.68f);
                ck.lineTo(sz.width * 0.74f, sz.height * 0.34f);
                c.drawPath(ck, makeStroke(0xFFFFFFFF, 1.8f));
            } else {
                c.drawRRect(r, rad, makeStroke(theme.is_dark ? 0x55FFFFFF : 0x44000000, 1.4f));
            }
        },
        .width  = StyleValue::point(size),
        .height = StyleValue::point(size),
    });
}

// ── Vector Toolbar Icons ──

inline WidgetPtr sidebarGlyph(Color color, float size = 15.0f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            Rect r{1.5f, 2.5f, sz.width - 3.0f, sz.height - 5.0f};
            c.drawRRect(r, BorderRadius::circular(2.5f), makeStroke(color, 1.35f));
            float sx = r.x + r.width * 0.36f;
            c.drawLine(Point{sx, r.y}, Point{sx, r.bottom()}, makeStroke(color, 1.35f));
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr plusGlyph(Color color, float size = 13.0f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            const float cx = sz.width * 0.5f, cy = sz.height * 0.5f, r = sz.width * 0.34f;
            Path p;
            p.moveTo(cx - r, cy); p.lineTo(cx + r, cy);
            p.moveTo(cx, cy - r); p.lineTo(cx, cy + r);
            c.drawPath(p, makeStroke(color, 1.55f));
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr searchGlyph(Color color, float size = 14.0f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            Paint p = makeStroke(color, 1.4f);
            c.drawCircle(Point{sz.width * 0.44f, sz.height * 0.44f}, sz.width * 0.28f, p);
            c.drawLine(Point{sz.width * 0.65f, sz.height * 0.65f}, Point{sz.width * 0.86f, sz.height * 0.86f}, p);
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr pinGlyph(bool filled, Color color, float size = 14.0f) {
    return detail::canvasPainter({
        .painter = [filled, color](Canvas& c, Size sz) {
            Paint p = filled ? makeFill(color) : makeStroke(color, 1.35f);
            Path head;
            head.moveTo(sz.width * 0.30f, sz.height * 0.18f);
            head.lineTo(sz.width * 0.70f, sz.height * 0.18f);
            head.lineTo(sz.width * 0.62f, sz.height * 0.54f);
            head.lineTo(sz.width * 0.78f, sz.height * 0.62f);
            head.lineTo(sz.width * 0.22f, sz.height * 0.62f);
            head.lineTo(sz.width * 0.38f, sz.height * 0.54f);
            head.close();
            c.drawPath(head, p);
            c.drawLine(Point{sz.width * 0.50f, sz.height * 0.62f},
                       Point{sz.width * 0.50f, sz.height * 0.88f}, makeStroke(color, 1.45f));
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr focusGlyph(Color color, float size = 14.0f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            Paint p = makeStroke(color, 1.35f);
            Path tl; tl.moveTo(sz.width * 0.16f, sz.height * 0.38f); tl.lineTo(sz.width * 0.16f, sz.height * 0.16f); tl.lineTo(sz.width * 0.38f, sz.height * 0.16f);
            Path tr; tr.moveTo(sz.width * 0.62f, sz.height * 0.16f); tr.lineTo(sz.width * 0.84f, sz.height * 0.16f); tr.lineTo(sz.width * 0.84f, sz.height * 0.38f);
            Path bl; bl.moveTo(sz.width * 0.16f, sz.height * 0.62f); bl.lineTo(sz.width * 0.16f, sz.height * 0.84f); bl.lineTo(sz.width * 0.38f, sz.height * 0.84f);
            Path br; br.moveTo(sz.width * 0.62f, sz.height * 0.84f); br.lineTo(sz.width * 0.84f, sz.height * 0.84f); br.lineTo(sz.width * 0.84f, sz.height * 0.62f);
            c.drawPath(tl, p); c.drawPath(tr, p); c.drawPath(bl, p); c.drawPath(br, p);
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr exportGlyph(Color color, float size = 14.0f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            Paint p = makeStroke(color, 1.35f);
            const float cx = sz.width * 0.5f;
            c.drawLine(Point{cx, sz.height * 0.16f}, Point{cx, sz.height * 0.66f}, p);
            Path ah;
            ah.moveTo(cx - sz.width * 0.20f, sz.height * 0.48f);
            ah.lineTo(cx, sz.height * 0.68f);
            ah.lineTo(cx + sz.width * 0.20f, sz.height * 0.48f);
            c.drawPath(ah, p);
            Path tray;
            tray.moveTo(sz.width * 0.18f, sz.height * 0.68f);
            tray.lineTo(sz.width * 0.18f, sz.height * 0.84f);
            tray.lineTo(sz.width * 0.82f, sz.height * 0.84f);
            tray.lineTo(sz.width * 0.82f, sz.height * 0.68f);
            c.drawPath(tray, p);
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

inline WidgetPtr trashGlyph(Color color, float size = 13.5f) {
    return detail::canvasPainter({
        .painter = [color](Canvas& c, Size sz) {
            Paint p = makeStroke(color, 1.3f);
            c.drawLine(Point{sz.width * 0.20f, sz.height * 0.28f}, Point{sz.width * 0.80f, sz.height * 0.28f}, p);
            c.drawLine(Point{sz.width * 0.38f, sz.height * 0.16f}, Point{sz.width * 0.62f, sz.height * 0.16f}, p);
            c.drawRRect(Rect{sz.width * 0.26f, sz.height * 0.28f, sz.width * 0.48f, sz.height * 0.56f},
                        BorderRadius::circular(2.0f), p);
            c.drawLine(Point{sz.width * 0.42f, sz.height * 0.42f}, Point{sz.width * 0.42f, sz.height * 0.72f}, p);
            c.drawLine(Point{sz.width * 0.58f, sz.height * 0.42f}, Point{sz.width * 0.58f, sz.height * 0.72f}, p);
        },
        .width = StyleValue::point(size), .height = StyleValue::point(size),
    });
}

} // namespace vnotes::gfx

